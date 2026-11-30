/* Minimal spotify/memory.h support for BG-19 USER PRX.
 * Deliberately does not use the standalone EBOOT's libcglue heap wrapper;
 * that wrapper was designed to inspect EBOOT-owned heap reservations. */
#include "../../spotify/memory.h"
#include "../../spotify/log.h"
#include <pspsysmem.h>
#include <stdint.h>

int spotify_device_model = 1;

memory_snapshot memory_read(void)
{
    memory_snapshot s = {0};
    s.kernel_free = sceKernelTotalFreeMemSize();
    s.kernel_max = sceKernelMaxFreeMemSize();
    return s;
}

void memory_log(const char *stage)
{
    memory_snapshot s = memory_read();
    log_printf("BG19 MEM %s: free=%u max_block=%u\n",
               stage ? stage : "?", (unsigned)s.kernel_free,
               (unsigned)s.kernel_max);
}

size_t memory_track_budget(memory_snapshot state)
{
    (void)state;
    return 0; /* EBOOT budget algorithm is not valid in a running GAME. */
}
