/*
 * PSPotify BG in-game menu (GAME plugin).
 *
 * Old implementation wrote to the currently visible framebuffer at arbitrary
 * intervals, fighting the game's double-buffer swap and causing severe flicker.
 *
 * New primary path: draw to the *incoming* framebuffer in the game's
 * sceDisplaySetFrameBuf syscall, before passing it to the display service.
 * This keeps each flipped frame covered. For titles not issuing that syscall,
 * a vblank-paced polling fallback remains (may still flicker on some engines).
 *
 * No game renderer or saved content is modified. Unknown or RAM framebuffer
 * pointers are intentionally not touched. The glyphs are original 5x7 bitmaps.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <pspsysmem.h>
#include <string.h>
#include <pspsdk.h>
#include <pspthreadman.h>
#include <pspintrman.h>
#include <stdint.h>
#include "bg_overlay.h"
#include "bg_pause.h"
#include "bg_input.h"

/* ARK-5 SystemCtrlForKernel; imported by systemctrl_stubs.S. */
extern u32 sctrlHENFindFunction(char *modname, char *libname, u32 nid);
extern void sctrlHENPatchSyscall(void *oldfunc, void *newfunc);

typedef struct { char c; uint8_t row[7]; } Glyph;
static const Glyph font[] = {
 {'A',{14,17,17,31,17,17,17}},
 {'B',{30,17,17,30,17,17,30}},
 {'C',{15,16,16,16,16,16,15}},
 {'D',{30,17,17,17,17,17,30}},
 {'E',{31,16,16,30,16,16,31}},
 {'F',{31,16,16,30,16,16,16}},
 {'G',{15,16,16,19,17,17,15}},
 {'H',{17,17,17,31,17,17,17}},
 {'I',{31,4,4,4,4,4,31}},
 {'J',{7,2,2,2,18,18,12}},
 {'K',{17,18,20,24,20,18,17}},
 {'L',{16,16,16,16,16,16,31}},
 {'M',{17,27,21,21,17,17,17}},
 {'N',{17,25,21,19,17,17,17}},
 {'O',{14,17,17,17,17,17,14}},
 {'P',{30,17,17,30,16,16,16}},
 {'Q',{14,17,17,17,21,18,13}},
 {'R',{30,17,17,30,20,18,17}},
 {'S',{15,16,16,14,1,1,30}},
 {'T',{31,4,4,4,4,4,4}},
 {'U',{17,17,17,17,17,17,14}},
 {'V',{17,17,17,17,17,10,4}},
 {'W',{17,17,17,21,21,21,10}},
 {'X',{17,17,10,4,10,17,17}},
 {'Y',{17,17,10,4,4,4,4}},
 {'Z',{31,1,2,4,8,16,31}},
 {'0',{14,17,19,21,25,17,14}},
 {'1',{4,12,4,4,4,4,14}},
 {'2',{14,17,1,2,4,8,31}},
 {'3',{30,1,1,14,1,1,30}},
 {'4',{2,6,10,18,31,2,2}},
 {'5',{31,16,16,30,1,1,30}},
 {'6',{14,16,16,30,17,17,14}},
 {'7',{31,1,2,4,8,8,8}},
 {'8',{14,17,17,14,17,17,14}},
 {'9',{14,17,17,15,1,1,14}},
 {' ',{0,0,0,0,0,0,0}},
 {':',{0,4,4,0,4,4,0}},
 {'/',{1,1,2,4,8,16,16}},
 {'-',{0,0,0,31,0,0,0}},
 {'+', {0,4,4,31,4,4,0}},
 {'%',{17,2,4,8,16,17,0}},
 {'.',{0,0,0,0,0,12,12}},
 {'<',{2,4,8,16,8,4,2}},
 {'>',{8,4,2,1,2,4,8}}
};

static volatile int visible, running, track_idx;
static volatile int music_active, music_volume = 70, game_volume = 100;
static volatile int game_hook, music_paused, selected, spotify_live_active;
static SceUID draw_thread = -1;
/* Hook is in the GAME syscall dispatcher: callers still receive the result
 * from the original unmodified sceDisplaySetFrameBuf implementation. */
