#ifndef PSPOTIFY_BG_LIVE_UDP_H
#define PSPOTIFY_BG_LIVE_UDP_H
#include "../bg_stream_ring.h"

/* Run after network init + APCTL GOT_IP, in the USER PRX only.
 * This opt-in mode receives live audio from a paired computer.
 * Never attempts any Spotify authentication or Media Engine access. */
void bg_live_udp_receive(BgStreamRing *ring, volatile int *stop,
                         void (*log_text)(const char *),
                         void (*log_code)(const char *, int));
#endif
