#include "connect.h"
#include "config.h"
#include "http.h"
#include "log.h"
#include "proto_util.h"
#include "tls.h"
#include <pspnet_inet.h>
#include <psprtc.h>
#include <pspthreadman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* stb_image's zlib decoder (spotify/stb_image_impl.c), for gzip pushes. */
extern int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen, const char *ibuffer,
                                            int ilen);

#define DEALER_HOST "dealer.spotify.com"
#define PING_US (30ll * 1000 * 1000)
#define RX_CAP (96 * 1024)
#define MSG_CAP (128 * 1024)
#define MAX_CONNECT_TRACKS 500

static spotify_ctx *session;
static char device_name[48];
static SceUID thread = -1;
static volatile int quit;
static volatile int online;

static tls_conn *ws;
static int ws_sock = -1;
static char connection_id[256];

/* Command mailbox: one command at a time, taken by the UI thread. */
static connect_command mailbox;
static volatile int mailbox_full, play_tracks_busy;
static spotify_track play_tracks[MAX_CONNECT_TRACKS];

/* Latest status from the UI thread and what was last published. */
static connect_status status_now, status_sent;
static volatile unsigned int status_seq;
static unsigned int status_sent_seq;
/* Use monotonic time for retry throttling, not the corrected Spotify clock. */
static SceInt64 next_state_attempt_us;
static unsigned int state_retry_seconds;
static int64_t sent_at_ms, started_playing_at;
static int last_server_owner = -1; /* -1 missing, 0 empty, 1 PSP, 2 other */
static char connect_session_id[33]; /* local fallback, stable across WS reconnects */
/* Session-scoped data from the actual transfer. Retain it across tracks in
 * this context, not across unrelated local playback or inactive sessions. */
static char transferred_session_id[128], transferred_context[96],
            transferred_context_url[512];
static uint8_t transferred_origin[512];
static size_t transferred_origin_len;
static int ownership_confirmed;
static int64_t transfer_anchor_ms;
/* Protect the first loading report from stale UI state until its command
 * is consumed. Only the Dealer thread owns these values. */
static char pending_track[24];
static SceInt64 pending_until_us;
static unsigned int put_message_id; /* monotonic per registered receiver */
static char last_command_device[64];
static unsigned int last_command_id;

/* Most recent authoritative cluster player snapshot; Dealer thread only. */
static struct {
    char owner[96], track_uri[64], uid[96];
    int64_t timestamp_ms, position_ms, duration_ms;
    int playing, paused, buffering, has_position;
    SceInt64 received_us;
} source_state;

/* ------------------------------------------------------------ helpers */

/* Server time minus the PSP clock, from connect-state replies. The apps
 * extrapolate the position from our timestamps, so a PSP clock a few
 * seconds off made the phone's progress run ahead or behind. */
static int64_t clock_offset_ms;

static int64_t now_ms(void)
{
    /* RTC ticks are microseconds since 0001-01-01 UTC. */
    u64 tick = 0;
    sceRtcGetCurrentTick(&tick);
    return (int64_t)(tick / 1000u) - 62135596800000ll + clock_offset_ms;
}

/* Cluster { server_timestamp_ms 9 } in a connect-state reply. */
static void sync_clock(const uint8_t *cluster, size_t len, int64_t sent_ms)
{
    pb_reader r;
    pb_field f;
    pb_init(&r, cluster, len);
    while (pb_next(&r, &f) == 1)
        if (f.field == 9 && f.wire == 0 && f.varint > 0) {
            /* The server stamped the reply about half a round trip ago. */
            const int64_t now = now_ms();
            const int64_t offset = (int64_t)f.varint - (now - (now - sent_ms) / 2);
            if (offset > 1000 || offset < -1000) {
                clock_offset_ms += offset;
                log_printf("CONNECT: PSP clock corrected by %d ms\n", (int)offset);
            }
            return;
        }
}

static unsigned int next_random(void)
{
    static unsigned int s = 0x2545F491u;
    s ^= (unsigned int)sceKernelGetSystemTimeLow();
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static void copy_text(char *dst, size_t cap, const char *src, size_t len)
{
    if (len >= cap) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static const char base64_chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t base64_encode(const uint8_t *in, size_t len, char *out)
{
    size_t n = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < len) v |= in[i + 2];
        out[n++] = base64_chars[(v >> 18) & 63];
        out[n++] = base64_chars[(v >> 12) & 63];
        out[n++] = i + 1 < len ? base64_chars[(v >> 6) & 63] : '=';
        out[n++] = i + 2 < len ? base64_chars[v & 63] : '=';
    }
    out[n] = '\0';
    return n;
}

static int base64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

/* Decodes len characters (stops at '=' or a non-base64 character). */
static size_t base64_decode(const char *in, size_t len, uint8_t *out, size_t cap)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (size_t i = 0; i < len; ++i) {
        if (in[i] == '\\') continue;    /* JSON-escaped "\/" */
        int v = base64_value(in[i]);
        if (v < 0) break;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n == cap) return n;
            out[n++] = (uint8_t)(acc >> bits);
        }
    }
    return n;
}

/* gzip member -> raw deflate data -> out. Returns the size or -1. */
static int gunzip(const uint8_t *in, size_t len, uint8_t *out, size_t cap)
{
    if (len < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) {
        log_printf("CONNECT: not a gzip payload\n");
        return -1;
    }
    const uint8_t flags = in[3];
    size_t p = 10;
    if (flags & 4) p += 2 + (size_t)(in[10] | (in[11] << 8));
    if (flags & 8) while (p < len && in[p++]) {}
    if (flags & 16) while (p < len && in[p++]) {}
    if (flags & 2) p += 2;
    if (p >= len) return -1;
    return stbi_zlib_decode_noheader_buffer((char *)out, (int)cap, (const char *)(in + p),
                                            (int)(len - p));
}

/* Base64 payload, maybe gzip-compressed, into a fresh malloc'd buffer
 * (NUL-terminated). Returns the size or -1. */
static int decode_payload(const char *b64, size_t b64_len, uint8_t **out)
{
    size_t raw_cap = b64_len * 3 / 4 + 4;
    uint8_t *raw = malloc(raw_cap);
    if (!raw) return -1;
    size_t raw_len = base64_decode(b64, b64_len, raw, raw_cap);
    if (raw_len >= 2 && raw[0] == 0x1f && raw[1] == 0x8b) {
        size_t cap = raw_len * 12 + 4096;
        if (cap > 512 * 1024) cap = 512 * 1024;
        uint8_t *plain = malloc(cap + 1);
        int n = plain ? gunzip(raw, raw_len, plain, cap) : -1;
        free(raw);
        if (n < 0) {
            log_printf("CONNECT: gzip payload did not inflate (%u bytes)\n", (unsigned int)raw_len);
            free(plain);
            return -1;
        }
        plain[n] = 0;
        *out = plain;
        return n;
    }
    raw[raw_len < raw_cap ? raw_len : raw_cap - 1] = 0;
    *out = raw;
    return (int)raw_len;
}

/* The string value of the first "key" at or after from, unescaped only for
 * \" and \/. Returns its length or -1. */
static int json_str(const char *from, const char *key, char *out, size_t cap)
{
    char pattern[64];
    int n = snprintf(pattern, sizeof pattern, "\"%s\"", key);
    if (n < 0 || (size_t)n >= sizeof pattern) return -1;
    const char *p = strstr(from, pattern);
    if (!p) return -1;
    p += n;
    while (*p == ' ' || *p == ':') ++p;
    if (*p++ != '"') return -1;
    size_t len = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) ++p;
        if (len + 1 < cap) out[len++] = *p;
        ++p;
    }
    out[len] = '\0';
    return (int)len;
}

/* Where the string value of "key" starts, with its length; NULL if absent. */
static const char *json_str_span(const char *from, const char *key, size_t *len)
{
    char pattern[64];
    int n = snprintf(pattern, sizeof pattern, "\"%s\"", key);
    if (n < 0 || (size_t)n >= sizeof pattern) return NULL;
    const char *p = strstr(from, pattern);
    if (!p) return NULL;
    p += n;
    while (*p == ' ' || *p == ':') ++p;
    if (*p++ != '"') return NULL;
    const char *end = strchr(p, '"');
    if (!end) return NULL;
    *len = (size_t)(end - p);
    return p;
}

/* Number or boolean value of "key"; fallback when absent. */
static long long json_num(const char *from, const char *key, long long fallback)
{
    char pattern[64];
    int n = snprintf(pattern, sizeof pattern, "\"%s\"", key);
    if (n < 0 || (size_t)n >= sizeof pattern) return fallback;
    const char *p = strstr(from, pattern);
    if (!p) return fallback;
    p += n;
    while (*p == ' ' || *p == ':' || *p == '"') ++p;
    if (!strncmp(p, "true", 4)) return 1;
    if (!strncmp(p, "false", 5)) return 0;
    if (*p != '-' && (*p < '0' || *p > '9')) return fallback;
    return strtoll(p, NULL, 10);
}

/* ------------------------------------------------------------ protobuf writer */

typedef struct {
    uint8_t *buf;
    size_t len, cap;
    int overflow;
} pbw;

static void pbw_raw(pbw *w, const void *data, size_t len)
{
    if (w->len + len > w->cap) {
        w->overflow = 1;
        return;
    }
    memcpy(w->buf + w->len, data, len);
    w->len += len;
}

static void pbw_varint_raw(pbw *w, uint64_t v)
{
    uint8_t b[10];
    size_t n = 0;
    do {
        b[n] = (uint8_t)(v & 0x7F);
        v >>= 7;
        if (v) b[n] |= 0x80;
        ++n;
    } while (v);
    pbw_raw(w, b, n);
}