static int (*real_set_frame_buf)(void *, int, int, int);
static volatile unsigned flip_calls;
static volatile int painting;
static volatile unsigned last_flip_us;
/* Updated only after a successful incoming-framebuffer overlay paint. */
static volatile unsigned last_hook_paint_us;
static volatile int hook_installed;
static volatile unsigned worker_heartbeat_us;
/* Fallback is only needed when the GAME stops presenting frames (common
 * in its own pause menu). Repainting the entire 304x207 panel every vblank
 * contends with the Spotify decoder for memory bandwidth and CPU.
 * Changes to our menu state always cause a prompt refresh; unchanged
 * frames are capped to a modest interval instead. */
#define BG_OVERLAY_POLL_REFRESH_US 100000u
static volatile unsigned state_revision;
static unsigned last_poll_revision;
static unsigned last_poll_paint_us;

/* BG-19 menu raster cache. Full PSP-screen pitch keeps the established
 * renderer unchanged, but we copy only the menu's 304x207 rectangle
 * to actual eDRAM. Re-rasterize only on state changes or pixel-format
 * changes, NEVER for every GAME display flip. User partition allocation
 * avoids a 522 KiB BSS increase in the GAME kernel PRX. */
#define BG_MENU_X 88
#define BG_MENU_Y 34
#define BG_MENU_W 304
#define BG_MENU_H 207
#define BG_CACHE_STRIDE 480
#define BG_CACHE_H 272
#define BG_CACHE_BYTES (BG_CACHE_STRIDE * BG_CACHE_H * 4)
static SceUID bg_cache_uid = -1;
static uint8_t *bg_cache_pixels;
static volatile int bg_cache_fmt = -1;
static volatile int bg_cache_wanted_fmt = -1;
static volatile int bg_cache_ready;
static volatile unsigned bg_cache_revision;

/* Optional diagnostic fallback after a GAME-specific display-hook crash.
 * ASCII "1" disables *only* the sceDisplaySetFrameBuf syscall hook.
 * Poll at vblank instead; UI may flicker but no game display syscall
 * performs software menu painting. Read once at game startup. */
#define BG_OVERLAY_POLL_ONLY "ms0:/seplugins/pspotify_bg/overlay-poll-only.txt"
static int poll_only_requested(void)
{
    SceUID fd = sceIoOpen(BG_OVERLAY_POLL_ONLY, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    char c = 0;
    int n = sceIoRead(fd, &c, 1);
    sceIoClose(fd);
    return n == 1 && c == '1';
}

static uint32_t cvt32(unsigned r, unsigned g, unsigned b)
{
    /* PSP GU_COLOR_8888 is ABGR in 32-bit word layout. */
    return 0xff000000u | (b << 16) | (g << 8) | r;
}
static uint16_t cvt16(int fmt, unsigned r, unsigned g, unsigned b)
{
    if (fmt == 0) return (uint16_t)((r>>3)|((g>>2)<<5)|((b>>3)<<11));
    if (fmt == 1) return (uint16_t)(0x8000u|(r>>3)|((g>>3)<<5)|((b>>3)<<10));
    return (uint16_t)(0xf000u|(r>>4)|((g>>4)<<4)|(b>>4)<<8);
}
typedef struct { uint8_t *p; int stride, fmt; } Canvas;
/* Fast clipped rectangle writes. Computing colour conversion once per
 * rect (instead of per pixel) keeps the display-flip syscall inexpensive. */
static void rect(Canvas *f, int x, int y, int w, int h, uint32_t color)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > 480 ? 480 : x + w;
    int y1 = y + h > 272 ? 272 : y + h;
    if (x1 > f->stride) x1 = f->stride;
    if (x0 >= x1 || y0 >= y1) return;

    if (f->fmt == 3) {
        for (int py = y0; py < y1; ++py) {
            uint32_t *dst = (uint32_t *)f->p + py * f->stride + x0;
            for (int px = x0; px < x1; ++px) *dst++ = color;
        }
    } else {
        const unsigned r = color & 255u;
        const unsigned g = (color >> 8) & 255u;
        const unsigned b = (color >> 16) & 255u;
        const uint16_t value = cvt16(f->fmt, r, g, b);
        for (int py = y0; py < y1; ++py) {
            uint16_t *dst = (uint16_t *)f->p + py * f->stride + x0;
            for (int px = x0; px < x1; ++px) *dst++ = value;
        }
    }
}
static const uint8_t *rows(char c)
{
    if (c >= 'a' && c <= 'z') c -= ('a'-'A');
    for(unsigned i=0;i<sizeof(font)/sizeof(font[0]);++i)
        if(font[i].c==c) return font[i].row;
    return font[sizeof(font)/sizeof(font[0])-1].row;
}
/* Glyphs are the hottest path in the display syscall. The former
 * renderer invoked generic clipping/colour-conversion per individual
 * glyph pixel (~thousands of rect calls on every GAME frame).
 * Our menu uses scale 1 or 2; write each lit dot directly with a
 * pre-converted colour. Every dot is independently bounds checked. */
