/*
 * PSPotify BG / experimental in-game WAV player
 *
 * Separate kernel PRX: it does not call into the PSPotify EBOOT, modify
 * flash or hook the game's functions. No Spotify credentials are read.
 *
 * Source is original for this repository; references to older PSP game
 * music plugins informed feasibility, not copied implementation.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspsdk.h>
#include "bg_audio.h"
#include "bg_pcm_source.h"
#include "bg_stream_bridge.h"
#include "bg_net_probe.h"
#include "bg_user_loader.h"
#include "bg_overlay.h"
#include "bg_input.h"
#include "bg_pause.h"
#include "../spotify/bg_game_selection.h"
#include <pspthreadman.h>
#include <pspsdk.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("PSPotify BG", 0x1000, 1, 0);
PSP_MAIN_THREAD_ATTR(0);

#define BG_FILE  "ms0:/seplugins/pspotify_bg/music.wav"
#define BG_CONF  "ms0:/seplugins/pspotify_bg/config.txt"
#define BG_LOG   "ms0:/seplugins/pspotify_bg/status.log"
#define BG_ENABLE "ms0:/seplugins/pspotify_bg/enabled.txt"
#define BG_MIXER "ms0:/seplugins/pspotify_bg/mixer.txt"
#define BG_NET_PROBE "ms0:/seplugins/pspotify_bg/net-probe.txt"
#define BG_AUDIO_DIAG "ms0:/seplugins/pspotify_bg/audio-diag.txt"

/* Numbered WAV slots: next/previous shortcuts cycle through existing files.
 * The old single music.wav remains a backwards-compatible fallback. */
static const char *const bg_names[] = {
    "ms0:/seplugins/pspotify_bg/music01.wav",
    "ms0:/seplugins/pspotify_bg/music02.wav",
    "ms0:/seplugins/pspotify_bg/music03.wav",
    "ms0:/seplugins/pspotify_bg/music04.wav",
    "ms0:/seplugins/pspotify_bg/music05.wav",
    "ms0:/seplugins/pspotify_bg/music06.wav",
    "ms0:/seplugins/pspotify_bg/music07.wav",
    "ms0:/seplugins/pspotify_bg/music08.wav",
    "ms0:/seplugins/pspotify_bg/music.wav"
};
#define BG_MAX_TRACKS 9
static unsigned char bg_tracks[BG_MAX_TRACKS];
static int bg_track_count;
static volatile int bg_stop;
static SceUID bg_thread = -1;
static int bg_volume = 70;
static int bg_loop = 1;
/* Global buffers avoid a large thread stack and other game threads' memory. */
static int16_t bg_out[BG_FRAMES * 2] __attribute__((aligned(64)));

static void bg_log(const char *message)
{
    /* Avoid ms0: access while paused user threads may hold filesystem locks.
     * A blocking log call here can lock the only menu/controller worker. */
    if (bg_pause_active()) return;
    SceUID fd = sceIoOpen(BG_LOG, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd < 0) return;
    sceIoWrite(fd, message, (int)strlen(message));
    sceIoWrite(fd, "\n", 1);
    sceIoClose(fd);
}

/* Diagnostic only: the exact PSP audio return code matters. */
/* Explicitly opt-in on hardware; keep normal playlist playback free from
 * diagnostic filesystem writes. 1 = sample the existing GAME audio worker
 * every 5 seconds. This does not alter its thread priority or scheduling. */
static int bg_audio_diag_enabled(void)
{
    char value = 0;
    SceUID fd = sceIoOpen(BG_AUDIO_DIAG, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, &value, 1);
    sceIoClose(fd);
    return n == 1 && value == '1';
}