static void pbw_uint(pbw *w, unsigned int field, uint64_t v)
{
    if (!v) return;     /* proto3 default */
    pbw_varint_raw(w, (uint64_t)field << 3);
    pbw_varint_raw(w, v);
}

static void pbw_bool(pbw *w, unsigned int field, int v)
{
    pbw_uint(w, field, v ? 1 : 0);
}

static void pbw_bytes(pbw *w, unsigned int field, const void *data, size_t len)
{
    pbw_varint_raw(w, ((uint64_t)field << 3) | 2);
    pbw_varint_raw(w, len);
    pbw_raw(w, data, len);
}

static void pbw_str(pbw *w, unsigned int field, const char *s)
{
    if (s && s[0]) pbw_bytes(w, field, s, strlen(s));
}

static void pbw_double(pbw *w, unsigned int field, double v)
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof bits);
    uint8_t b[8];
    for (int i = 0; i < 8; ++i) b[i] = (uint8_t)(bits >> (8 * i));
    pbw_varint_raw(w, ((uint64_t)field << 3) | 1);
    pbw_raw(w, b, 8);
}

static void pbw_msg(pbw *w, unsigned int field, const pbw *inner)
{
    if (inner->overflow) w->overflow = 1;
    pbw_bytes(w, field, inner->buf, inner->len);
}

/* ------------------------------------------------------------ state */

/* Cluster.device is a map<string, DeviceInfo> (field 4). Verify that
 * our registered device key and DeviceInfo.device_id agree, without
 * logging any real identifiers. Also cache the active player's position. */
static void observe_cluster(const uint8_t *data, size_t len, int diagnose)
{
    memset(&source_state, 0, sizeof source_state);
    const uint8_t *owner = NULL, *player = NULL, *track = NULL, *v = NULL;
    size_t owner_len = 0, player_len = 0, track_len = 0, n = 0;
    if (pb_find_bytes(data, len, 2, &owner, &owner_len) == 0 &&
        owner_len > 0 && owner_len < sizeof source_state.owner)
        copy_text(source_state.owner, sizeof source_state.owner,
                  (const char *)owner, owner_len);
    if (pb_find_bytes(data, len, 3, &player, &player_len) == 0) {
        pb_reader r;
        pb_field f;
        pb_init(&r, player, player_len);
        while (pb_next(&r, &f) == 1) {
            if (f.wire != 0) continue;
            if (f.field == 1) source_state.timestamp_ms = (int64_t)f.varint;
            if (f.field == 10) {
                source_state.position_ms = (int64_t)f.varint;
                source_state.has_position = 1;
            }
            if (f.field == 11) source_state.duration_ms = (int64_t)f.varint;
            if (f.field == 12) source_state.playing = f.varint != 0;
            if (f.field == 13) source_state.paused = f.varint != 0;
            if (f.field == 14) source_state.buffering = f.varint != 0;
        }
        if (pb_find_bytes(player, player_len, 7, &track, &track_len) == 0) {
            if (pb_find_bytes(track, track_len, 1, &v, &n) == 0 &&
                n < sizeof source_state.track_uri)
                copy_text(source_state.track_uri, sizeof source_state.track_uri,
                          (const char *)v, n);
            if (pb_find_bytes(track, track_len, 2, &v, &n) == 0 && n < sizeof source_state.uid)
                copy_text(source_state.uid, sizeof source_state.uid, (const char *)v, n);
        }
    }
    source_state.received_us = sceKernelGetSystemTimeWide();
    if (diagnose) {
        int key_self = 0, info_self = 0, name_match = 0, entries = 0;
        pb_reader r;
        pb_field f;
        pb_init(&r, data, len);
        while (pb_next(&r, &f) == 1) {
            if (f.field != 4 || f.wire != 2) continue;
            ++entries;
            const uint8_t *key, *info, *id, *name;
            size_t key_len, info_len, id_len, name_len;
            if (pb_find_bytes(f.data, f.len, 1, &key, &key_len) == 0 &&
                key_len == strlen(SPOTIFY_DEVICE_ID) && !memcmp(key, SPOTIFY_DEVICE_ID, key_len))
                key_self = 1;
            if (pb_find_bytes(f.data, f.len, 2, &info, &info_len) < 0) continue;
            if (pb_find_bytes(info, info_len, 10, &id, &id_len) == 0 &&
                id_len == strlen(SPOTIFY_DEVICE_ID) && !memcmp(id, SPOTIFY_DEVICE_ID, id_len))
                info_self = 1;
            if (pb_find_bytes(info, info_len, 3, &name, &name_len) == 0 &&
                name_len == strlen(device_name) && !memcmp(name, device_name, name_len))
                name_match = 1;
        }
        log_printf("CONNECT: registry entries=%d self_key=%d self_info=%d name_match=%d active_id_len=%u\n",
                   entries, key_self, info_self, name_match, (unsigned int)owner_len);
    }
}

/* A zero transfer position may be a timestamp anchor. Use the active
 * source player's position only when the command sender and exact song
 * agree with a recent cluster snapshot. Never infer from another device.
 * PlayerState is proto3, so its zero position can be absent on the wire. */
static int source_position(const char *uri, const char *uid, int paused, int *out)
{
    const int same_sender = last_command_device[0] && source_state.owner[0] &&
                            !strcmp(last_command_device, source_state.owner);
    const int same_song = !strcmp(uri, source_state.track_uri) &&
                         (!uid[0] || !source_state.uid[0] || !strcmp(uid, source_state.uid));
    const int64_t observed_age = (sceKernelGetSystemTimeWide() - source_state.received_us) / 1000;
    const int64_t elapsed = now_ms() - source_state.timestamp_ms;
    int usable = same_sender && same_song && source_state.received_us > 0 &&
                 observed_age >= 0 && observed_age <= 120000 &&
                 source_state.timestamp_ms > 0 && source_state.duration_ms > 0 &&
                 source_state.duration_ms <= 2147483647ll &&
                 source_state.position_ms >= 0 &&
                 source_state.position_ms < source_state.duration_ms &&
                 elapsed >= 0 && elapsed <= source_state.duration_ms &&
                 source_state.playing && !source_state.buffering &&
                 paused == source_state.paused;
    int64_t pos = source_state.position_ms;
    if (usable && !paused) pos += elapsed;
    if (pos < 0 || pos >= source_state.duration_ms) usable = 0;
    log_printf("CONNECT: source match sender=%d song=%d observed_age=%lld ms position_present=%d anchor_age=%lld ms usable=%d\n",
               same_sender, same_song, (long long)observed_age,
               source_state.has_position, (long long)elapsed, usable);
    if (usable) *out = (int)pos;
    return usable;
}


/* ProvidedTrack in PlayerState (URI, UID when known, provider). */
static void write_provided(pbw *player, unsigned int field, const char *id,
                           const char *uid, int queued)
{
    uint8_t buf[192];
    pbw track = { buf, 0, sizeof buf, 0 };
    char uri[48];
    snprintf(uri, sizeof uri, "spotify:track:%s", id);
    pbw_str(&track, 1, uri);
    if (uid && uid[0]) pbw_str(&track, 2, uid);
    pbw_str(&track, 6, queued ? "queue" : "context");
    pbw_msg(player, field, &track);
}

/* The transfer and connectstate PlayOrigin messages share fields 1-8.
 * Re-encode known string fields; use the actual command sender as field 6,
 * as go-librespot does. Never log or store origin/session data on disk. */
static void save_transfer_origin(const uint8_t *data, size_t len)
{
    pbw w = { transferred_origin, 0, sizeof transferred_origin, 0 };
    if (data && len) {
        pb_reader r;
        pb_field f;
        pb_init(&r, data, len);
        while (pb_next(&r, &f) == 1) {
            if (f.wire == 2 && f.field >= 1 && f.field <= 8 && f.field != 6)
                pbw_bytes(&w, f.field, f.data, f.len);
        }
    }
    pbw_str(&w, 6, last_command_device);
    transferred_origin_len = w.overflow ? 0 : w.len;
}

static void clear_transfer_session(void)
{
    transferred_session_id[0] = '\0';
    transferred_context[0] = '\0';
    transferred_context_url[0] = '\0';
    transferred_origin_len = 0;
    transfer_anchor_ms = 0;
    ownership_confirmed = 0;
}

static int uses_transfer_session(const connect_status *s)
{
    return s->active && transferred_context[0] &&
           !strcmp(s->context_uri, transferred_context);
}

static const char *state_session_id(const connect_status *s)
{
    return uses_transfer_session(s) && transferred_session_id[0] ?
           transferred_session_id : connect_session_id;
}