static void txt(Canvas *f, int x, int y, const char *s,
                uint32_t color, int scale)
{
    if (scale != 1 && scale != 2) return;
    const unsigned r = color & 255u, g = (color >> 8) & 255u;
    const unsigned b = (color >> 16) & 255u;
    const uint16_t color16 = cvt16(f->fmt, r, g, b);
    for (; *s && x < 450; ++s, x += 6 * scale) {
        const uint8_t *glyph = rows(*s);
        for (int ry = 0; ry < 7; ++ry) {
            const int py = y + ry * scale;
            if (py < 0 || py + scale > 272) continue;
            for (int rx = 0; rx < 5; ++rx) {
                if (!(glyph[ry] & (1u << (4 - rx)))) continue;
                const int px = x + rx * scale;
                if (px < 0 || px + scale > 480 ||
                    px + scale > f->stride) continue;
                if (f->fmt == 3) {
                    uint32_t *dst = (uint32_t *)f->p + py * f->stride + px;
                    dst[0] = color;
                    if (scale == 2) {
                        dst[1] = color;
                        dst[f->stride] = color;
                        dst[f->stride + 1] = color;
                    }
                } else {
                    uint16_t *dst = (uint16_t *)f->p + py * f->stride + px;
                    dst[0] = color16;
                    if (scale == 2) {
                        dst[1] = color16;
                        dst[f->stride] = color16;
                        dst[f->stride + 1] = color16;
                    }
                }
            }
        }
    }
}
static void num(char *out,int number)
{
    if(number<0)number=0;
    if(number>999)number=999;
    out[0]=(char)('0'+(number/100)%10);
    out[1]=(char)('0'+(number/10)%10);
    out[2]=(char)('0'+number%10);
    out[3]='%';out[4]=0;
}
static void draw_menu(Canvas *f)
{
    const uint32_t black=cvt32(15,21,28), panel=cvt32(28,38,47);
    const uint32_t green=cvt32(36,193,110), white=cvt32(232,240,239);
    const uint32_t muted=cvt32(162,181,190), selected_bg=cvt32(39,69,62);
    const int x=88,y=34,w=304,h=207;
    /* Draw the whole panel ONCE. Formerly a full black fill was
     * immediately overpainted by a 50K-pixel inner panel each frame.
     * Four tiny border strips preserve the menu's visual framing. */
    rect(f,x,y,w,h,panel);
    rect(f,x,y,w,2,black);
    rect(f,x,y+h-2,w,2,black);
    rect(f,x,y,2,h,black);
    rect(f,x+w-2,y,2,h,black);
    rect(f,x+2,y+2,w-4,27,green);
    txt(f,x+14,y+8,"PSPOTIFY BG MENU",black,2);
    static const char* title[6]={"MUSIC","MUSIC VOL","GAME VOL","NEXT TRACK",
                                 "PREV TRACK","PAUSE / PLAY"};
    for(int r=0;r<6;++r) {
        int py=y+39+r*22;
        if(r==selected)rect(f,x+9,py-4,w-18,20,selected_bg);
        txt(f,x+16,py,title[r],r==selected?green:white,1);
        if(r==0)txt(f,x+223,py,music_active?"ON":"OFF",green,1);
        if(r==1||r==2) {
            char value[5];
            num(value,r==1?music_volume:game_volume);
            txt(f,x+228,py,value,(r==2&&!game_hook)?muted:green,1);
        }
    }
    if(spotify_live_active)txt(f,x+16,y+172,"SPOTIFY MUSIC CONTROLS",green,1);
    else if(!game_hook)txt(f,x+16,y+172,"GAME AUDIO HOOK UNAVAILABLE",muted,1);
    else txt(f,x+16,y+172,music_paused?"PAUSED":"PLAYING",muted,1);
    txt(f,x+16,y+186,"L R TRI MENU  X ACTION",muted,1);
}

/* Validate an exact candidate buffer and never paint beyond PSP eDRAM.
 * Buffers can be supplied as cached or uncached pointers; normalize both. */
