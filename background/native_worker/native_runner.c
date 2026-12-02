/* BG-19 native Spotify track session, no Windows audio sender.
 * Runs inside an opt-in USER PRX after the existing BG network worker has
 * connected a saved PSP WLAN profile. No GAME syscall hooks, no ME jobs.
 */
#include "native_runner.h"
#include "native_player.h"
#include "../../spotify/session.h"
#include "../../spotify/config.h"
#include "../../spotify/bg_game_selection.h"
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
/* Hardware-confirmed PSPotify EBOOT in Game Categories Lite. Look here
 * before scanning other folders, but retain the generic fallback. */
#define BG19_CONFIG_CATEGORY_DIR "ms0:/PSP/GAME/CAT_Araclar/PSPOTIFY"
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

/* No credentials cross the EBOOT/GAME boundary. Only this selected
 * Spotify playlist ID is shared on Memory Stick. A missing selection
 * retains the existing manual-track / Liked Songs behavior. */
static int read_game_selection(char selected_id[24])
{
    SceUID fd = sceIoOpen(SPOTIFY_BG_SELECTION_PATH, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;

    char line[48];
    int n = sceIoRead(fd, line, (int)sizeof line - 1);
    sceIoClose(fd);
    if (n <= 0 || n >= (int)sizeof line - 1) return -1;
    line[n] = 0;
    /* One bounded ASCII line; reject unexpected second lines. */
    char *end = strpbrk(line, "\r\n");
    if (end) {
        *end++ = 0;
        while (*end == '\r' || *end == '\n') ++end;
        if (*end) return -1;
    }
    if (strcmp(line, "LIKED") == 0) return 1;
    /* OFF disables automatic GAME playback. The existing manual chord
     * remains available and uses the old manual/Liked fallback. */
    if (strcmp(line, "OFF") == 0) return 0;
    if (strncmp(line, "PLAYLIST ", 9) == 0 &&
        valid_track(line + 9)) {
        memcpy(selected_id, line + 9, 23);
        return 2;
    }
    return -1;
}

/* A Game Categories plugin can place PSPotify under a CAT_* folder.
 * Find the original EBOOT's existing spotify.cfg without ever copying
 * credentials, logging token contents, or modifying the EBOOT install.
 * Only scan GAME and its immediate category subfolders; keep bounded. */
static int auth_try_dir(const char *dir, void (*log_text)(const char *))
{
    char cfg_path[300], eboot_path[300];
    SceIoStat st;
    if (snprintf(cfg_path, sizeof cfg_path, "%s/spotify.cfg", dir) <= 0 ||
        strlen(cfg_path) >= sizeof cfg_path - 1 ||
        sceIoGetstat(cfg_path, &st) < 0)
        return 0;
    if (snprintf(eboot_path, sizeof eboot_path, "%s/EBOOT.PBP", dir) <= 0 ||
        strlen(eboot_path) >= sizeof eboot_path - 1 ||
        sceIoGetstat(eboot_path, &st) < 0)
        return 0;

    spotify_config cfg;
    spotify_config_set_dir(dir);
    if (spotify_config_load(&cfg) < 0)
        return 0;
    /* First-time OAuth pairing must stay in the foreground EBOOT. */
    if (cfg.refresh_token[0] ||
        (cfg.blob_len > 0 &&
         strcmp(cfg.blob_client, SPOTIFY_CLIENT_ID_KEYMASTER) == 0)) {
        log_text("BG19: paired Spotify credentials found beside EBOOT");
        return 1;
    }
    log_text("BG19: spotify.cfg exists but has no compatible paired token/blob");
    return 0;
}

static int auth_scan_game(const char *parent, int levels,
                          void (*log_text)(const char *))
{
    SceUID fd = sceIoDopen(parent);
    if (fd < 0) return 0;
    SceIoDirent entry;
    int visited = 0, found = 0;
    /* Upper bound prevents a corrupt directory from trapping a GAME. */
    while (!found && visited++ < 128) {
        memset(&entry, 0, sizeof entry);
        int ret = sceIoDread(fd, &entry);
        if (ret <= 0) break;
        if (!entry.d_name[0] ||
            strcmp(entry.d_name, ".") == 0 ||
            strcmp(entry.d_name, "..") == 0)
            continue;
        char candidate[256];
        int n = snprintf(candidate, sizeof candidate, "%s/%s",
                         parent, entry.d_name);
        if (n <= 0 || (size_t)n >= sizeof candidate) continue;
        if (auth_try_dir(candidate, log_text)) {
            found = 1;
            break;
        }
        if (levels > 1 && auth_scan_game(candidate, levels - 1, log_text)) {
            found = 1;
            break;
        }
    }
    sceIoDclose(fd);
    return found;
}

static int auth_prepared(void (*log_text)(const char *))
{
    if (auth_try_dir(BG19_CONFIG_CATEGORY_DIR, log_text)) return 1;
    if (auth_try_dir(BG19_CONFIG_DIR, log_text)) return 1;
    if (auth_scan_game("ms0:/PSP/GAME", 2, log_text)) return 1;

    /* Legacy root config: only if the actual file exists, and only if
     * paired credentials are ready. No token ever enters the log. */
    SceIoStat stat;
    if (sceIoGetstat("ms0:/spotify.cfg", &stat) == 0) {
        spotify_config cfg;
        spotify_config_set_dir("ms0:");
        if (spotify_config_load(&cfg) == 0 &&
            (cfg.refresh_token[0] ||
             (cfg.blob_len > 0 &&
              strcmp(cfg.blob_client, SPOTIFY_CLIENT_ID_KEYMASTER) == 0))) {
            log_text("BG19: paired Spotify credentials found at ms0 root");
            return 1;
        }
    }
    log_text("BG19: no compatible paired spotify.cfg under PSP/GAME or root");
    return 0;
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
    /* The first stdio file read may initialize libcglue's heap.
     * Measure both sides: a 4 MiB cap in net_worker.c should prevent
     * the prior ~19 MiB -> 512 KiB collapse. */
    log_code("BG19MEM: USER before cfg fopen", (int)sceKernelTotalFreeMemSize());
    log_code("BG19MEM: USER largest before cfg", (int)sceKernelMaxFreeMemSize());
    if (!auth_prepared(log_text)) {
        log_text("BG19: no ready EBOOT Spotify credentials; native mode refused");
        log_text("BG19: open PSPotify EBOOT to authenticate first");
        bg_stream_ring_end(ring);
        return;
    }

    log_code("BG19MEM: USER after cfg fopen", (int)sceKernelTotalFreeMemSize());
    log_code("BG19MEM: USER largest after cfg", (int)sceKernelMaxFreeMemSize());

    /* This measures remaining USER partition headroom *after* Wi-Fi
     * initialization and credential lookup/heap initialization.
     * The 4 MiB guard still applies before any Spotify TLS work. */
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
    /* Make the probe observable to the -Os compiler, which is otherwise
     * permitted to remove a no-op malloc/free pair. Touch both ends of
     * the allocation and then return it to the fixed-size heap. */
    void *volatile heap_probe = malloc(65536u);
    if (!heap_probe) {
        log_text("BG19: USER PRX allocator not ready; aborting before Spotify TLS");
        bg_stream_ring_end(ring);
        return;
    }
    ((volatile unsigned char *)heap_probe)[0] = 0;
    ((volatile unsigned char *)heap_probe)[65535] = 0;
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

    char selected_id[24] = {0};
    const int selection = read_game_selection(selected_id);
    if (selection < 0)
        log_text("BG20: invalid GAME playlist selection; default fallback");
    int count = 0;
    int custom = 0;
    if (selection == 1 || selection == 2) {
        /* Native BG-19 was already authenticated against the paired
         * EBOOT's Spotify account. Load only track IDs, maximum 20:
         * reuse the proven low-memory spclient implementation. */
        count = spotify_sp_tracks(native_spotify.client_token,
                                  native_spotify.access_token,
                                  native_spotify.cfg.username,
                                  selection == 2 ? selected_id : "",
                                  liked_tracks, (int)BG19_MAX_TRACKS);
        if (count > 0)
            log_text(selection == 2
                ? "BG20: selected XMB playlist tracks loaded for GAME"
                : "BG20: XMB selected Liked Songs loaded for GAME");
    } else {
        count = read_playlist();
        custom = count > 0;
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
    }
    if (count <= 0) {
        log_code("BG19: no playable tracks; API result", count);
        goto exit;
    }
    if (selection == 2)
        log_code("BG20: selected XMB playlist item count", count);

    bg_native_player_bind(ring, stop, log_text);
    int current = 0;
    int consecutive_failures = 0;
    while (!*stop) {
        const char *id = custom ? manual_ids[current] : liked_tracks[current].id;
        player_control control;
        memset(&control, 0, sizeof control);
        control.volume = PSP_AUDIO_VOLUME_MAX;
        control.seek_ms = -1;
        log_code("BG19: starting native Spotify track index", current);
        bg_native_player_clear_direction();
        /* A playlist may contain an unavailable/deleted/region-blocked
         * item. Do not abandon its entire queue on one resolution error.
         * Limit consecutive failures to one complete pass; no endless
         * retries and no additional Spotify session or PRX launches. */
        int result = valid_track(id)
            ? spotify_ctx_play(&native_spotify, id, &control) : -3;
        int direction = bg_native_player_direction();

        if (*stop) break;
        if (result < 0) {
            log_code("BG19: native Spotify playback failed", result);
            /* Preserve the already-verified BG-19 manual/Liked fallback:
             * bounded skip is opt-in for the new XMB-selected queue only. */
            if (selection != 1 && selection != 2) break;
            log_code("BG20: skipping unavailable track index", current);
            if (++consecutive_failures >= count) {
                log_text("BG20: no playable tracks in selected queue; stopping safely");
                break;
            }
            current = (current + 1) % count;
            continue;
        }
        consecutive_failures = 0;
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