static void bg_log_audio_diag(uint32_t min_frames, uint32_t underruns,
                              uint32_t overruns, uint32_t gap_us,
                              uint32_t blocking_us)
{
    char line[192];
    int n = snprintf(line, sizeof line,
                     "BGDIAG: fill_min_frames=%u underruns_delta=%u "
                     "overruns_delta=%u max_submit_gap_us=%u "
                     "max_audio_block_us=%u",
                     (unsigned)min_frames, (unsigned)underruns,
                     (unsigned)overruns, (unsigned)gap_us,
                     (unsigned)blocking_us);
    if (n > 0 && n < (int)sizeof line) bg_log(line);
}

static void bg_log_audio_error(int code, int use_src)
{
    static const char hex[] = "0123456789ABCDEF";
    char line[] = "BG: audio output failed channel=PCM code=0x00000000";
    char *channel = strstr(line, "PCM");
    if (use_src && channel) {
        channel[0] = 'S'; channel[1] = 'R'; channel[2] = 'C';
    }
    char *mark = strstr(line, "0x");
    if (mark) {
        mark += 2;
        for (int shift = 28; shift >= 0; shift -= 4)
            *mark++ = hex[((unsigned int)code >> shift) & 15u];
    }
    bg_log(line);
}

static int bg_parse_int(const char *s, int lo, int hi, int def)
{
    int n = 0, digits = 0;
    while (*s >= '0' && *s <= '9' && digits < 4) {
        n = n * 10 + *s++ - '0';
        ++digits;
    }
    if (!digits || (*s && *s != '\r' && *s != '\n')) return def;
    return n >= lo && n <= hi ? n : def;
}

static void bg_load_settings(void)
{
    char cfg[256];
    SceUID fd = sceIoOpen(BG_CONF, PSP_O_RDONLY, 0);
    if (fd < 0) return; /* safe defaults */
    int n = sceIoRead(fd, cfg, sizeof cfg - 1);
    sceIoClose(fd);
    if (n <= 0) return;
    cfg[n] = '\0';
    char *line = cfg;
    while (*line) {
        char *end = line;
        while (*end && *end != '\n') ++end;
        char saved = *end;
        *end = '\0';
        if (strncmp(line, "music_volume=", 13) == 0)
            bg_volume = bg_parse_int(line + 13, 0, 100, bg_volume);
        else if (strncmp(line, "loop=", 5) == 0)
            bg_loop = bg_parse_int(line + 5, 0, 1, bg_loop);
        if (!saved) break;
        line = end + 1;
    }
}

/* Independent of the app's settings.ini. Absent/invalid file = OFF.
 * This prevents the plugin from playing merely because it is in PLUGINS.TXT. */