static int paint_buffer(void *addr, int stride, int fmt)
{
    if (!visible || !running || !addr || stride < 480 || stride > 1024 ||
        fmt < 0 || fmt > 3) return -1;

    uintptr_t norm = ((uintptr_t)addr) & 0x0fffffffu;
    if (norm < 0x04000000u || norm >= 0x04200000u) return -1;
    uintptr_t needed = (uintptr_t)stride * 272u * (fmt == 3 ? 4u : 2u);
    if (norm + needed > 0x04200000u) return -1;

    /* PSP uncached eDRAM alias: no stale CPU cache lines from our painting. */
    Canvas c = { (uint8_t *)(norm | 0x40000000u), stride, fmt };
    if (!bg_cache_pixels) {
        /* Fail open when PSP cannot allocate the optional user cache. */
        draw_menu(&c);
        return 0;
    }
    if (!bg_cache_ready || bg_cache_fmt != fmt) {
        /* Only request a rebuild; never rasterize from a game syscall. */
        bg_cache_wanted_fmt = fmt;
        return -1;
    }

    /* The cache has 480-pixel pitch, whereas the GAME can use 480..1024.
     * Only copy the panel; preserve the entire rest of the game frame. */
    const unsigned bpp = fmt == 3 ? 4u : 2u;
    const unsigned bytes_per_row = BG_MENU_W * bpp;
    const uint8_t *src = bg_cache_pixels +
        ((BG_MENU_Y * BG_CACHE_STRIDE) + BG_MENU_X) * bpp;
    uint8_t *dst = c.p + ((BG_MENU_Y * stride) + BG_MENU_X) * bpp;
    for (int row = 0; row < BG_MENU_H; ++row) {
        memcpy(dst, src, bytes_per_row);
        src += BG_CACHE_STRIDE * bpp;
        dst += stride * bpp;
    }
    return 0;
}

/* Hook only paints; no file access or logging from the game's display call.
 * The original address is a kernel entry point, not a patched syscall stub,
 * so calling it directly does not recurse into this hook. */
/* Drawing runs from both a GAME syscall and a vblank fallback.
 * A plain !painting check races. Use a tiny kernel interrupt-masked
 * region ONLY to claim/release the flag, NEVER around eDRAM drawing.
 * This is safe on Allegrex regardless of LL/SC compiler support and
 * never blocks waiting for another painter in a display syscall. */
static int paint_claim(void)
{
    unsigned int intr = sceKernelCpuSuspendIntr();
    const int acquired = !painting;
    if (acquired) painting = 1;
    sceKernelCpuResumeIntr(intr);
    return acquired;
}
static void paint_release(void)
{
    unsigned int intr = sceKernelCpuSuspendIntr();
    painting = 0;
    sceKernelCpuResumeIntr(intr);
}

static int bg_set_frame_buf_hook(void *top, int stride, int fmt, int sync)
{
    if (visible && running && bg_cache_pixels &&
        (bg_cache_fmt != fmt || !bg_cache_ready))
        bg_cache_wanted_fmt = fmt;
    last_flip_us = sceKernelGetSystemTimeLow();
    ++flip_calls;
    if (visible && running && paint_claim()) {
        if (paint_buffer(top, stride, fmt) == 0)
            last_hook_paint_us = sceKernelGetSystemTimeLow();
        paint_release();
    }
    if (real_set_frame_buf)
        return real_set_frame_buf(top, stride, fmt, sync);
    return -1;
}

static int install_flip_hook(void)
{
    /* Official PSP NID for sceDisplaySetFrameBuf. ARK searches this module's
     * export table; prefer the user-facing library used by most PSP games. */
    u32 addr = sctrlHENFindFunction("sceDisplay_Service", "sceDisplay",
                                    0x289D82FEu);
    if (!addr)
        addr = sctrlHENFindFunction("sceDisplay_Service", "sceDisplay_driver",
                                    0x289D82FEu);
    if (!addr) return -1; /* Poll-only fallback, never patch unknown address. */

    real_set_frame_buf = (int (*)(void *, int, int, int))addr;
    sctrlHENPatchSyscall((void *)addr, (void *)bg_set_frame_buf_hook);
    hook_installed = 1;
    return 0;
}

/* In engines bypassing SetFrameBuf, paint the current screen on vblank.
 * This cannot ensure every game frame is covered, but stops the old two
 * arbitrary 8.5-ms writes per frame which caused visible tearing. */
