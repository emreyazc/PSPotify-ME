/* BG-19 USER PRX: provide newlib's missing process-level _exit symbol.
 *
 * Unlike a standalone PSP EBOOT, this module is loaded into a running
 * GAME and MUST NOT call sceKernelExitGame or self-unload the entire
 * process on abort()/exit(). The symbol is pulled in by newlib's abort
 * implementation when using stdio/formatting in the native Spotify code.
 *
 * This is deliberately a last-resort failure path, not a normal module
 * shutdown method. It terminates only the current USER thread. If the
 * PSP kernel unexpectedly returns from ExitDeleteThread, yield forever.
 * The GAME plugin's normal stream/EOS handling and its watchdog remain
 * separate from this emergency function.
 */
#include <pspthreadman.h>

void _exit(int status) __attribute__((noreturn));

void _exit(int status)
{
    sceKernelExitDeleteThread(status);
    for (;;) {
        sceKernelDelayThread(1000000);
    }
}