/* Explicitly opt in; default is OFF to preserve existing GAME behavior. */
static int bg_net_probe_enabled(void)
{
    char value = 0;
    SceUID fd = sceIoOpen(BG_NET_PROBE, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int size = sceIoRead(fd, &value, 1);
    sceIoClose(fd);
    return size == 1 && value == '1';
}

/* An explicit choice made inside the standalone PSPotify EBOOT enables
 * opt-in GAME autostart. Missing, OFF or malformed files do nothing.
 * This carries only a playlist ID; EBOOT's USER session is NOT inherited
 * by the GAME (the native Spotify worker authenticates independently). */
static int bg_auto_selected(void)
{
    char text[48];
    SceUID fd = sceIoOpen(SPOTIFY_BG_SELECTION_PATH, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, text, (int)sizeof text - 1);
    sceIoClose(fd);
    if (n <= 0 || n >= (int)sizeof text - 1) return 0;
    text[n] = 0;
    if (n == 6 && memcmp(text, "LIKED\n", 6) == 0) return 1;
    if (n != 32 || memcmp(text, "PLAYLIST ", 9) != 0 ||
        text[31] != '\n') return 0;
    for (int i = 9; i < 31; ++i) {
        const char ch = text[i];
        if (!((ch >= '0' && ch <= '9') ||
              (ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z'))) return 0;
    }
    return 1;
}

static int bg_enabled(void)
{
    char b = 0;
    SceUID fd = sceIoOpen(BG_ENABLE, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int read = sceIoRead(fd, &b, 1);
    sceIoClose(fd);
    return read == 1 && b == '1';
}

static void bg_scan_tracks(void)
{
    bg_track_count = 0;
    for (int i = 0; i < BG_MAX_TRACKS - 1; ++i) {
        SceUID fd = sceIoOpen(bg_names[i], PSP_O_RDONLY, 0);
        if (fd >= 0) {
            sceIoClose(fd);
            bg_tracks[bg_track_count++] = (unsigned char)i;
        }
    }
    if (!bg_track_count) {
        SceUID fd = sceIoOpen(bg_names[BG_MAX_TRACKS - 1], PSP_O_RDONLY, 0);
        if (fd >= 0) {
            sceIoClose(fd);
            bg_tracks[0] = BG_MAX_TRACKS - 1;
            bg_track_count = 1;
        }
    }
}

static SceUID bg_open_track(int at, BgWav *wav)
{
    if (at < 0 || at >= bg_track_count) return -1;
    const char *name = bg_names[bg_tracks[at]];
    SceUID fd = bg_pcm_open(name, wav);
    if (fd < 0) {
        bg_log("BG: unable to open playlist WAV; PCM16 44100 Hz required");
        return -1;
    }
    bg_log("BG: track opened");
    return fd;
}

/* GAME PRX worker owns every audio request. Only its output is exempt
 * from the CFW game-volume hook; other game audio remains independently
 * adjustable. */
int bg_music_is_own_thread(void)
{
    return bg_thread >= 0 && sceKernelGetThreadId() == bg_thread;
}

static int bg_mixer_dirty = 0;
static int bg_enabled_dirty = 0;
static int bg_enabled_pending = 0;

static void bg_write_enabled(int on)
{
    /* Avoid filesystem writes while game user threads may hold I/O locks. */
    if (bg_pause_active()) {
        bg_enabled_pending = on;
        bg_enabled_dirty = 1;
        return;
    }
    SceUID fd = sceIoOpen(BG_ENABLE, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) { bg_log("BG: cannot persist on/off"); return; }
    char c = on ? '1' : '0';
    sceIoWrite(fd, &c, 1);
    sceIoClose(fd);
}
static void bg_load_mixer(void)
{
    char buf[128];
    SceUID fd = sceIoOpen(BG_MIXER, PSP_O_RDONLY, 0);
    if (fd < 0) return;
    int n = sceIoRead(fd, buf, sizeof buf - 1);
    sceIoClose(fd);
    if (n < 0) return;
    buf[n] = '\0';
    char *line = buf;
    while (*line) {
        char *end = line;
        while (*end && *end != '\n') ++end;
        char save = *end;
        *end = '\0';
        if (!strncmp(line, "music_volume=", 13))
            bg_volume = bg_parse_int(line + 13, 0, 100, bg_volume);
        else if (!strncmp(line, "game_volume=", 12))
            bg_game_audio_set_volume(bg_parse_int(line + 12, 0, 100, 100));
        if (!save) break;
        line = end + 1;
    }
}
static void bg_save_mixer(void)
{
    if (bg_pause_active()) {
        bg_mixer_dirty = 1;
        return;
    }
    char out[64],num[4];
    int mv = bg_volume, gv = bg_game_audio_volume();
    SceUID fd = sceIoOpen(BG_MIXER, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return;
    /* Small decimal encoder; no dependence on stdio formatters. */
    int n = 0;
    const char *prefix = "music_volume=";
    while (*prefix) out[n++] = *prefix++;
    num[0] = (char)('0'+mv/100);
    num[1] = (char)('0'+(mv/10)%10);
    num[2] = (char)('0'+mv%10);
    for (int i=0;i<3;++i)out[n++]=num[i];
    out[n++]='\n';
    prefix = "game_volume=";
    while (*prefix) out[n++]=*prefix++;
    num[0] = (char)('0'+gv/100);
    num[1] = (char)('0'+(gv/10)%10);
    num[2] = (char)('0'+gv%10);
    for (int i=0;i<3;++i)out[n++]=num[i];
    out[n++]='\n';
    sceIoWrite(fd, out, n);
    sceIoClose(fd);
}

static void bg_flush_deferred_settings(void)
{
    if (bg_pause_active()) return;
    if (bg_enabled_dirty) {
        bg_enabled_dirty = 0;
        bg_write_enabled(bg_enabled_pending);
    }
    if (bg_mixer_dirty) {
        bg_mixer_dirty = 0;
        bg_save_mixer();
    }
}

/* L+R+TRIANGLE menu. Game controller input is captured in bg_input.c.
 * Returns 1=next, -1=previous, 2=pause, 3=toggle enabled,
 * 4=manual network preflight trigger (only while menu closed). */
static int bg_controls(int *enabled, int *paused, int *row, int *at,
                       int audio_in_use)
{
    static unsigned old;
    SceCtrlData pad;
    int k1 = pspSdkSetK1(0);
    int read = sceCtrlPeekBufferPositive(&pad, 1);
    pspSdkSetK1(k1);
    if (read < 1) return 0;
    const unsigned btn = pad.Buttons;
    const unsigned pressed = btn & ~old;
    old = btn;

    /* Emergency exit when the menu cannot be read: SELECT+START always
     * hides it and resumes the saved game user threads. */
    if (bg_overlay_visible() &&
        (btn & (PSP_CTRL_SELECT|PSP_CTRL_START)) ==
            (PSP_CTRL_SELECT|PSP_CTRL_START) &&
        (pressed & (PSP_CTRL_SELECT|PSP_CTRL_START))) {
        bg_overlay_show(0);
        bg_pause_resume();
        bg_flush_deferred_settings();
        bg_input_guard_release();
        bg_log("BG: emergency SELECT+START game resume");
        return 0;
    }

    if ((btn & (PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER|PSP_CTRL_TRIANGLE)) ==
               (PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER|PSP_CTRL_TRIANGLE) &&
        (pressed & (PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER|PSP_CTRL_TRIANGLE))) {
        int show = !bg_overlay_visible();
        if (show) {
            /* Pause real user GAME threads, never the kernel BG worker,
             * audio driver, controller reader or menu painter. */
            /* A frozen game may hold locks needed by audio output,
             * Memory Stick, network and Spotify TLS. Never suspend user
             * threads while our USER network PRX is loaded, even if the
             * GAME music switch is OFF. Its worker must keep processing
             * socket events or the system can deadlock on menu open. */
            if (*enabled || audio_in_use || bg_user_loader_network_active()) {
                bg_log("BG: live overlay; audio/network threads left running");
            } else {
                int count = bg_pause_game();
                if (count < 0) bg_log("BG: game pause failed; live menu");
                else if (count == 0) bg_log("BG: no user threads paused");
            }
            bg_overlay_show(1);
        } else {
            bg_overlay_show(0);
            int resumed = bg_pause_resume();
            if (resumed > 0) bg_log("BG: game resumed after menu");
            bg_flush_deferred_settings();
            bg_input_guard_release();
        }
        return 0;
    }
    if (bg_overlay_visible()) {
        if (pressed & PSP_CTRL_CIRCLE) {
            bg_overlay_show(0);
            if (bg_pause_resume() > 0) bg_log("BG: game resumed after menu");
            bg_flush_deferred_settings();
            bg_input_guard_release();
            return 0;
        }
        if (pressed & PSP_CTRL_UP) *row = (*row + 5) % 6;
        if (pressed & PSP_CTRL_DOWN) *row = (*row + 1) % 6;
        int dir = (pressed & PSP_CTRL_RIGHT) ? 1 :
                  (pressed & PSP_CTRL_LEFT) ? -1 : 0;
        const int action = (pressed & PSP_CTRL_CROSS) != 0;
        switch (*row) {
        case 0: /* MUSIC switch */
            if (dir || action) {
                /* Resume GAME before enabling any audio or ms0: operations.
                 * Menu remains open; control capture stays active. */
                if (!*enabled && bg_pause_active()) {
                    bg_pause_resume();
                    bg_flush_deferred_settings();
                    bg_log("BG: resumed game before starting music");
                }
                *enabled = !*enabled;
                bg_write_enabled(*enabled);
                bg_log(*enabled ? "BG: menu music ON" : "BG: menu music OFF");
                if (*enabled) *paused = 0;
                return 3;
            }
            break;
        case 1: /* MUSIC VOLUME */
            if (dir) {
                int v = bg_volume + dir * 10;
                bg_volume = v < 0 ? 0 : v > 100 ? 100 : v;
                bg_save_mixer();
            }
            break;
        case 2: /* GAME VOLUME */
            if (dir && bg_game_audio_available()) {
                int v = bg_game_audio_volume() + dir * 10;
                bg_game_audio_set_volume(v);
                bg_save_mixer();
            }
            break;
        case 3: if (action || dir > 0) return 1; break;
        case 4: if (action || dir < 0) return -1; break;
        case 5:
            if (action) {
                *paused = !*paused;
                return 2;
            }
            break;
        }
        return 0;
    }

    /* BG-14I: deliberately start network only after GAME reaches gameplay.
     * No network activity at boot even if both flag files are armed.
     * Keep the menu closed; never load a module while user GAME is frozen. */
    const unsigned net_chord = PSP_CTRL_SELECT | PSP_CTRL_START | PSP_CTRL_SQUARE;
    if ((btn & net_chord) == net_chord && (pressed & PSP_CTRL_SQUARE))
        return 4;
    if ((btn & PSP_CTRL_SELECT) && (pressed & PSP_CTRL_RTRIGGER)) return 1;
    if ((btn & PSP_CTRL_SELECT) && (pressed & PSP_CTRL_LTRIGGER)) return -1;
    if ((btn & PSP_CTRL_SELECT) && (pressed & PSP_CTRL_SQUARE)) {
        *paused = !*paused;
        return 2;
    }
    (void)at;
    return 0;
}

static int bg_main_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    bg_log("BG: worker started");
    bg_log("BG: waiting 4 seconds for game startup");
    for (int i = 0; i < 40 && !bg_stop; ++i)
        sceKernelDelayThread(100000);
    if (bg_stop) return 0;

    if (sceKernelFindModuleByName("PSPotify ME") != NULL) {
        bg_log("BG: PSPotify app detected, no game menu/audio");
        return 0;
    }

    bg_load_mixer();
    bg_pause_init();
    bg_log(bg_pause_enabled() ? "BG: experimental GAME thread freeze enabled" :
                                "BG: game pause disabled via pause-game.txt");
    bg_game_audio_init();
    bg_log(bg_game_audio_available() ? "BG: game audio hooks active" :
                                      "BG: game audio hooks unavailable");
    if (bg_overlay_start() < 0) bg_log("BG: overlay draw thread failed");
    else {
        bg_log(bg_overlay_flip_hook_available() ?
               "BG: display flip hook installed; synchronized overlay" :
               "BG: no display hook, vblank polling fallback");
        bg_log(bg_overlay_cache_available() ?
               "BG19: menu raster cache active; game flips copy prepared pixels" :
               "BG19: menu raster cache unavailable; direct drawing fallback");
    }
    if (bg_input_init() == 0)
        bg_log("BG: controller capture installed for game menu");
    else
        bg_log("BG: WARNING controller capture unavailable; menu buttons may reach the game");

    bg_scan_tracks();
    /* BG-14I: only canary may start at GAME boot. Network needs a
     * separate in-game SELECT+START+SQUARE request and BOTH file flags. */
    bg_user_loader_start(bg_log);
    bg_log("BGLOAD: network auto-start disabled; manual chord required");
    const int net_probe_enabled = bg_net_probe_enabled();
    if (net_probe_enabled) bg_log("BGNET: passive probe enabled; no connection will be started");
    int enabled = bg_enabled(),paused = 0,row = 0,at = 0,invalid = 0;
    const int audio_diag = bg_audio_diag_enabled();
    uint32_t diag_since_us = sceKernelGetSystemTimeLow();
    uint32_t diag_last_end_us = 0;
    uint32_t diag_min_frames = BG_STREAM_RING_FRAMES;
    uint32_t diag_max_gap_us = 0, diag_max_block_us = 0;
    uint32_t diag_old_underruns = 0, diag_old_overruns = 0;
    if (audio_diag)
        bg_log("BGDIAG: enabled; 5-second samples only while native stream active");
    /* BG-20 incident guard (2026-12-02): launch is manual again.
     * Automatic network initialization during a GAME's initial menu
     * transition caused a hardware shutdown on PSP-3000. Selecting an
     * XMB playlist is still supported by the native USER worker once
     * the in-GAME SELECT+START+SQUARE command is pressed.
     * Do NOT auto-start networking merely because a file is present. */
    if (bg_auto_selected())
        bg_log("BG20 SAFE: selected XMB playlist ready; manual GAME chord required");
    int channel = -1,use_src = 0;
    int stream_active = 0;
    SceUID wav_fd = -1;
    BgWav wav;
    memset(&wav,0,sizeof wav);
    bg_log("BG: L+R+TRIANGLE menu; BG-18 Spotify LIVE media controls available");

    while (!bg_stop) {
        /* Independent overlay watchdog can recover game freeze if this
         * thread hangs in an unexpected driver call. */
        bg_overlay_heartbeat();
        /* Timed user PRX teardown while GAME remains active.
         * Never use filesystem/module calls while game threads are frozen. */
        if (!bg_pause_active())
            bg_user_loader_poll(bg_log);
        if (net_probe_enabled && !bg_pause_active())
            bg_net_probe_poll(bg_log);
        const int paused_before = paused;
        const int command = bg_controls(&enabled,&paused,&row,&at,
                                        channel >= 0 || use_src || wav_fd >= 0);
        /* While the PC LIVE or native BG-19 PCM ring is active,
         * menu NEXT/PREV/PAUSE route through the nonblocking mailbox
         * to the current USER producer. Otherwise preserve WAV controls.
         * GAME makes no networking calls or synchronous waits. */
        BgStreamRing *control_ring = bg_stream_bridge_ring();
        int remote_command = 0;
        if (stream_active && control_ring && control_ring->control_active &&
            (command == 1 || command == -1 || command == 2)) {
            uint32_t media = command == 1 ? BG_STREAM_CONTROL_NEXT :
                             command == -1 ? BG_STREAM_CONTROL_PREV :
                             BG_STREAM_CONTROL_PLAY_PAUSE;
            if (bg_stream_control_request(control_ring, media))
                bg_log("BGCTRL: media control queued for Spotify worker");
            else
                bg_log("BGCTRL: previous media control pending; tap ignored");
            if (command == 2) paused = paused_before;
            remote_command = 1;
        }
        if (command == 4 && !bg_pause_active()) {
            bg_log("BGLOAD: manual network chord received in GAME");
            BgStreamLaunch launch;
            if (bg_stream_bridge_prepare(&launch, bg_log))
                bg_user_loader_start_network_stream(bg_log, sizeof(launch), &launch);
            else
                bg_user_loader_start_network(bg_log);
        }
        bg_overlay_state(enabled,bg_volume,bg_game_audio_volume(),
                         bg_game_audio_available(),paused,row,at,
                         stream_active && control_ring && control_ring->control_active);

        /* With GAME suspended, keep only controls/overlay alive; never do
         * Memory Stick I/O, audio reserve/release or blocking audio output.
         * Track navigation can update the index without touching the disk. */
        if (bg_pause_active()) {
            if ((command == 1 || command == -1) && bg_track_count)
                at = (at + (command == 1 ? 1 : bg_track_count - 1)) % bg_track_count;
            sceKernelDelayThread(15000);
            continue;
        }

        if (!remote_command && (command == 1 || command == -1)) {
            if (wav_fd >= 0) bg_pcm_close(wav_fd);
            wav_fd = -1;
            if (bg_track_count)
                at=(at + (command==1 ? 1 : bg_track_count-1))%bg_track_count;
            invalid = 0;
            bg_log(command==1?"BG: next track":"BG: previous track");
        } else if (!remote_command && command == 2) {
            bg_log(paused?"BG: paused":"BG: resumed");
        }

        if (!enabled) {
            stream_active = 0;
            if (wav_fd >= 0) { bg_pcm_close(wav_fd); wav_fd=-1; }
            if (channel >= 0) { sceAudioChRelease(channel); channel=-1; }
            if (use_src) { sceAudioSRCChRelease(); use_src=0; }
            sceKernelDelayThread(25000);
            continue;
        }
        /* Do not switch away from a working WAV until the producer has
         * buffered at least half a second of PCM. Network/decoder work
         * never runs inside this GAME audio worker. */
        BgStreamRing *ready_ring = bg_stream_bridge_ring();
        if (!stream_active && ready_ring &&
            bg_stream_ring_available(ready_ring) >= BG_STREAM_PREBUFFER_FRAMES) {
            if (wav_fd >= 0) { bg_pcm_close(wav_fd); wav_fd = -1; }
            stream_active = 1;
            bg_log("BGSTREAM: buffered stream selected; WAV suspended");
        }
        if (paused || (!bg_track_count && !stream_active)) {
            sceKernelDelayThread(25000);
            continue;
        }
        if (channel < 0 && !use_src) {
            channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,BG_FRAMES,
                                        PSP_AUDIO_FORMAT_STEREO);
            if (channel < 0) {
                if (sceAudioSRCChReserve(BG_FRAMES,BG_RATE,2) >= 0) {
                    use_src=1;
                    bg_log("BG: SRC output reserved");
                } else {
                    bg_log("BG: no available audio channel");
                    sceKernelDelayThread(500000);
                    continue;
                }
            } else bg_log("BG: spare PCM channel reserved");
        }
        /* Existing GAME audio channel/volume hooks also output the stream.
         * Silence-pad on underrun rather than waiting on the network. */
        if (stream_active) {
            BgStreamRing *ring = bg_stream_bridge_ring();
            if (!ring || bg_stream_ring_finished(ring)) {
                stream_active = 0;
                bg_log("BGSTREAM: producer finished; WAV fallback");
                continue;
            }
            uint32_t submit_us = 0;
            if (audio_diag) {
                submit_us = sceKernelGetSystemTimeLow();
                if (diag_last_end_us) {
                    uint32_t gap = submit_us - diag_last_end_us;
                    if (gap > diag_max_gap_us) diag_max_gap_us = gap;
                }
            }
            bg_stream_ring_pop(ring, bg_out, BG_FRAMES);
            if (audio_diag) {
                uint32_t fill = bg_stream_ring_available(ring);
                if (fill < diag_min_frames) diag_min_frames = fill;
            }
            int volume = PSP_AUDIO_VOLUME_MAX * bg_volume / 100;
            int result = use_src ?
                sceAudioSRCOutputBlocking(volume, bg_out) :
                sceAudioOutputBlocking(channel, volume, bg_out);
            if (audio_diag) {
                uint32_t end_us = sceKernelGetSystemTimeLow();
                uint32_t block_us = end_us - submit_us;
                if (block_us > diag_max_block_us) diag_max_block_us = block_us;
                diag_last_end_us = end_us;
                if ((uint32_t)(end_us - diag_since_us) >= 5000000u) {
                    uint32_t underruns = ring->underruns;
                    uint32_t overruns = ring->overruns;
                    bg_log_audio_diag(diag_min_frames,
                                      underruns - diag_old_underruns,
                                      overruns - diag_old_overruns,
                                      diag_max_gap_us, diag_max_block_us);
                    diag_old_underruns = underruns;
                    diag_old_overruns = overruns;
                    diag_min_frames = BG_STREAM_RING_FRAMES;
                    diag_max_gap_us = diag_max_block_us = 0;
                    /* Diagnostic log I/O is intentionally outside the audio
                     * call and affects at most one sample per 5 seconds. */
                    diag_last_end_us = sceKernelGetSystemTimeLow();
                    diag_since_us = diag_last_end_us;
                }
            }
            if (result < 0) {
                bg_log_audio_error(result, use_src);
                stream_active = 0;
                enabled = 0;
                bg_write_enabled(0);
            }
            continue;
        }
        if (wav_fd < 0) {
            wav_fd=bg_open_track(at,&wav);
            if (wav_fd < 0) {
                if (++invalid >= bg_track_count) {
                    bg_log("BG: no valid WAV in playlist");
                    enabled=0;
                    bg_write_enabled(0);
                } else at=(at+1)%bg_track_count;
                sceKernelDelayThread(30000);
                continue;
            }
            invalid=0;
            bg_log("BG: audio playback started");
        }
        int frames=bg_pcm_read(wav_fd,&wav,bg_out,&bg_stop);
        if (bg_stop) break;
        if (frames > 0) {
            int volume = PSP_AUDIO_VOLUME_MAX * bg_volume / 100;
            int result = use_src ?
               sceAudioSRCOutputBlocking(volume,bg_out) :
               sceAudioOutputBlocking(channel,volume,bg_out);
            if (result < 0) {
                bg_log_audio_error(result, use_src);
                enabled=0; bg_write_enabled(0);
                continue;
            }
        }
        if (wav.remaining < (unsigned)(wav.channels*2) || !frames) {
            bg_pcm_close(wav_fd);
            wav_fd=-1;
            if (!bg_loop && at==bg_track_count-1) {
                enabled=0; bg_write_enabled(0);
            } else at=(at+1)%bg_track_count;
        }
    }

    bg_overlay_show(0);
    bg_pause_resume();
    bg_flush_deferred_settings();
    bg_input_shutdown();
    bg_overlay_stop(); /* join before GAME tears framebuffer down */
    if (wav_fd >= 0) bg_pcm_close(wav_fd);
    if (channel >= 0) sceAudioChRelease(channel);
    if (use_src) sceAudioSRCChRelease();
    bg_game_audio_shutdown();
    bg_user_loader_shutdown(bg_log);
    bg_log("BG: worker stopped");
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    bg_stop = 0;
    bg_load_settings();
    bg_log("BG: module loaded (GAME); framebuffer menu and audio volume hooks experimental");
    bg_thread = sceKernelCreateThread("pspotify_bg_audio", bg_main_thread,
                                       0x28, 0x3000, 0, NULL);
    if (bg_thread < 0) {
        bg_log("BG: cannot create thread");
        return 0; /* fail open: game still starts */
    }
    if (sceKernelStartThread(bg_thread, 0, NULL) < 0) {
        bg_log("BG: cannot start thread");
        sceKernelDeleteThread(bg_thread);
        bg_thread = -1;
    }
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args; (void)argp;
    bg_stop = 1;
    if (bg_thread >= 0) {
        /* Give the blocking audio call time to finish normally. */
        SceUInt timeout = 300000;
        if (sceKernelWaitThreadEnd(bg_thread, &timeout) < 0)
            sceKernelTerminateThread(bg_thread);
        sceKernelDeleteThread(bg_thread);
        bg_thread = -1;
    }
    /* Failsafe after an interrupted audio thread: no stale draw worker
     * or patched audio syscall may survive the plugin unload. */
    bg_overlay_show(0);
    bg_pause_resume(); /* failsafe even if the BG worker was terminated */
    bg_input_shutdown();
    bg_overlay_stop();
    bg_game_audio_shutdown();
    bg_user_loader_shutdown(bg_log); /* stop timer thread before unloading GAME PRX */
    return 0;
}