/* PutStateRequest (connect.proto) for this device and what it plays. */
static size_t build_state(uint8_t *out, size_t cap, int reason, const connect_status *s)
{
    static uint8_t caps_buf[256], info_buf[1024], options_buf[32],
        player_buf[3072], device_buf[4352];
    pbw caps = { caps_buf, 0, sizeof caps_buf, 0 };
    pbw_bool(&caps, 2, 1);                      /* can_be_player */
    pbw_bool(&caps, 5, 1);                      /* gaia_eq_connect_id */
    pbw_bool(&caps, 7, 1);                      /* is_observable */
    pbw_uint(&caps, 8, 20);                     /* volume_steps */
    pbw_str(&caps, 9, "audio/track");           /* supported_types */
    pbw_bool(&caps, 10, 1);                     /* command_acks */
    pbw_bool(&caps, 15, 1);                     /* supports_playlist_v2 */
    pbw_bool(&caps, 16, 1);                     /* is_controllable */
    pbw_bool(&caps, 19, 1);                     /* supports_transfer_command */
    pbw_bool(&caps, 20, 1);                     /* supports_command_request */
    pbw_bool(&caps, 22, 1);                     /* needs_full_player_state */
    pbw_bool(&caps, 25, 1);                     /* supports_set_options_command */

    pbw info = { info_buf, 0, sizeof info_buf, 0 };
    pbw_bool(&info, 1, 1);                      /* can_play */
    pbw_uint(&info, 2, (uint64_t)(s->volume * 65535 / 100));
    pbw_str(&info, 3, device_name);
    pbw_msg(&info, 4, &caps);
    pbw_str(&info, 6, "PSPotify ME");           /* device_software_version */
    pbw_uint(&info, 7, 9);                      /* device_type: GAME_CONSOLE */
    pbw_str(&info, 9, "3.2.6");                 /* spirc_version */
    pbw_str(&info, 10, SPOTIFY_DEVICE_ID);
    pbw_str(&info, 13, SPOTIFY_CLIENT_ID_KEYMASTER);
    pbw_str(&info, 14, "Sony");
    pbw_str(&info, 15, "PlayStation Portable");

    const int64_t now = now_ms();
    pbw player = { player_buf, 0, sizeof player_buf, 0 };
    if (s->active && s->track_id[0]) {
        char url[128];
        pbw options = { options_buf, 0, sizeof options_buf, 0 };
        pbw_bool(&options, 1, s->shuffle);
        pbw_bool(&options, 2, s->repeat == 1);
        pbw_bool(&options, 3, s->repeat == 2);

        pbw_uint(&player, 1, (uint64_t)now);
        pbw_str(&player, 2, s->context_uri);
        if (uses_transfer_session(s) && transferred_context_url[0]) {
            pbw_str(&player, 3, transferred_context_url);
        } else {
            snprintf(url, sizeof url, "context://%s",
                     s->context_uri[0] ? s->context_uri : "spotify:unknown");
            pbw_str(&player, 3, url);
        }
        if (uses_transfer_session(s) && transferred_origin_len)
            pbw_bytes(&player, 5, transferred_origin, transferred_origin_len);
        if (s->has_context_index && s->context_index >= 0) {
            uint8_t index_buf[24];
            pbw index = { index_buf, 0, sizeof index_buf, 0 };
            pbw_uint(&index, 2, (unsigned int)s->context_index);
            pbw_msg(&player, 6, &index);
        }
        write_provided(&player, 7, s->track_id, s->track_uid, s->queued_current);
        pbw_double(&player, 9, s->playing && !s->buffering ? 1.0 : 0.0); /* playback_speed */
        pbw_uint(&player, 10, s->position_ms);  /* position_as_of_timestamp */
        pbw_uint(&player, 11, s->duration_ms);
        pbw_bool(&player, 12, 1);               /* is_playing (a track is loaded) */
        pbw_bool(&player, 13, !s->playing);     /* is_paused */
        pbw_bool(&player, 14, s->buffering || !s->playing);
        pbw_msg(&player, 16, &options);
        for (int i = 0; i < s->prev_count && i < CONNECT_NEIGHBORS; ++i)
            write_provided(&player, 19, s->prev[i].id, NULL, s->prev[i].queued);
        for (int i = 0; i < s->next_count && i < CONNECT_NEIGHBORS; ++i)
            write_provided(&player, 20, s->next[i].id, NULL, s->next[i].queued);
        char revision[16];
        snprintf(revision, sizeof revision, "%u", s->queue_revision);
        pbw_str(&player, 24, revision);
        pbw_uint(&player, 25, s->position_ms);
    }
    /* Preserve the original transferred session when provided. */
    pbw_str(&player, 23, state_session_id(s));
    pbw_bool(&player, 15, 1);                 /* is_system_initiated */

    pbw device = { device_buf, 0, sizeof device_buf, 0 };
    pbw_msg(&device, 1, &info);
    pbw_msg(&device, 2, &player);

    pbw req = { out, 0, cap, 0 };
    pbw_msg(&req, 2, &device);
    pbw_uint(&req, 3, 2);                       /* member_type: CONNECT_STATE */
    pbw_bool(&req, 4, s->active);               /* is_active */
    pbw_uint(&req, 5, (uint64_t)reason);
    pbw_uint(&req, 6, put_message_id);        /* unique PutStateRequest message id */
    pbw_str(&req, 7, last_command_device);
    pbw_uint(&req, 8, last_command_id);
    if (s->active && started_playing_at) {
        pbw_uint(&req, 9, (uint64_t)started_playing_at);
        pbw_uint(&req, 11, (uint64_t)(now - started_playing_at));
    }
    pbw_uint(&req, 12, (uint64_t)now);          /* client_side_timestamp */
    return req.overflow ? 0 : req.len;
}

/* Publishes the state; NEW_DEVICE once per connection, then
 * PLAYER_STATE_CHANGED. Returns the HTTP status. */
static int put_state_snapshot(int reason, const connect_status *snapshot)
{
    static uint8_t body[5120], cluster[65536];
    connect_status s = *snapshot;
    if (reason == 7) {
        /* BECAME_INACTIVE is not a standard player-state update: Spotify
         * exposes a separate endpoint and returns HTTP 204 on success.
         * A regular PUT /devices/<id> with is_active=false was HTTP 422. */
        int st = spotify_sp_put_state_inactive(session->client_token, session->access_token,
                                                SPOTIFY_DEVICE_ID, connection_id);
        log_printf("CONNECT: inactive endpoint HTTP %d\n", st);
        if (st == 204) {
            status_sent = s;
            sent_at_ms = now_ms();
            clear_transfer_session();
        }
        return st;
    }
    if (++put_message_id == 0) ++put_message_id;
    if (s.active && !status_sent.active) started_playing_at = now_ms();
    if (s.active && transferred_context[0] && !uses_transfer_session(&s))
        clear_transfer_session();
    size_t len = build_state(body, sizeof body, reason, &s);
    if (!len) return -1;
    size_t reply_len = 0;
    const int64_t sent = now_ms();
    int st = spotify_sp_put_state(session->client_token, session->access_token,
                                  SPOTIFY_DEVICE_ID, connection_id, body, len, cluster,
                                  sizeof cluster, &reply_len);
    if (st == 200) {
        sync_clock(cluster, reply_len, sent);
        observe_cluster(cluster, reply_len, 1);
        /* HTTP 200 confirms a write, not cluster ownership. Classify IDs
         * without writing account IDs, device IDs or raw protobuf to disk. */
        const uint8_t *active_id = NULL;
        size_t active_len = 0;
        int owner = -1; /* missing field, not necessarily an empty active ID */
        if (pb_find_bytes(cluster, reply_len, 2, &active_id, &active_len) == 0)
            owner = active_len == 0 ? 0 :
                    (active_len == strlen(SPOTIFY_DEVICE_ID) &&
                     !memcmp(active_id, SPOTIFY_DEVICE_ID, active_len)) ? 1 : 2;
        if (owner != last_server_owner) {
            log_printf("CONNECT: server active target %s after state HTTP 200\n",
                       owner == 1 ? "PSP" : owner == 2 ? "other" :
                       owner == 0 ? "empty" : "field-missing");
            last_server_owner = owner;
        }
        if (owner == 1 && s.active) ownership_confirmed = 1;
        const char *published_session = state_session_id(&s);
        const uint8_t *player_msg = NULL, *sid = NULL;
        size_t player_len = 0, sid_len = 0;
        int remote_session = -1; /* -1 not supplied, 0 different, 1 same */
        if (pb_find_bytes(cluster, reply_len, 3, &player_msg, &player_len) == 0 &&
            pb_find_bytes(player_msg, player_len, 23, &sid, &sid_len) == 0)
            remote_session = (sid_len == strlen(published_session) &&
                              !memcmp(sid, published_session, sid_len)) ? 1 : 0;
        int need_full = -1;
        pb_reader cr;
        pb_field cf;
        pb_init(&cr, cluster, reply_len);
        while (pb_next(&cr, &cf) == 1)
            if (cf.field == 8 && cf.wire == 0)
                need_full = cf.varint != 0;
        log_printf("CONNECT: cluster reply=%uB owner=%d session_match=%d need_full=%d put_id=%u ack_id=%u sender=%d\n",
                   (unsigned int)reply_len, owner, remote_session, need_full,
                   put_message_id, last_command_id, last_command_device[0] != 0);
        log_printf("CONNECT: state payload=%uB original_session=%d ownership_confirmed=%d source_anchor_delta=%lld ms\n",
                   (unsigned int)len,
                   uses_transfer_session(&s) && transferred_session_id[0],
                   ownership_confirmed,
                   (long long)(transfer_anchor_ms > 0 && source_state.timestamp_ms > 0 ?
                       source_state.timestamp_ms - transfer_anchor_ms : 0));
        status_sent = s;
        sent_at_ms = now_ms();
        /* No credentials or song IDs: diagnose whether the Connect cluster
         * accepted active playback state after an incoming transfer. */
        log_printf("CONNECT: state OK reason=%d active=%d playing=%d buffering=%d position=%u ms prev=%d next=%d\n",
                   reason, s.active, s.playing, s.buffering, s.position_ms,
                   s.prev_count, s.next_count);
    } else {
        log_printf("CONNECT: state update HTTP %d\n", st);
    }
    return st;
}

static int put_state(int reason)
{
    connect_status snapshot = status_now;
    return put_state_snapshot(reason, &snapshot);
}

