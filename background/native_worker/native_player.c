/* BG-19: native Spotify Ogg Vorbis -> shared GAME PCM ring.
 *
 * Reuses PSPotify ME's existing Spotify session->CDN URL->AES key chain and
 * HTTP/BearSSL/AES-CTR components. Never starts the Media Engine or reserves
 * an audio channel: decode with stb_vorbis on the USER CPU (SC) only.
 *
 * First iteration is deliberately a sequential, bounded compressed-input
 * window. It may underrun under a demanding GAME; do not ship as stable
 * until the PSP-3000 gameplay/CPU tests pass.
 */
#include "native_player.h"
#include "../../spotify/player.h"
#include "../../spotify/http.h"
#include "../../spotify/log.h"
#include "../../spotify/audiodecrypt.h"
#include <pspkernel.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Same pinned stb library and allocator used by the EBOOT (no malloc). */
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PULLDATA_API
#include "stb_vorbis.c"

#define BG19_ENCRYPTED_HEADER 0xa7u
#define BG19_INPUT_BYTES (128u * 1024u)
#define BG19_NET_CHUNK 8192u
#define BG19_MAX_PCM_FRAME 4096u
#define BG19_DECODE_MEMORY (384u * 1024u)
#define BG19_SLEEP_US 10000u
#define BG19_NET_WAIT_MS 20000u

static uint8_t compressed[BG19_INPUT_BYTES];
static uint8_t download[BG19_NET_CHUNK];
static char vorbis_arena[BG19_DECODE_MEMORY] __attribute__((aligned(64)));
static int16_t pcm_frame[BG19_MAX_PCM_FRAME * 2u] __attribute__((aligned(64)));
static BgStreamRing *native_ring;
static volatile int *native_stop;
static void (*native_log)(const char *);
static int native_direction;
static int native_paused;

void bg_native_player_bind(BgStreamRing *ring, volatile int *stopping,
                           void (*log_line)(const char *))
{
    native_ring = ring;
    native_stop = stopping;
    native_log = log_line;
    native_direction = 0;
    native_paused = 0;
}
int bg_native_player_direction(void) { return native_direction; }
void bg_native_player_clear_direction(void) { native_direction = 0; }

/* Called by the software decoder, not the GAME thread. */
static int controls(player_control *control)
{
    if (!native_ring || !native_stop || *native_stop) {
        control->stop = 1;
        return 1;
    }
    uint32_t seq, cmd;
    if (bg_stream_control_pending(native_ring, &seq, &cmd)) {
        if (cmd == BG_STREAM_CONTROL_NEXT) {
            native_direction = 1;
            control->stop = 1;
        } else if (cmd == BG_STREAM_CONTROL_PREV) {
            native_direction = -1;
            control->stop = 1;
        } else if (cmd == BG_STREAM_CONTROL_PLAY_PAUSE) {
            native_paused = !native_paused;
            control->paused = native_paused;
        }
        bg_stream_control_ack(native_ring, seq);
    }
    return control->stop != 0;
}

static int output_pcm(player_control *control, float **samples,
                      int channels, int count)
{
    if (count < 0 || count > (int)BG19_MAX_PCM_FRAME ||
        channels < 1 || channels > 2 || !samples || !samples[0])
        return -20;
    if (channels == 2 && !samples[1]) return -20;
    for (int i = 0; i < count; ++i) {
        float left = samples[0][i];
        float right = channels == 2 ? samples[1][i] : left;
        int l = (int)(left * 32767.0f);
        int r = (int)(right * 32767.0f);
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
        pcm_frame[2 * i] = (int16_t)l;
        pcm_frame[2 * i + 1] = (int16_t)r;
    }

    int written = 0;
    while (written < count) {
        if (controls(control)) return PLAYER_STOPPED;
        if (native_paused) {
            sceKernelDelayThread(BG19_SLEEP_US);
            continue;
        }
        uint32_t n = bg_stream_ring_push(
            native_ring, pcm_frame + written * 2,
            (uint32_t)(count - written));
        if (n == 0) {
            sceKernelDelayThread(BG19_SLEEP_US);
            continue;
        }
        /* Enable PSP menu remote commands only after actual native PCM
         * has reached the shared audio ring. */
        if (!native_ring->control_active) {
            native_ring->control_active = 1;
            if (native_log)
                native_log("BG19: first native Spotify PCM frames delivered to GAME ring");
        }
        written += (int)n;
    }
    return 0;
}

/* Stream from the CDN and publish only decrypted Ogg payload bytes.
 * Keep the unconsumed suffix contiguous: simple and bounded, no seeking.
 * No encrypted Spotify file or decoded audio is persisted to Memory Stick. */
static int refill(http_stream *http, audio_decrypt *aes, size_t *have,
                  unsigned *skip, int *eof)
{
    if (*eof) return 0;
    if (*have + BG19_NET_CHUNK > BG19_INPUT_BYTES) return -1;
    int got = http_stream_read(http, download, BG19_NET_CHUNK);
    if (got <= 0) {
        *eof = 1;
        return got;
    }
    audio_decrypt_run(aes, download, (size_t)got);
    size_t at = 0;
    if (*skip) {
        at = (unsigned)got < *skip ? (size_t)got : (size_t)*skip;
        *skip -= (unsigned)at;
    }
    if ((size_t)got > at) {
        memcpy(compressed + *have, download + at, (size_t)got - at);
        *have += (size_t)got - at;
    }
    return got;
}

