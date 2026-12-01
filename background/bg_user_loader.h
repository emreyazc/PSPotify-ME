#ifndef PSPOTIFY_BG_USER_LOADER_H
#define PSPOTIFY_BG_USER_LOADER_H
/* BG-14I: canary auto-start; network requires manual in-GAME request. */
void bg_user_loader_start(void (*logline)(const char *));
void bg_user_loader_start_network(void (*logline)(const char *));
/* Optional copied module arguments for a PCM USER-partition ring. */
void bg_user_loader_start_network_stream(void (*logline)(const char *),
                                        unsigned int args_size, const void *args_ptr);
void bg_user_loader_stop(void (*logline)(const char *));
/* Canary-only in-GAME 8s stop/unload; network worker self-cleans. */
void bg_user_loader_poll(void (*logline)(const char *));
/* Canary shutdown only; leave network PRX to normal GAME teardown. */
void bg_user_loader_shutdown(void (*logline)(const char *));
/* 1 while the in-GAME network USER PRX is loaded. The GAME menu must
 * not suspend all user threads while it owns an active Spotify session. */
int bg_user_loader_network_active(void);
#endif