/* True when the state changed enough for the apps to need an update. */
static int status_changed(void)
{
    const connect_status *a = &status_now, *b = &status_sent;
    if (a->active != b->active || a->playing != b->playing ||
        a->buffering != b->buffering || a->shuffle != b->shuffle ||
        a->repeat != b->repeat || a->queue_revision != b->queue_revision ||
        a->duration_ms != b->duration_ms || a->has_context_index != b->has_context_index ||
        a->context_index != b->context_index || a->queued_current != b->queued_current ||
        strcmp(a->track_uid, b->track_uid) || strcmp(a->track_id, b->track_id) ||
        strcmp(a->context_uri, b->context_uri))
        return 1;
    if (a->volume / 5 != b->volume / 5) return 1;
    /* A seek: the position moved away from where playing would put it. */
    long long expected = (long long)b->position_ms +
                         (b->playing && !b->buffering ? now_ms() - sent_at_ms : 0);
    long long drift = (long long)a->position_ms - expected;
    return a->active && (drift > 3000 || drift < -3000);
}

/* ------------------------------------------------------------ commands */

static void post(const connect_command *c)
{
    while (mailbox_full && !quit) sceKernelDelayThread(10000);
    mailbox = *c;
    mailbox_full = 1;
}

/* Fetch IDs without loading metadata for all 500 entries. */
static int load_context_ids(const char *uri)
{
    while (play_tracks_busy && !quit) sceKernelDelayThread(10000);
    memset(play_tracks, 0, sizeof play_tracks);
    int n;
    size_t len = strlen(uri);
    if (len > 11 && !strcmp(uri + len - 11, ":collection"))
        n = spotify_sp_tracks(session->client_token, session->access_token,
                              session->cfg.username, "", play_tracks, MAX_CONNECT_TRACKS);
    else if (!strncmp(uri, "spotify:playlist:", 17))
        n = spotify_sp_tracks(session->client_token, session->access_token,
                              session->cfg.username, uri + 17, play_tracks, MAX_CONNECT_TRACKS);
    else
        n = spotify_sp_context(session->client_token, session->access_token, uri, NULL, 0,
                               play_tracks, MAX_CONNECT_TRACKS);
    return n < 0 ? 0 : n;
}

/* Explicit remote PLAY retains its existing full-context behavior. */
static int load_context(const char *uri)
{
    int n = load_context_ids(uri);
    for (int i = 0; i < n && !quit; i += SPOTIFY_DETAILS_BATCH) {
        int batch = n - i < SPOTIFY_DETAILS_BATCH ? n - i : SPOTIFY_DETAILS_BATCH;
        spotify_sp_track_details(session->client_token, session->access_token, &play_tracks[i],
                                 batch);
    }
    return n;
}

/* Spotify's ContextTrack may omit uri and send only a 16-byte GID.
 * The inverse of spotify_base62_to_gid is a fixed-length big-endian
 * base-256 to base-62 conversion; do not guess a track from its list index. */
static void gid_to_track_uri(const uint8_t gid[16], char uri[64])
{
    static const char digits[] =
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    uint8_t bytes[16];
    char id[23];
    memcpy(bytes, gid, sizeof bytes);
    for (int k = 21; k >= 0; --k) {
        unsigned int carry = 0;
        for (int i = 0; i < 16; ++i) {
            unsigned int value = (carry << 8) | bytes[i];
            bytes[i] = (uint8_t)(value / 62u);
            carry = value % 62u;
        }
        id[k] = digits[carry];
    }
    id[22] = '\0';
    snprintf(uri, 64, "spotify:track:%s", id);
}

static int valid_track_uri(const char *uri)
{
    if (!uri || strncmp(uri, "spotify:track:", 14) != 0 ||
        strlen(uri) != 36u) return 0;
    const char *id = uri + 14;
    for (int i = 0; i < 22; ++i) {
        char c = id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z'))) return 0;
    }
    return 1;
}

static int index_of(const char *track_uri, int count)
{
    if (strncmp(track_uri, "spotify:track:", 14)) return -1;
    for (int i = 0; i < count; ++i)
        if (!strcmp(play_tracks[i].id, track_uri + 14)) return i;
    return -1;
}

static void start_context(const char *context_uri, const char *track_uri, int fallback_index,
                          int position_ms, int paused, int shuffle, int repeat,
                          int is_transfer)
{
    int n = load_context(context_uri);
    if (n < 0) n = 0;
    int idx = index_of(track_uri, n);
    /* Transfer may refer to a song outside the first 500 context tracks,
     * or the context service may return no tracks. In either case use the
     * exact song the PC sent, not the first song of the playlist. */
    if (idx < 0 && valid_track_uri(track_uri)) {
        int slot = n < MAX_CONNECT_TRACKS ? n++ : MAX_CONNECT_TRACKS - 1;
        memset(&play_tracks[slot], 0, sizeof play_tracks[slot]);
        copy_text(play_tracks[slot].id, sizeof play_tracks[slot].id,
                  track_uri + 14, 22u);
        spotify_sp_track_details(session->client_token, session->access_token,
                                 &play_tracks[slot], 1);
        idx = slot;
        log_printf("CONNECT: exact transferred track outside loaded context\n");
    }
    if (n <= 0 || idx < 0) {
        if (fallback_index < 0) {
            log_printf("CONNECT: transfer has no resolvable current track; refusing fallback\n");
            return;
        }
        if (n <= 0) {
            log_printf("CONNECT: context has no playable songs\n");
            return;
        }
        idx = fallback_index < n ? fallback_index : 0;
    }
    connect_command c;
    memset(&c, 0, sizeof c);
    c.type = CONNECT_PLAY;
    c.is_transfer = is_transfer;
    c.tracks = play_tracks;
    c.count = n;
    c.index = idx;
    c.position_ms = position_ms;
    c.paused = paused;
    c.shuffle = shuffle;
    c.repeat = repeat;
    copy_text(c.context_uri, sizeof c.context_uri, context_uri, strlen(context_uri));
    play_tracks_busy = 1;
    post(&c);
    log_printf("CONNECT: playing %d songs from index %d at %d s\n", n, idx, position_ms / 1000);
}

/* BG-24: use a bounded window of real transfer/context tracks. The
 * Dealer owns these scratch buffers; the UI owns play_tracks until it
 * acknowledges CONNECT_PLAY. No allocation proportional to playlist size. */
#define TRANSFER_WINDOW 64
#define TRANSFER_BEFORE 8
#define TRANSFER_EXPLICIT 32
static spotify_track transfer_queue[TRANSFER_EXPLICIT];

/* ContextTrack { uri=1, uid=2, gid=3 }. */
static int read_context_track(const uint8_t *data, size_t len, spotify_track *out,
                              char *uid, size_t uid_cap)
{
    char uri[64] = "", gid[64] = "";
    pb_reader r;
    pb_field f;
    memset(out, 0, sizeof *out);
    out->source_index = -1;
    if (uid && uid_cap) uid[0] = '\0';
    pb_init(&r, data, len);
    while (pb_next(&r, &f) == 1) {
        if (f.wire != 2) continue;
        if (f.field == 1) copy_text(uri, sizeof uri, (const char *)f.data, f.len);
        if (f.field == 2 && uid && uid_cap)
            copy_text(uid, uid_cap, (const char *)f.data, f.len);
        if (f.field == 3 && f.len == 16) gid_to_track_uri(f.data, gid);
    }
    if (!valid_track_uri(uri) && valid_track_uri(gid))
        copy_text(uri, sizeof uri, gid, strlen(gid));
    if (!valid_track_uri(uri)) return 0;
    copy_text(out->id, sizeof out->id, uri + 14, 22);
    return 1;
}

/* Context.pages(5) -> ContextPage.tracks(4). Keep at most eight
 * predecessors and a small forward window. UID wins over a repeated URI.
 * Do not claim a remote index for a partial embedded context page. */
static int embedded_window(const uint8_t *data, size_t len, const char *id,
                           const char *wanted_uid, int *current)
{
    int n = 0, matches = 0;
    *current = -1;
    if (!data || !len) return 0;
    pb_reader r;
    pb_field f;
    pb_init(&r, data, len);
    while (pb_next(&r, &f) == 1) {
        if (f.field != 5 || f.wire != 2) continue;
        pb_reader page;
        pb_field item;
        pb_init(&page, f.data, f.len);
        while (pb_next(&page, &item) == 1) {
            if (item.field != 4 || item.wire != 2) continue;
            spotify_track t;
            char uid[96];
            if (!read_context_track(item.data, item.len, &t, uid, sizeof uid)) continue;
            int match = !strcmp(t.id, id) &&
                        (!wanted_uid[0] || !strcmp(uid, wanted_uid));
            if (match) ++matches;
            if (*current < 0 && match) {
                *current = n;
                play_tracks[n++] = t;
            } else if (*current >= 0) {
                if (n < TRANSFER_WINDOW) play_tracks[n++] = t;
            } else {
                if (n == TRANSFER_BEFORE) {
                    memmove(play_tracks, play_tracks + 1,
                            (TRANSFER_BEFORE - 1u) * sizeof play_tracks[0]);
                    --n;
                }
                play_tracks[n++] = t;
            }
        }
    }
    if (matches != 1) { *current = -1; return 0; }
    return n;
}

/* Queue.tracks(1) are user-queued songs, not the entire upcoming context.
 * When is_playing_queue(2) is true, the first item is the current song.
 * Only skip it when that identity agrees with Playback.current_track. */