static void consume(size_t *have, unsigned used)
{
    if (used == 0 || used > *have) return;
    *have -= used;
    if (*have) memmove(compressed, compressed + used, *have);
}

/* spotify/session.c invokes this exact public player API. */
int spotify_play_ogg(const char *urls, unsigned int url_stride, int url_count,
                     const uint8_t key[16], player_control *control)
{
    if (!native_ring || !native_stop || !urls || !key || !control ||
        !bg_stream_ring_valid(native_ring) || url_count <= 0 ||
        url_stride < 10 || url_stride > 2048u)
        return -10;

    http_stream http;
    memset(&http, 0, sizeof http);
    http.sock = -1;
    int status = -1;
    uint64_t total_length = 0;
    for (int i = 0; i < url_count && !*native_stop; ++i) {
        const char *url = urls + (size_t)i * url_stride;
        status = http_stream_open_download(&http, url, NULL, &total_length);
        if (status == 200) break;
        if (status > 0) http_stream_close(&http);
    }
    if (status != 200 || !http.length_known || http.chunked ||
        total_length <= BG19_ENCRYPTED_HEADER ||
        total_length > 32u * 1024u * 1024u) {
        if (status > 0) http_stream_close(&http);
        return -11;
    }

    audio_decrypt aes;
    audio_decrypt_init(&aes, key);
    stb_vorbis_alloc arena = { vorbis_arena, (int)sizeof vorbis_arena };
    stb_vorbis *decoder = NULL;
    unsigned skip = BG19_ENCRYPTED_HEADER;
    size_t have = 0;
    int eof = 0, ret = 0, opened = 0;
    int no_progress = 0;
    control->seek_ms = -1;
    control->position_ms = 0;
    control->fetched_pct = 0;
    native_paused = 0;

    while (!*native_stop) {
        if (controls(control)) { ret = PLAYER_STOPPED; break; }
        if (native_paused) {
            sceKernelDelayThread(BG19_SLEEP_US);
            continue;
        }

        /* For setup, gather enough Ogg pages. Once opened, gather more
         * bytes only when pushdata reports that it needs another page. */
        if (!eof && (have < 16384u || no_progress)) {
            int got = refill(&http, &aes, &have, &skip, &eof);
            if (got < 0) {
                ret = -12;
                break;
            }
            if (got > 0) {
                uint64_t fetched = total_length - http.remaining;
                if (fetched <= total_length)
                    control->fetched_pct = (unsigned)(fetched * 100u / total_length);
            }
        }

        if (!opened) {
            int used = 0, error = 0;
            if (have) {
                decoder = stb_vorbis_open_pushdata(compressed, (int)have,
                                                    &used, &error, &arena);
            }
            if (decoder) {
                stb_vorbis_info info = stb_vorbis_get_info(decoder);
                /* The GAME PCM bridge only supports 44.1k Hz stereo.
                 * Never output 48k/32k frames at the wrong playback pitch. */
                if (info.sample_rate != BG_STREAM_RATE ||
                    info.channels < 1 || info.channels > 2) {
                    ret = -13;
                    break;
                }
                consume(&have, (unsigned)used);
                opened = 1;
                no_progress = 0;
                log_printf("BG19: native Vorbis stream opened; rate=%u\n",
                           (unsigned)info.sample_rate);
            } else if (eof || (have && error != VORBIS_need_more_data)) {
                ret = -14;
                break;
            } else {
                no_progress = 1;
            }
        } else if (have) {
            int channels = 0, count = 0;
            float **samples = NULL;
            int used = stb_vorbis_decode_frame_pushdata(
                decoder, compressed, (int)have, &channels, &samples, &count);
            if (used < 0 || (unsigned)used > have) {
                ret = -15;
                break;
            }
            if (count > 0) {
                int output_ret = output_pcm(control, samples, channels, count);
                if (output_ret != 0) { ret = output_ret; break; }
                control->position_ms += (unsigned)((uint64_t)count * 1000u / BG_STREAM_RATE);
            }
            if (used) consume(&have, (unsigned)used);
            no_progress = (used == 0);
        } else {
            no_progress = 1;
        }

        if (eof && (have == 0 || no_progress)) break;
        if (no_progress && have >= BG19_INPUT_BYTES - BG19_NET_CHUNK) {
            ret = -16;
            break;
        }
        /* Let the running GAME and Spotify AP keepalive own the CPU. */
        sceKernelDelayThread(1000);
    }

    if (*native_stop) ret = PLAYER_STOPPED;
    if (decoder) stb_vorbis_close(decoder);
    http_stream_close(&http);
    log_printf("BG19: native Spotify track return=%d position=%u ms\n",
               ret, control->position_ms);
    return ret;
}