static int poll_paint(void)
{
    void *addr = NULL;
    int stride = 0, fmt = -1;
    int k1 = pspSdkSetK1(0);
    int result = sceDisplayGetFrameBuf(&addr, &stride, &fmt,
                                      PSP_DISPLAY_SETBUF_IMMEDIATE);
    pspSdkSetK1(k1);
    if (result < 0) return -1;
    return paint_buffer(addr, stride, fmt);
}

/* Called only from the independent overlay thread. Both rasterization
 * and frame blit use paint_claim, so a GAME flip never sees a partially
 * updated cache. The next flip still receives a complete old frame while
 * the new menu state is being prepared. */
static void update_menu_cache(int fmt)
{
    if (!bg_cache_pixels || fmt < 0 || fmt > 3) return;
    const unsigned revision = state_revision;
    if (bg_cache_ready && bg_cache_fmt == fmt &&
        bg_cache_revision == revision)
        return;
    if (!paint_claim()) return;

    Canvas c = { bg_cache_pixels, BG_CACHE_STRIDE, fmt };
    draw_menu(&c);
    bg_cache_fmt = fmt;
    bg_cache_revision = revision;
    bg_cache_ready = 1;
    paint_release();
}

static int cache_display_format(void)
{
    void *addr = NULL;
    int stride = 0, fmt = -1;
    int k1 = pspSdkSetK1(0);
    int result = sceDisplayGetFrameBuf(&addr, &stride, &fmt,
                                      PSP_DISPLAY_SETBUF_IMMEDIATE);
    pspSdkSetK1(k1);
    return result >= 0 && fmt >= 0 && fmt <= 3 ? fmt : -1;
}

static int overlay_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    while (running) {
        /* Independent kernel overlay worker is a last-resort rescue path.
         * If game threads are suspended and music/controller worker fails to
         * check in for >=3 seconds, resume GAME threads and hide the menu.
         * No filesystem or audio calls in this watchdog path. */
        /* The audio-output call and the controller/menu loop share one
         * GAME worker. If the audio driver stalls, the menu must not stay
         * painted forever or keep hiding the game's buttons. This rescue
         * also applies with native Spotify audio active (game not frozen).
         * The normal ~23-ms audio block is nowhere near this threshold. */
        if (visible &&
            (unsigned)(sceKernelGetSystemTimeLow() - worker_heartbeat_us) > 2500000u) {
            visible = 0;
            if (bg_pause_active()) bg_pause_resume();
            bg_input_guard_release();
        }
        if (!visible) {
            sceKernelDelayThread(30000);
            continue;
        }
        /* Use vblank polling only when the incoming-framebuffer hook has
         * not successfully painted for 100 ms (or could not be installed).
         * Continuously painting both paths can race the game's rendering
         * and cause overlay flicker. */
        sceDisplayWaitVblankStart();
        /* Build from the GAME's current format outside the display hook.
         * In poll-only mode or while the GAME is paused, query the active
         * format instead. Nothing in this path touches Spotify sockets. */
        if (bg_cache_pixels) {
            int fmt = bg_cache_wanted_fmt;
            if (!hook_installed || fmt < 0)
                fmt = cache_display_format();
            update_menu_cache(fmt);
        }
        const unsigned now = sceKernelGetSystemTimeLow();
        const unsigned revision = state_revision;
        if (running && visible &&
            (!hook_installed ||
             (unsigned)(now - last_hook_paint_us) > 100000u) &&
            (revision != last_poll_revision ||
             (unsigned)(now - last_poll_paint_us) >= BG_OVERLAY_POLL_REFRESH_US) &&
            paint_claim()) {
            if (poll_paint() == 0) {
                last_poll_paint_us = sceKernelGetSystemTimeLow();
                last_poll_revision = revision;
            }
            paint_release();
        }
    }
    return 0;
}