static int read_transfer_queue(const uint8_t *data, size_t len, const char *id,
                               int *playing_queue, int *queue_current_known)
{
    *playing_queue = 0;
    *queue_current_known = 0;
    if (!data || !len) return 0;
    pb_reader r;
    pb_field f;
    pb_init(&r, data, len);
    while (pb_next(&r, &f) == 1)
        if (f.field == 2 && f.wire == 0) *playing_queue = f.varint != 0;
    int n = 0, ordinal = 0;
    pb_init(&r, data, len);
    while (pb_next(&r, &f) == 1 && n < TRANSFER_EXPLICIT) {
        if (f.field != 1 || f.wire != 2) continue;
        spotify_track t;
        int first = ordinal++ == 0;
        if (!read_context_track(f.data, f.len, &t, NULL, 0)) continue;
        if (first && *playing_queue) {
            if (strcmp(t.id, id)) return 0; /* inconsistent current identity */
            *queue_current_known = 1;
            continue;
        }
        transfer_queue[n++] = t;
    }
    if (*playing_queue && !*queue_current_known) return 0;
    return n;
}

static int start_transfer_window(const char *context_uri, const char *track_uri,
                                  const char *uid, const uint8_t *context_data,
                                  size_t context_len, const uint8_t *queue_data,
                                  size_t queue_len, int position_ms, int paused,
                                  int shuffle, int repeat, int extrapolate)
{
    const char *id = track_uri + 14;
    while (play_tracks_busy && !quit) sceKernelDelayThread(10000);
    if (quit) return 0;
    SceInt64 started = sceKernelGetSystemTimeWide();
    int queued_now, queued_known;
    int queued_count = read_transfer_queue(queue_data, queue_len, id,
                                            &queued_now, &queued_known);
    /* Publish a truthful loading state before potentially slow playlist I/O.
     * This announces intent, not proof that Spotify handed over ownership. */
    if (online && !status_now.active) {
        connect_status loading;
        memset(&loading, 0, sizeof loading);
        loading.active = 1;
        loading.playing = !paused;
        loading.buffering = 1;
        loading.queued_current = queued_known;
        loading.position_ms = (unsigned int)position_ms;
        loading.volume = status_now.volume;
        loading.shuffle = shuffle >= 0 ? shuffle : status_now.shuffle;
        loading.repeat = repeat >= 0 ? repeat : status_now.repeat;
        copy_text(loading.track_id, sizeof loading.track_id, id, strlen(id));
        copy_text(loading.track_uid, sizeof loading.track_uid, uid, strlen(uid));
        copy_text(loading.context_uri, sizeof loading.context_uri, context_uri, strlen(context_uri));
        for (int i = 0; i < queued_count && i < CONNECT_NEIGHBORS; ++i) {
            copy_text(loading.next[i].id, sizeof loading.next[i].id,
                      transfer_queue[i].id, strlen(transfer_queue[i].id));
            loading.next[i].queued = 1;
            ++loading.next_count;
        }
        copy_text(pending_track, sizeof pending_track, id, strlen(id));
        pending_until_us = started + 15000000ll;
        log_printf("CONNECT: publishing transfer loading state before context lookup\n");
        put_state_snapshot(4, &loading);
    }

    int n = 0, idx = -1;
    const char *source = "current-only";
    /* Shuffled context order and a queued current track cannot safely be
     * reconstructed from an unshuffled playlist. Use explicit queue only. */
    if (!queued_now && shuffle == 0) {
        n = embedded_window(context_data, context_len, id, uid, &idx);
        if (n > 0) source = "embedded-uid-or-uri";
        else if (!strncmp(context_uri, "spotify:playlist:", 17) &&
                 strlen(context_uri + 17) == 22) {
            n = spotify_sp_playlist_window(session->client_token, session->access_token,
                                           context_uri + 17, id, play_tracks,
                                           TRANSFER_WINDOW, TRANSFER_BEFORE, &idx);
            if (n > 0 && idx >= 0) source = "playlist-paged-uri";
        } else {
            /* Preserve normal album / Liked Songs transfer behavior when
             * the exact current song can be found in the existing ID page.
             * Do not fetch metadata for the whole 500-entry page. */
            int loaded = load_context_ids(context_uri);
            int found = -1, matches = 0;
            for (int i = 0; i < loaded; ++i) {
                if (!strcmp(play_tracks[i].id, id)) {
                    found = i;
                    ++matches;
                }
            }
            if (matches == 1) {
                int first = found > TRANSFER_BEFORE ? found - TRANSFER_BEFORE : 0;
                n = loaded - first;
                if (n > TRANSFER_WINDOW) n = TRANSFER_WINDOW;
                memmove(play_tracks, play_tracks + first,
                        (size_t)n * sizeof play_tracks[0]);
                idx = found - first;
                /* The older context scanner does not preserve raw page
                 * positions, so these local indices are not Spotify indices. */
                for (int i = 0; i < n; ++i) play_tracks[i].source_index = -1;
                source = "context-id-page";
            }
        }
    }
    if (n <= 0 || idx < 0 || idx >= n) {
        memset(&play_tracks[0], 0, sizeof play_tracks[0]);
        copy_text(play_tracks[0].id, sizeof play_tracks[0].id, id, strlen(id));
        play_tracks[0].source_index = -1;
        idx = 0;
        n = 1;
    }
    /* Insert the explicit queue immediately after the current track;
     * repetitions are intentional and must not be de-duplicated. */
    int insert = idx + 1;
    if (queued_count > 0) {
        memmove(play_tracks + insert + queued_count, play_tracks + insert,
                (size_t)(n - insert) * sizeof play_tracks[0]);
        memcpy(play_tracks + insert, transfer_queue,
               (size_t)queued_count * sizeof play_tracks[0]);
        n += queued_count;
    }
    for (int i = 0; i < n && !quit; i += SPOTIFY_DETAILS_BATCH) {
        int batch = n - i < SPOTIFY_DETAILS_BATCH ? n - i : SPOTIFY_DETAILS_BATCH;
        spotify_sp_track_details(session->client_token, session->access_token,
                                 play_tracks + i, batch);
    }
    if (quit) return 0;
    int64_t delay = (sceKernelGetSystemTimeWide() - started) / 1000;
    if (extrapolate && !paused && position_ms > 0 && delay > 0 && delay <= 15000 &&
        position_ms <= 2147483647 - delay) {
        int64_t target = (int64_t)position_ms + delay;
        if (!play_tracks[idx].duration_ms || target < play_tracks[idx].duration_ms)
            position_ms = (int)target;
    }
    /* Like the reference Connect clients, publish the prepared transfer
     * state before returning a successful Dealer reply. The UI must not
     * start an unvalidated command after a rejected state write. */
    connect_status ready;
    memset(&ready, 0, sizeof ready);
    ready.active = 1;
    ready.playing = !paused;
    ready.buffering = 1;
    ready.queued_current = queued_known;
    ready.position_ms = (unsigned int)position_ms;
    ready.duration_ms = play_tracks[idx].duration_ms;
    ready.volume = status_now.volume;
    ready.shuffle = shuffle >= 0 ? shuffle : status_now.shuffle;
    ready.repeat = repeat >= 0 ? repeat : status_now.repeat;
    ready.queue_revision = put_message_id + 1u;
    if (!queued_known && play_tracks[idx].source_index >= 0) {
        ready.has_context_index = 1;
        ready.context_index = play_tracks[idx].source_index;
    }
    copy_text(ready.track_id, sizeof ready.track_id, id, strlen(id));
    copy_text(ready.track_uid, sizeof ready.track_uid, uid, strlen(uid));
    copy_text(ready.context_uri, sizeof ready.context_uri, context_uri, strlen(context_uri));
    int first = idx > CONNECT_NEIGHBORS ? idx - CONNECT_NEIGHBORS : 0;
    for (int i = first; i < idx; ++i) {
        connect_neighbor *t = &ready.prev[ready.prev_count++];
        copy_text(t->id, sizeof t->id, play_tracks[i].id, strlen(play_tracks[i].id));
    }
    for (int i = idx + 1; i < n && ready.next_count < CONNECT_NEIGHBORS; ++i) {
        connect_neighbor *t = &ready.next[ready.next_count++];
        copy_text(t->id, sizeof t->id, play_tracks[i].id, strlen(play_tracks[i].id));
        t->queued = i >= insert && i < insert + queued_count;
    }
    int state_http = online ? put_state_snapshot(4, &ready) : -1;
    log_printf("CONNECT: prepared transfer state HTTP %d before reply\n", state_http);
    if (state_http != 200) {
        pending_track[0] = '\0';
        status_sent_seq = status_seq - 1u;
        return 0;
    }
    connect_command cmd;
    memset(&cmd, 0, sizeof cmd);
    cmd.type = CONNECT_PLAY;
    cmd.is_transfer = 1;
    cmd.preserve_order = 1;
    cmd.tracks = play_tracks;
    cmd.count = n;
    cmd.index = idx;
    cmd.position_ms = position_ms;
    cmd.paused = paused;
    cmd.shuffle = shuffle;
    cmd.repeat = repeat;
    cmd.explicit_first = queued_known ? idx : insert;
    cmd.explicit_count = queued_count + queued_known;
    copy_text(cmd.current_uid, sizeof cmd.current_uid, uid, strlen(uid));
    copy_text(cmd.context_uri, sizeof cmd.context_uri, context_uri, strlen(context_uri));
    copy_text(pending_track, sizeof pending_track, id, strlen(id));
    pending_until_us = sceKernelGetSystemTimeWide() + 5000000ll;
    play_tracks_busy = 1;
    post(&cmd);
    log_printf("CONNECT: transfer window source=%s count=%d current=%d source_index=%d explicit=%d shuffle=%d position=%d ms\n",
               source, n, idx, play_tracks[idx].source_index, queued_count, shuffle, position_ms);
    return 1;
}

