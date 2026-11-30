#ifndef PSPOTIFY_BG19_NATIVE_RUNNER_H
#define PSPOTIFY_BG19_NATIVE_RUNNER_H
#include "../bg_stream_ring.h"

/* Reuses standalone EBOOT Spotify session/auth/metadata/CDN on PSP, no PC. */
void bg_native_run(BgStreamRing *ring, volatile int *stop,
                   void (*log_text)(const char *),
                   void (*log_code)(const char *, int));
#endif
