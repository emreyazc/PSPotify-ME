/* Optional PCM shared-memory bridge. BG-14I's normal GAME boot and
 * WAV playback do not allocate extra memory or launch any network code. */
#include "bg_stream_bridge.h"
#include <pspkernel.h>
#include <pspsysmem.h>
#include <pspiofilemgr.h>
#include <pspmodulemgr.h>
#include <stdint.h>

#define STREAM_MODE_PATH "ms0:/seplugins/pspotify_bg/stream-mode.txt"
static SceUID stream_mem_id = -1;
static BgStreamRing *stream_ring;

static int stream_mode_enabled(void)
{
    char ch = 0;
    SceUID fd = sceIoOpen(STREAM_MODE_PATH, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, &ch, 1);
    sceIoClose(fd);
    return n == 1 && ch == '1';
}

int bg_stream_bridge_prepare(BgStreamLaunch *args, void (*logline)(const char *))
{
    if (!args || !stream_mode_enabled()) return 0;
    if (!stream_ring) {
        stream_mem_id = sceKernelAllocPartitionMemory(
            PSP_MEMORY_PARTITION_USER, "PSPotify PCM ring", PSP_SMEM_Low,
            (SceSize)sizeof(BgStreamRing), NULL);
        if (stream_mem_id < 0) {
            if (logline) logline("BGSTREAM: USER partition allocation failed; WAV fallback");
            return 0;
        }
        stream_ring = (BgStreamRing *)sceKernelGetBlockHeadAddr(stream_mem_id);
        if (!stream_ring) {
            if (logline) logline("BGSTREAM: USER partition pointer unavailable; WAV fallback");
            sceKernelFreePartitionMemory(stream_mem_id);
            stream_mem_id = -1;
            return 0;
        }
        bg_stream_ring_init(stream_ring);
        if (logline) logline("BGSTREAM: PCM ring allocated in USER partition");
    }

    args->magic = BG_STREAM_LAUNCH_MAGIC;
    args->version = BG_STREAM_RING_VERSION;
    args->ring_addr = (uint32_t)(uintptr_t)stream_ring;
    args->ring_bytes = (uint32_t)sizeof(BgStreamRing);
    return 1;
}

BgStreamRing *bg_stream_bridge_ring(void)
{
    return stream_ring;
}

/* Do not release this block during in-GAME network module activity:
 * user worker may still be accessing it. GAME teardown reclaims its
 * user partition. An explicit safe worker join/unload is future work. */