/* TransferState (transfer_state.proto): options 1, playback 2, session 3, queue 4. */
static int handle_transfer(const uint8_t *data, size_t len)
{
    char context_uri[96] = "", track_uri[64] = "";
    char current_uid[96] = "", session_uid[96] = "";
    const uint8_t *context_data = NULL, *queue_data = NULL, *origin_data = NULL;
    size_t context_len = 0, queue_len = 0, origin_len = 0;
    char original_session[128] = "", context_url[512] = "";
    char gid_uri[64] = "", associated_uri[64] = "", associated_gid_uri[64] = "";
    int64_t timestamp = 0, position = 0, associated_position = 0;
    int has_playback = 0, has_timestamp = 0, has_position = 0;
    int has_associated_position = 0;
    int paused = 0, shuffle = -1, repeat = -1;
    pb_reader r;
    pb_field f;
    pb_init(&r, data, len);
    while (pb_next(&r, &f) == 1) {
        if (f.wire != 2) continue;
        pb_reader in;
        pb_field g;
        pb_init(&in, f.data, f.len);
        if (f.field == 1) {             /* ContextPlayerOptions */
            int rc = 0, rt = 0;
            shuffle = 0;
            while (pb_next(&in, &g) == 1) {
                if (g.field == 1 && g.wire == 0) shuffle = g.varint != 0;
                if (g.field == 2 && g.wire == 0) rc = g.varint != 0;
                if (g.field == 3 && g.wire == 0) rt = g.varint != 0;
            }
            repeat = rt ? 2 : rc ? 1 : 0;
        } else if (f.field == 2) {      /* Playback */
            has_playback = 1;
            while (pb_next(&in, &g) == 1) {
                if (g.field == 1 && g.wire == 0) {
                    timestamp = (int64_t)g.varint;
                    has_timestamp = 1;
                }
                if (g.field == 2 && g.wire == 0) {
                    position = (int32_t)g.varint;
                    has_position = 1;
                }
                if (g.field == 4 && g.wire == 0) paused = g.varint != 0;
                if ((g.field == 5 || g.field == 6) && g.wire == 2) {
                    /* Both current and associated track are ContextTrack:
                     * URI=1, GID=3. Never substitute associated position
                     * unless the two song identities actually agree. */
                    char *target_uri = g.field == 5 ? track_uri : associated_uri;
                    char *target_gid = g.field == 5 ? gid_uri : associated_gid_uri;
                    pb_reader track;
                    pb_field t;
                    pb_init(&track, g.data, g.len);
                    while (pb_next(&track, &t) == 1) {
                        if (t.wire != 2) continue;
                        if (t.field == 1 && t.len > 0)
                            copy_text(target_uri, 64, (const char *)t.data, t.len);
                        if (t.field == 2 && g.field == 5)
                            copy_text(current_uid, sizeof current_uid,
                                      (const char *)t.data, t.len);
                        if (t.field == 3 && t.len == 16u)
                            gid_to_track_uri(t.data, target_gid);
                    }
                }
                if (g.field == 7 && g.wire == 0) {
                    associated_position = (int32_t)g.varint;
                    has_associated_position = 1;
                }
            }
        } else if (f.field == 3) {      /* Session: context 2 { uri 1 } */
            const uint8_t *uri, *uid;
            size_t uri_len, uid_len;
            if (pb_find_bytes(f.data, f.len, 2, &context_data, &context_len) == 0 &&
                pb_find_bytes(context_data, context_len, 1, &uri, &uri_len) == 0)
                copy_text(context_uri, sizeof context_uri, (const char *)uri, uri_len);
            if (pb_find_bytes(f.data, f.len, 3, &uid, &uid_len) == 0)
                copy_text(session_uid, sizeof session_uid, (const char *)uid, uid_len);
            if (pb_find_bytes(f.data, f.len, 9, &uid, &uid_len) == 0 &&
                uid_len < sizeof original_session)
                copy_text(original_session, sizeof original_session,
                          (const char *)uid, uid_len);
            if (context_data &&
                pb_find_bytes(context_data, context_len, 2, &uri, &uri_len) == 0 &&
                uri_len < sizeof context_url)
                copy_text(context_url, sizeof context_url, (const char *)uri, uri_len);
            pb_find_bytes(f.data, f.len, 1, &origin_data, &origin_len);
        } else if (f.field == 4) {
            queue_data = f.data;
            queue_len = f.len;
        }
    }
    if (!valid_track_uri(track_uri) && valid_track_uri(gid_uri)) {
        copy_text(track_uri, sizeof track_uri, gid_uri, strlen(gid_uri));
        log_printf("CONNECT: transfer current song resolved from GID\n");
    }
    if (!valid_track_uri(track_uri)) {
        log_printf("CONNECT: transfer contains no valid current track (URI/GID)\n");
        return 0;
    }
    int same_associated_track =
        (valid_track_uri(associated_uri) && !strcmp(track_uri, associated_uri)) ||
        (valid_track_uri(associated_gid_uri) && !strcmp(track_uri, associated_gid_uri));
    log_printf("CONNECT: transfer fields playback=%d timestamp=%d position=%d associated_position=%d associated_same_track=%d\n",
               has_playback, has_timestamp, has_position,
               has_associated_position, same_associated_track);
    if ((!has_position || position == 0) && has_associated_position &&
        associated_position > 0 && same_associated_track) {
        position = associated_position;
        log_printf("CONNECT: using associated position for matching current track (%d ms)\n",
                   (int)position);
    }
    /* Keep raw position and clock delta distinct in the log. No absolute
     * timestamps or session identifiers are needed for diagnosis. */
    int64_t elapsed = has_timestamp && timestamp > 0 ? now_ms() - timestamp : -1;
    int extrapolate = !paused && position > 0 && elapsed >= 0 && elapsed < 15000;
    log_printf("CONNECT: transfer raw position=%d ms sender_age=%lld ms extrapolate=%d uid=%d\n",
               (int)position, (long long)elapsed, extrapolate, current_uid[0] != 0);
    if (extrapolate) position += elapsed;
    else if (position == 0 || elapsed >= 15000) {
        int recovered = 0;
        if (source_position(track_uri, current_uid, paused, &recovered)) {
            position = recovered;
            extrapolate = !paused;
            log_printf("CONNECT: transfer using matched active-source position=%d ms\n", recovered);
        }
    }
    if (position < 0) position = 0;
    if (position > 2147483647ll) position = 2147483647ll;
    log_printf("CONNECT: transfer current song resolved; position=%d ms; %s\n",
               (int)position, paused ? "paused" : "playing");
    if (!context_uri[0] || !strcmp(context_uri, "-"))
        copy_text(context_uri, sizeof context_uri, track_uri, strlen(track_uri));
    /* Repeated transfers to the currently audible song are idempotent.
     * Avoid reloading the context and resetting the decoder or position.
     * Publish the acknowledgement to keep remote control in sync. */
    if (!paused && status_now.active && status_now.playing &&
        !strcmp(status_now.track_id, track_uri + 14) &&
        !strcmp(status_now.context_uri, context_uri)) {
        log_printf("CONNECT: duplicate transfer ignored; keeping current playback\n");
        return online && put_state(4) == 200;
    }
    clear_transfer_session();
    copy_text(transferred_session_id, sizeof transferred_session_id,
              original_session, strlen(original_session));
    copy_text(transferred_context, sizeof transferred_context,
              context_uri, strlen(context_uri));
    copy_text(transferred_context_url, sizeof transferred_context_url,
              context_url, strlen(context_url));
    save_transfer_origin(origin_data, origin_len);
    transfer_anchor_ms = has_timestamp ? timestamp : 0;
    log_printf("CONNECT: transfer session original_present=%d context_url_present=%d origin_present=%d\n",
               original_session[0] != 0, context_url[0] != 0, transferred_origin_len != 0);
    /* Session UID is a context anchor, not the UID of a queued song.
     * Prefer the UID attached to Playback.current_track. */
    if (!current_uid[0] && session_uid[0] && !queue_len)
        copy_text(current_uid, sizeof current_uid, session_uid, strlen(session_uid));
    return start_transfer_window(context_uri, track_uri, current_uid,
                                 context_data, context_len, queue_data, queue_len,
                                 (int)position, paused, shuffle, repeat, extrapolate);
}

static void handle_play(const char *json)
{
    char context_uri[96] = "", track_uri[64] = "";
    const char *ctx = strstr(json, "\"context\"");
    if (ctx) json_str(ctx, "uri", context_uri, sizeof context_uri);
    json_str(json, "track_uri", track_uri, sizeof track_uri);
    int index = (int)json_num(json, "track_index", -1);
    int seek = (int)json_num(json, "seek_to", 0);
    if (!context_uri[0] && track_uri[0])
        copy_text(context_uri, sizeof context_uri, track_uri, strlen(track_uri));
    if (!context_uri[0]) return;
    /* Explicit PLAY may omit a track identifier; retain its index/first-track
     * fallback. Incoming TRANSFER does not use this fallback. */
    start_context(context_uri, track_uri, index >= 0 ? index : 0,
                  seek, 0, -1, -1, 0);
}

