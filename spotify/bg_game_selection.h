#ifndef SPOTIFY_BG_GAME_SELECTION_H
#define SPOTIFY_BG_GAME_SELECTION_H

/* XMB PSPotify EBOOT -> next GAME's BG-19 native Spotify worker.
 * Plain ASCII *selection only*. Never put OAuth tokens, passwords, AP
 * keys or other private auth material in this shared hand-off file.
 *
 * Formats:
 *   LIKED\n
 *   PLAYLIST <22-character Spotify Base62 playlist ID>\n
 *   OFF\n
 *
 * A valid selection opts the GAME plugin into one deferred automatic
 * network startup; OFF and absent files retain manual-launch mode.
 * The USER PRX reads once at Spotify startup. Changing a playlist while
 * a game is running requires restarting that BG session. A selection
 * survives EBOOT exit and loading another PSP GAME. */
#define SPOTIFY_BG_SELECTION_PATH \
    "ms0:/seplugins/pspotify_bg/selected-playlist.txt"

#endif
