#ifndef PSPOTIFY_BG_STREAM_BRIDGE_H
#define PSPOTIFY_BG_STREAM_BRIDGE_H
#include "bg_stream_ring.h"

/* Returns 1 with launch args when stream-mode.txt is explicitly enabled
 * and a USER-partition ring was allocated. Otherwise returns 0. */
int bg_stream_bridge_prepare(BgStreamLaunch *args, void (*logline)(const char *));
BgStreamRing *bg_stream_bridge_ring(void);
#endif