/* A player command; returns 1 when handled. */
static int handle_command(const char *json)
{
    char endpoint[48];
    if (json_str(json, "endpoint", endpoint, sizeof endpoint) < 0) return 0;
    last_command_device[0] = '\0';
    json_str(json, "sent_by_device_id", last_command_device, sizeof last_command_device);
    last_command_id = (unsigned int)json_num(json, "message_id", 0);
    log_printf("CONNECT: command %s id=%u sender_present=%d\n",
               endpoint, last_command_id, last_command_device[0] != 0);

    connect_command c;
    memset(&c, 0, sizeof c);
    c.shuffle = c.repeat = -1;
    if (!strcmp(endpoint, "transfer")) {
        size_t len;
        const char *data = json_str_span(json, "data", &len);
        if (!data) return 0;
        uint8_t *raw = malloc(len * 3 / 4 + 4);
        if (!raw) return 0;
        size_t n = base64_decode(data, len, raw, len * 3 / 4 + 4);
        int accepted = n > 0 && handle_transfer(raw, n);
        free(raw);
        return accepted;
    }
    if (!strcmp(endpoint, "play")) {
        handle_play(json);
        return 1;
    }
    if (!strcmp(endpoint, "pause")) c.type = CONNECT_PAUSE;
    else if (!strcmp(endpoint, "resume")) c.type = CONNECT_RESUME;
    else if (!strcmp(endpoint, "skip_next")) c.type = CONNECT_NEXT;
    else if (!strcmp(endpoint, "skip_prev")) c.type = CONNECT_PREV;
    else if (!strcmp(endpoint, "seek_to")) {
        c.type = CONNECT_SEEK;
        c.value = (int)json_num(json, "value", 0);
    } else if (!strcmp(endpoint, "set_shuffling_context")) {
        c.type = CONNECT_SHUFFLE;
        c.value = (int)json_num(json, "value", 0);
    } else if (!strcmp(endpoint, "set_repeating_context")) {
        c.type = CONNECT_REPEAT_CONTEXT;
        c.value = (int)json_num(json, "value", 0);
    } else if (!strcmp(endpoint, "set_repeating_track")) {
        c.type = CONNECT_REPEAT_TRACK;
        c.value = (int)json_num(json, "value", 0);
    } else if (!strcmp(endpoint, "set_options")) {
        long long v = json_num(json, "shuffling_context", -1);
        if (v >= 0) {
            c.type = CONNECT_SHUFFLE;
            c.value = (int)v;
            post(&c);
        }
        v = json_num(json, "repeating_track", -1);
        if (v > 0) {
            c.type = CONNECT_REPEAT_TRACK;
            c.value = 1;
            post(&c);
            return 1;
        }
        v = json_num(json, "repeating_context", -1);
        if (v >= 0) {
            c.type = CONNECT_REPEAT_CONTEXT;
            c.value = (int)v;
            post(&c);
        }
        return 1;
    } else {
        return 0;
    }
    post(&c);
    return 1;
}

/* ------------------------------------------------------------ websocket */

static int ws_send(int opcode, const void *data, size_t len)
{
    static uint8_t frame[4096];
    if (len + 14 > sizeof frame) return -1;
    size_t h = 0;
    frame[h++] = (uint8_t)(0x80 | opcode);
    if (len < 126) {
        frame[h++] = (uint8_t)(0x80 | len);
    } else {
        frame[h++] = 0x80 | 126;
        frame[h++] = (uint8_t)(len >> 8);
        frame[h++] = (uint8_t)len;
    }
    const unsigned int mask = next_random();
    uint8_t m[4] = { (uint8_t)(mask >> 24), (uint8_t)(mask >> 16), (uint8_t)(mask >> 8),
                     (uint8_t)mask };
    memcpy(frame + h, m, 4);
    h += 4;
    const uint8_t *in = data;
    for (size_t i = 0; i < len; ++i) frame[h + i] = in[i] ^ m[i & 3];
    return tls_write_all(ws, frame, h + len);
}

static int reply(const char *key, int success)
{
    char msg[768];
    /* The reply key is a JSON string. Re-escape the decoded key. */
    char escaped[512];
    size_t j = 0;
    for (size_t i = 0; key[i]; ++i) {
        unsigned char ch = (unsigned char)key[i];
        if (ch < 0x20 || j + 2 >= sizeof escaped) return -1;
        if (ch == '"' || ch == '\\') escaped[j++] = '\\';
        escaped[j++] = (char)ch;
    }
    escaped[j] = '\0';
    int n = snprintf(msg, sizeof msg,
                     "{\"type\":\"reply\",\"key\":\"%s\",\"payload\":{\"success\":%s}}", escaped,
                     success ? "true" : "false");
    if (n <= 0 || (size_t)n >= sizeof msg) return -1;
    return ws_send(1, msg, (size_t)n);
}

/* ClusterUpdate { cluster 1 { active_device_id 2 } }: another device took
 * over when it is active and not us. */
static void handle_cluster(const uint8_t *data, size_t len)
{
    const uint8_t *cluster, *active;
    size_t cluster_len, active_len;
    if (pb_find_bytes(data, len, 1, &cluster, &cluster_len) < 0) return;
    observe_cluster(cluster, cluster_len, 0);
    if (pb_find_bytes(cluster, cluster_len, 2, &active, &active_len) < 0 || active_len == 0)
        return;
    const int us = active_len == strlen(SPOTIFY_DEVICE_ID) &&
                   !memcmp(active, SPOTIFY_DEVICE_ID, active_len);
    static int last_active_is_us = -1;
    if (last_active_is_us != us) {
        log_printf("CONNECT: cluster active device is %s\n",
                   us ? "PSP" : "another player");
        last_active_is_us = us;
    }
    if (us) ownership_confirmed = 1;
    if (!us && status_now.active && status_now.playing) {
        log_printf("CONNECT: release ownership_confirmed=%d source_anchor_delta=%lld ms\n",
                   ownership_confirmed,
                   (long long)(transfer_anchor_ms > 0 && source_state.timestamp_ms > 0 ?
                       source_state.timestamp_ms - transfer_anchor_ms : 0));
        connect_command c;
        memset(&c, 0, sizeof c);
        c.type = CONNECT_RELEASE;
        post(&c);
        log_printf("CONNECT: %s\n", ownership_confirmed ?
                   "another device took over" : "handoff never confirmed; another player active");
    }
}

static void handle_message(char *json)
{
    char type[16];
    if (json_str(json, "type", type, sizeof type) < 0) return;
    if (!strcmp(type, "request")) {
        char key[256] = "", ident[96] = "";
        if (json_str(json, "key", key, sizeof key) < 0 || !key[0]) return;
        json_str(json, "message_ident", ident, sizeof ident);
        size_t len = 0;
        const char *b64 = json_str_span(json, "compressed", &len);
        uint8_t *payload = NULL;
        const char *command = NULL;
        if (b64) {
            if (decode_payload(b64, len, &payload) > 0) command = (const char *)payload;
        } else {
            /* Without gzip support the command comes as plain JSON:
             * "payload":{"message_id":..,"command":{"endpoint":..}}. */
            command = strstr(json, "\"payload\"");
        }
        /* Ordinary commands retain the low-latency acknowledgement.
         * Transfer is different: validate and publish before replying,
         * matching the reference client's transaction ordering. */
        char endpoint[48] = "";
        if (command) json_str(command, "endpoint", endpoint, sizeof endpoint);
        static const char *const known[] = {
            "transfer", "play", "pause", "resume", "skip_next", "skip_prev", "seek_to",
            "set_shuffling_context", "set_repeating_context", "set_repeating_track",
            "set_options",
        };
        int ok = 0;
        for (size_t i = 0; i < sizeof known / sizeof known[0]; ++i)
            ok |= !strcmp(endpoint, known[i]);
        int transfer = ok && !strcmp(endpoint, "transfer");
        if (transfer) ok = handle_command(command);
        int reply_status = reply(key, ok);
        log_printf("CONNECT: request %s %s, reply %s%s transport=%d\n", ident,
                   endpoint[0] ? endpoint : "?", ok ? "ok" : "failed",
                   transfer ? " after state" : "", reply_status);
        if (ok && !transfer) handle_command(command);
        else if (!ok && !transfer) log_printf("CONNECT: request rejected or unsupported\n");
        free(payload);
        return;
    }
    char uri[160] = "";
    json_str(json, "uri", uri, sizeof uri);
    if (strcmp(type, "message") != 0) {
        if (strcmp(type, "pong") != 0)
            log_printf("CONNECT: dealer %s %s (%u bytes)\n", type, uri,
                       (unsigned int)strlen(json));
        return;
    }
    /* The pusher URI embeds connection identifiers. Do not log them. */
    if (!strncmp(uri, "hm://pusher/v1/connections/", 27))
        log_printf("CONNECT: pusher connection message (%u bytes)\n",
                   (unsigned int)strlen(json));
    else
        log_printf("CONNECT: message %s (%u bytes)\n", uri, (unsigned int)strlen(json));
    if (!strncmp(uri, "hm://pusher/v1/connections/", 27)) {
        if (json_str(json, "Spotify-Connection-Id", connection_id, sizeof connection_id) > 0) {
            int st = put_state(3);      /* NEW_DEVICE */
            online = st == 200;
            log_printf("CONNECT: %s as \"%s\"\n", online ? "online" : "registration failed",
                       device_name);
        }
        return;
    }
    const char *payloads = strstr(json, "\"payloads\"");
    if (!payloads) return;
    /* The first string in the "payloads" array. */
    const char *b64 = strchr(payloads + 10, '[');
    b64 = b64 ? strchr(b64, '"') : NULL;
    if (!b64) return;
    ++b64;
    const char *end = strchr(b64, '"');
    if (!end) return;
    uint8_t *payload = NULL;
    int n = decode_payload(b64, (size_t)(end - b64), &payload);
    if (n <= 0) {
        free(payload);
        return;
    }
    if (!strncmp(uri, "hm://connect-state/v1/cluster", 29)) {
        handle_cluster(payload, (size_t)n);
    } else if (!strncmp(uri, "hm://connect-state/v1/connect/volume", 36)) {
        /* SetVolumeCommand { volume 1 } in 0..65535 */
        pb_reader r;
        pb_field f;
        pb_init(&r, payload, (size_t)n);
        while (pb_next(&r, &f) == 1)
            if (f.field == 1 && f.wire == 0) {
                connect_command c;
                memset(&c, 0, sizeof c);
                c.type = CONNECT_VOLUME;
                c.value = (int)(f.varint * 100u / 65535u);
                post(&c);
            }
    }
    free(payload);
}