int bg_overlay_start(void)
{
    running = 1;
    visible = 0;
    flip_calls = 0;
    painting = 0;
    hook_installed = 0;
    last_flip_us = 0;
    last_hook_paint_us = 0;
    last_poll_paint_us = 0;
    last_poll_revision = 0;
    state_revision = 1;
    worker_heartbeat_us = sceKernelGetSystemTimeLow();
    bg_cache_fmt = -1;
    bg_cache_wanted_fmt = -1;
    bg_cache_ready = 0;
    bg_cache_revision = 0;
    bg_cache_uid = sceKernelAllocPartitionMemory(
        PSP_MEMORY_PARTITION_USER, "BG19 menu raster cache",
        PSP_SMEM_Low, BG_CACHE_BYTES, NULL);
    bg_cache_pixels = bg_cache_uid >= 0
        ? (uint8_t *)sceKernelGetBlockHeadAddr(bg_cache_uid) : NULL;
    if (!bg_cache_pixels && bg_cache_uid >= 0) {
        sceKernelFreePartitionMemory(bg_cache_uid);
        bg_cache_uid = -1;
    }
    /* Default: fast incoming-framebuffer hook. For problem titles the
     * explicit poll-only switch avoids all GAME display syscall painting. */
    if (!poll_only_requested())
        install_flip_hook();
    draw_thread = sceKernelCreateThread("bg_menu_draw", overlay_thread,
                                         0x32, 0x2000, 0, 0);
    if (draw_thread < 0) {
        running = 0;
        if (hook_installed) {
            sctrlHENPatchSyscall((void *)bg_set_frame_buf_hook,
                                  (void *)real_set_frame_buf);
            hook_installed = 0;
        }
        if (bg_cache_uid >= 0) {
            sceKernelFreePartitionMemory(bg_cache_uid);
            bg_cache_uid = -1;
            bg_cache_pixels = NULL;
        }
        return -1;
    }
    if (sceKernelStartThread(draw_thread, 0, 0) < 0) {
        sceKernelDeleteThread(draw_thread);
        draw_thread = -1;
        running = 0;
        if (hook_installed) {
            sctrlHENPatchSyscall((void *)bg_set_frame_buf_hook,
                                  (void *)real_set_frame_buf);
            hook_installed = 0;
        }
        if (bg_cache_uid >= 0) {
            sceKernelFreePartitionMemory(bg_cache_uid);
            bg_cache_uid = -1;
            bg_cache_pixels = NULL;
        }
        return -1;
    }
    return 0;
}

void bg_overlay_stop(void)
{
    visible = 0;
    running = 0;
    if (draw_thread >= 0) {
        SceUInt timeout = 500000;
        if (sceKernelWaitThreadEnd(draw_thread, &timeout) < 0)
            sceKernelTerminateThread(draw_thread);
        sceKernelDeleteThread(draw_thread);
        draw_thread = -1;
    }
    /* Remove the syscall replacement before unloading the PRX. Never leave
     * the game's display dispatcher pointing at freed code. */
    if (hook_installed) {
        sctrlHENPatchSyscall((void *)bg_set_frame_buf_hook,
                              (void *)real_set_frame_buf);
        hook_installed = 0;
        real_set_frame_buf = NULL;
    }
    /* The display replacement is now removed and the independent painter
     * has been joined. Do not free a source buffer if an in-flight syscall
     * is still reading it; let the GAME lifecycle reclaim that partition. */
    if (bg_cache_uid >= 0 && !painting) {
        sceKernelFreePartitionMemory(bg_cache_uid);
        bg_cache_uid = -1;
        bg_cache_pixels = NULL;
    }
}

/* 1 = syscall renderer was installed (not proof the game calls it);
 * 0 = poll-only fallback. This is written to status.log outside hook. */
int bg_overlay_flip_hook_available(void) { return hook_installed; }
int bg_overlay_cache_available(void) { return bg_cache_pixels != NULL; }

void bg_overlay_heartbeat(void)
{
    worker_heartbeat_us = sceKernelGetSystemTimeLow();
}
void bg_overlay_show(int show)
{
    if (show && !visible) {
        last_hook_paint_us = 0; /* Allow fallback until first successful hook paint. */
        last_poll_paint_us = 0; /* Draw immediately on first vblank. */
        ++state_revision;
    }
    visible = show;
}
int bg_overlay_visible(void){return visible;}
void bg_overlay_state(int active,int mvol,int gvol,int hooks,int paused,int row,int track,int spotify_live)
{
    if (music_active != active || music_volume != mvol ||
        game_volume != gvol || game_hook != hooks ||
        music_paused != paused || selected != row ||
        track_idx != track || spotify_live_active != spotify_live)
        ++state_revision;
    music_active=active;music_volume=mvol;game_volume=gvol;
    game_hook=hooks;music_paused=paused;selected=row;track_idx=track;
    spotify_live_active=spotify_live;
}
