#ifndef PSPOTIFY_BG19_NATIVE_PLAYER_H
#define PSPOTIFY_BG19_NATIVE_PLAYER_H

#include "../bg_stream_ring.h"
#include <stdint.h>

/* Set before spotify_ctx_play; player is linked from the already-working
 * standalone PSPotify session flow, but decodes on the USER SC CPU rather
 * than accessing the game's Media Engine or audio driver. */
void bg_native_player_bind(BgStreamRing *ring, volatile int *stopping,
                           void (*log_line)(const char *));
int bg_native_player_direction(void); /* -1, 0, +1 */
void bg_native_player_clear_direction(void);

#endif