/* One dealer connection, until it drops or the app quits. */
static void run_dealer(void)
{
    static uint8_t rx[RX_CAP];
    static char msg[MSG_CAP + 1];
    online = 0;
    last_server_owner = -1;
    memset(&source_state, 0, sizeof source_state);
    connection_id[0] = '\0';
    ws_sock = http_connect(DEALER_HOST, 443);
    if (ws_sock < 0) return;
    ws = tls_open(ws_sock, DEALER_HOST);
    if (!ws) {
        sceNetInetClose(ws_sock);
        return;
    }
    uint8_t nonce[16];
    for (int i = 0; i < 16; ++i) nonce[i] = (uint8_t)next_random();
    char key[32];
    base64_encode(nonce, sizeof nonce, key);
    static char request[1536];
    int n = snprintf(request, sizeof request,
                     "GET /?access_token=%s HTTP/1.1\r\nHost: " DEALER_HOST "\r\n"
                     "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n",
                     session->access_token, key);
    size_t rx_len = 0;
    if (n <= 0 || (size_t)n >= sizeof request || tls_write_all(ws, request, (size_t)n) < 0)
        goto done;
    /* Upgrade response headers. */
    for (int waited = 0; waited < 50; ) {
        int r = tls_read_wait(ws, rx + rx_len, sizeof rx - rx_len - 1, 200);
        if (r < 0) goto done;
        if (r == 0) { ++waited; continue; }
        rx_len += (size_t)r;
        rx[rx_len] = 0;
        char *end = strstr((char *)rx, "\r\n\r\n");
        if (!end) continue;
        if (strncmp((char *)rx, "HTTP/1.1 101", 12) != 0) {
            log_printf("CONNECT: dealer refused the websocket\n");
            goto done;
        }
        size_t used = (size_t)(end + 4 - (char *)rx);
        memmove(rx, rx + used, rx_len - used);
        rx_len -= used;
        break;
    }

    SceInt64 last_ping = sceKernelGetSystemTimeWide();
    size_t msg_len = 0, skip = 0;
    while (!quit) {
        int r = tls_read_wait(ws, rx + rx_len, sizeof rx - rx_len, 200);
        if (r < 0) {
            log_printf("CONNECT: websocket TLS read failed (%d)\n", r);
            break;
        }
        rx_len += (size_t)r;
        /* Frames that do not fit are skipped (huge cluster pushes). */
        if (skip) {
            size_t k = skip < rx_len ? skip : rx_len;
            memmove(rx, rx + k, rx_len - k);
            rx_len -= k;
            skip -= k;
        }
        while (!skip && rx_len >= 2) {
            const int fin = rx[0] & 0x80, op = rx[0] & 0x0F;
            uint64_t plen = rx[1] & 0x7F;
            size_t pos = 2;
            if (plen == 126) {
                if (rx_len < 4) break;
                plen = ((uint64_t)rx[2] << 8) | rx[3];
                pos = 4;
            } else if (plen == 127) {
                if (rx_len < 10) break;
                plen = 0;
                for (int i = 0; i < 8; ++i) plen = (plen << 8) | rx[2 + i];
                pos = 10;
            }
            if (rx[1] & 0x80) pos += 4;
            if (plen > RX_CAP - 16 || msg_len + plen > MSG_CAP) {
                log_printf("CONNECT: skipping a %u-byte frame\n", (unsigned int)plen);
                /* Drop this frame (and the message it belongs to). */
                skip = (size_t)plen + pos;
                msg_len = 0;
                size_t k = skip < rx_len ? skip : rx_len;
                memmove(rx, rx + k, rx_len - k);
                rx_len -= k;
                skip -= k;
                continue;
            }
            if (rx_len < pos + plen) break;
            const uint8_t *payload = rx + pos;
            if (op == 0 || op == 1 || op == 2) {
                memcpy(msg + msg_len, payload, (size_t)plen);
                msg_len += (size_t)plen;
                if (fin) {
                    msg[msg_len] = '\0';
                    handle_message(msg);
                    msg_len = 0;
                }
            } else if (op == 8) {
                unsigned int code = plen >= 2
                    ? ((unsigned int)payload[0] << 8) | payload[1] : 0;
                log_printf("CONNECT: websocket closed by server code=%u\n", code);
                goto done;      /* close: the thread reconnects */
            } else if (op == 9) {
                ws_send(10, payload, (size_t)plen);
            }
            const size_t used = pos + (size_t)plen;
            memmove(rx, rx + used, rx_len - used);
            rx_len -= used;
        }
        SceInt64 now = sceKernelGetSystemTimeWide();
        if (now - last_ping > PING_US) {
            if (ws_send(9, NULL, 0) < 0) {
                log_printf("CONNECT: websocket ping failed\n");
                break;
            }
            last_ping = now;
        }
        /* Do not overwrite the initial loading state with the UI's old
         * inactive snapshot before the new command reaches the player. */
        if (pending_track[0]) {
            if (status_now.active && !strcmp(status_now.track_id, pending_track)) {
                pending_track[0] = '\0';
            } else if (now >= pending_until_us) {
                pending_track[0] = '\0';
                log_printf("CONNECT: transfer UI pending expired\n");
                /* Force evaluation even if the UI stayed inactive. */
                status_sent_seq = status_seq - 1u;
            }
        }
        /* Publish what the UI plays, at most twice a second. */
        if (!pending_track[0] && online && status_seq != status_sent_seq &&
            now >= next_state_attempt_us && now_ms() - sent_at_ms > 500) {
            unsigned int publishing_seq = status_seq;
            if (status_changed()) {
                /* Only mark a status as published once Spotify accepted it.
                 * A failed inactive request must remain eligible for retry. */
                int reason = status_sent.active && !status_now.active
                           ? 7 /* BECAME_INACTIVE */ : 4 /* PLAYER_STATE_CHANGED */;
                int st = put_state(reason);
                if ((reason == 7 && st == 204) || (reason != 7 && st == 200)) {
                    status_sent_seq = publishing_seq;
                    next_state_attempt_us = 0;
                    state_retry_seconds = 0;
                } else {
                    /* A failed HTTP request is not a published state. Back
                     * off without changing the last successful timestamp. */
                    state_retry_seconds = state_retry_seconds
                        ? state_retry_seconds * 2u : 2u;
                    if (state_retry_seconds > 30u) state_retry_seconds = 30u;
                    next_state_attempt_us = sceKernelGetSystemTimeWide() +
                        (SceInt64)state_retry_seconds * 1000000ll;
                    log_printf("CONNECT: state retry delayed %u s\n",
                               state_retry_seconds);
                }
            } else {
                status_sent_seq = publishing_seq;
            }
        }
    }
done:
    online = 0;
    tls_close(ws);
    ws = NULL;
    sceNetInetClose(ws_sock);
    ws_sock = -1;
}

static int connect_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    int backoff = 2;
    while (!quit) {
        SceInt64 started = sceKernelGetSystemTimeWide();
        run_dealer();
        if (quit) break;
        /* A connection that lasted a while is a normal drop: retry soon. */
        if (sceKernelGetSystemTimeWide() - started > 60ll * 1000 * 1000) backoff = 2;
        log_printf("CONNECT: dealer connection closed, retrying in %d s\n", backoff);
        for (int i = 0; i < backoff * 10 && !quit; ++i) sceKernelDelayThread(100000);
        if (backoff < 60) backoff *= 2;
    }
    return 0;
}

/* ------------------------------------------------------------ public */

void connect_start(spotify_ctx *ctx, const char *name)
{
    if (thread >= 0) return;
    session = ctx;
    copy_text(device_name, sizeof device_name, name, strlen(name));
    /* Spotify's PlayerState requires a stable session identifier; do not
     * regenerate it on every websocket reconnect or state publication.
     * This is a correlation ID, not an authentication secret. */
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i)
        connect_session_id[i] = hex[next_random() & 15u];
    connect_session_id[32] = '\0';
    clear_transfer_session();
    put_message_id = 0;
    last_command_id = 0;
    last_command_device[0] = '\0';
    status_sent_seq = 0;
    next_state_attempt_us = 0;
    state_retry_seconds = 0;
    pending_track[0] = '\0';
    pending_until_us = 0;
    memset(&status_sent, 0, sizeof status_sent);
    quit = 0;
    thread = sceKernelCreateThread("connect", connect_thread, 0x30, 0x10000, 0, NULL);
    if (thread >= 0 && sceKernelStartThread(thread, 0, NULL) < 0) {
        sceKernelDeleteThread(thread);
        thread = -1;
    }
}

void connect_stop(void)
{
    if (thread < 0) return;
    quit = 1;
    mailbox_full = 0;
    play_tracks_busy = 0;
    SceUInt timeout = 5u * 1000u * 1000u;
    if (sceKernelWaitThreadEnd(thread, &timeout) < 0) sceKernelTerminateThread(thread);
    sceKernelDeleteThread(thread);
    thread = -1;
    online = 0;
}

int connect_online(void)
{
    return online;
}

int connect_poll(connect_command *out)
{
    if (!mailbox_full) return 0;
    *out = mailbox;
    mailbox_full = 0;
    return 1;
}

void connect_command_done(void)
{
    play_tracks_busy = 0;
}

void connect_report(const connect_status *s)
{
    if (memcmp(&status_now, s, sizeof *s) == 0) return;
    status_now = *s;
    ++status_seq;
}
