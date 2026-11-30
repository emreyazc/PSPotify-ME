/* BG-19 native Spotify track session, no Windows audio sender.
 * Runs inside an opt-in USER PRX after the existing BG network worker has
 * connected a saved PSP WLAN profile. No GAME syscall hooks, no ME jobs.
 */
#include "native_runner.h"
#include "native_player.h"
#include "../../spotify/session.h"
#include "../../spotify/config.h"
#include "../../spotify/http.h"
#include "../../spotify/log.h"
#include "../../spotify/webapi.h"
#include <pspsysmem.h>
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspaudio.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

#define BG19_CONFIG_DIR "ms0:/PSP/GAME/PSPOTIFY"
#define BG19_TRACK_FILE "ms0:/seplugins/pspotify_bg/native-tracks.txt"
#define BG19_MAX_TRACKS 20u
#define BG19_MIN_MEMORY (4u * 1024u * 1024u)

static spotify_ctx native_spotify;
static spotify_track liked_tracks[BG19_MAX_TRACKS];
static char manual_ids[BG19_MAX_TRACKS][24];

static int valid_track(const char *s)
{
    size_t n = strlen(s);
    if (n != 22) return 0;
    for (unsigned i = 0; i < 22u; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z'))) return 0;
    }
    return 1;
}

/* Read only bounded ASCII track IDs, never a Spotify password or token.
 * Manual list is optional: default is user's first 20 Liked Songs. */
static int read_playlist(void)
{
    SceUID fd = sceIoOpen(BG19_TRACK_FILE, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    char data[1024];
    int n = sceIoRead(fd, data, sizeof data - 1);
    sceIoClose(fd);
    if (n <= 0) return 0;
    data[n] = 0;
    int used = 0;
    char *line = data;
    while (*line && used < (int)BG19_MAX_TRACKS) {
        char *next = strchr(line, '\n');
        if (next) *next = 0;
        size_t len = strlen(line);
        if (len && line[len - 1] == '\r') line[--len] = 0;
        if (valid_track(line)) {
            memcpy(manual_ids[used], line, len + 1);
            ++used;
        }
        if (!next) break;
        line = next + 1;
    }
    return used;
}

static int auth_prepared(void)
{
    spotify_config cfg;
    spotify_config_set_dir(BG19_CONFIG_DIR);
    if (spotify_config_load(&cfg) < 0) return 0;
    if (cfg.refresh_token[0]) return 1;
    /* Disallow first-time OAuth pairing while a GAME is running.
     * Users sign in once using the existing, fully working PSPotify EBOOT. */
    return cfg.blob_len > 0 &&
           strcmp(cfg.blob_client, SPOTIFY_CLIENT_ID_KEYMASTER) == 0;
}

void bg_native_run(BgStreamRing *ring, volatile int *stop,
                   void (*log_text)(const char *),
                   void (*log_code)(const char *, int))
{
    if (!ring || !stop || !log_text || !log_code || !bg_stream_ring_valid(ring))
        return;
    ring->control_active = 0;
    /* Do not let the EBOOT logger write text onto a running GAME's
     * framebuffer, including during initial config validation. */
    log_set_echo(0);
    log_init("ms0:/seplugins/pspotify_bg");
    if (!auth_prepared()) {
        log_text("BG19: no ready EBOOT Spotify credentials; native mode refused");
        log_text("BG19: open PSPotify EBOOT to authenticate first");
        bg_stream_ring_end(ring);
        return;
    }

    /* Log how much USER memory remains *after* the native PRX has
     * loaded. This differentiates loader failure from the later safety
     * guard and avoids speculative increases to GAME memory pressure. */
    const unsigned int free_bytes = (unsigned int)sceKernelTotalFreeMemSize();
    const unsigned int max_block = (unsigned int)sceKernelMaxFreeMemSize();
    log_code("BG19: free USER memory bytes after load", (int)free_bytes);
    log_code("BG19: largest free USER block bytes", (int)max_block);
    if (free_bytes < BG19_MIN_MEMORY || max_block < (1024u * 1024u)) {
        log_text("BG19: insufficient free USER RAM; leaving GAME untouched");
        bg_stream_ring_end(ring);
        return;
    }

    /* The EBOOT has its own libc heap; a dynamically loaded USER PRX
     * may not. Check basic allocator readiness before BearSSL needs it. */
    void *heap_probe = malloc(65536u);
    if (!heap_probe) {
        log_text("BG19: USER PRX allocator not ready; aborting before Spotify TLS");
        bg_stream_ring_end(ring);
        return;
    }
    free(heap_probe);

    if (http_init() < 0) {
        log_text("BG19: TLS/HTTP init failed");
        bg_stream_ring_end(ring);
        return;
    }

    log_text("BG19: starting original PSPotify Spotify session inside USER PRX");
    int login = spotify_ctx_start(&native_spotify, NULL);
    if (login < 0) {
        log_code("BG19: Spotify login failed", login);
        spotify_ctx_stop(&native_spotify);
        http_term();
        log_flush();
        bg_stream_ring_end(ring);
        return;
    }
    log_text("BG19: Spotify session authenticated on PSP (no PC)");

    int count = read_playlist();
    const int custom = count > 0;
    if (custom) {
        log_code("BG19: manual track IDs loaded", count);
    } else {
        count = spotify_sp_tracks(native_spotify.client_token,
                                  native_spotify.access_token,
                                  native_spotify.cfg.username, "",
                                  liked_tracks, (int)BG19_MAX_TRACKS);
        if (count > 0)
            log_code("BG19: native Liked Songs loaded", count);
    }
    if (count <= 0) {
        log_code("BG19: no playable tracks; API result", count);
        goto exit;
    }

    bg_native_player_bind(ring, stop, log_text);
    int current = 0;
    while (!*stop) {
        const char *id = custom ? manual_ids[current] : liked_tracks[current].id;
        player_control control;
        memset(&control, 0, sizeof control);
        control.volume = PSP_AUDIO_VOLUME_MAX;
        control.seek_ms = -1;
        log_code("BG19: starting native Spotify track index", current);
        bg_native_player_clear_direction();
        int result = spotify_ctx_play(&native_spotify, id, &control);
        int direction = bg_native_player_direction();

        if (*stop) break;
        if (result < 0) {
            log_code("BG19: native Spotify playback failed", result);
            break; /* Fail closed; don't retry forever inside GAME. */
        }
        log_text("BG19: native track completed or changed");
        if (direction < 0)
            current = (current + count - 1) % count;
        else
            current = (current + 1) % count;
    }
exit:
    ring->control_active = 0;
    log_text("BG19: stopping PSP Spotify session");
    spotify_ctx_stop(&native_spotify);
    http_term();
    log_flush();
    bg_stream_ring_end(ring);
    log_text("BG19: native Spotify producer exited; GAME WAV fallback");
}
