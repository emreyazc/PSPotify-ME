#ifndef PSPOTIFY_BG_STREAM_RING_H
#define PSPOTIFY_BG_STREAM_RING_H

#include <stdint.h>

/* Single-producer/single-consumer PCM bridge. Both modules run on PSP's
 * Allegrex CPU; put this object in USER partition memory before sharing its
 * address with the companion PRX. No filesystem IO or socket calls here. */
#define BG_STREAM_RING_MAGIC 0x42535231u /* 'BSR1' */
#define BG_STREAM_RING_VERSION 2u
#define BG_STREAM_RING_FRAMES 65536u
#define BG_STREAM_RATE 44100u
#define BG_STREAM_CHANNELS 2u
#define BG_STREAM_BLOCK_FRAMES 1024u
#define BG_STREAM_PREBUFFER_FRAMES 22050u

/* GAME -> USER -> desktop Spotify media control. Zero=none. */
#define BG_STREAM_CONTROL_PLAY_PAUSE 1u
#define BG_STREAM_CONTROL_NEXT 2u
#define BG_STREAM_CONTROL_PREV 3u

/* 65,536 frames = 262,144 PCM bytes = ~1.49 seconds at 44.1 kHz stereo.
 * A single producer changes write_pos; a single consumer changes read_pos.
 * Head/tail use monotonically increasing uint32 counters (not ring indices). */
typedef struct BgStreamRing {
    uint32_t magic;
    uint32_t version;
    uint32_t rate;
    uint32_t channels;
    volatile uint32_t read_pos;
    volatile uint32_t write_pos;
    volatile uint32_t eos;
    volatile uint32_t overruns;
    volatile uint32_t underruns;
    /* GAME produces requests, USER acknowledges after sending to PC.
     * These fields are never modified by the audio consumer/producer. */
    volatile uint32_t control_active;
    volatile uint32_t control_seq;
    volatile uint32_t control_cmd;
    volatile uint32_t control_ack;
    int16_t samples[BG_STREAM_RING_FRAMES * BG_STREAM_CHANNELS];
} BgStreamRing;

/* Initialize only with both producer and consumer stopped. */
void bg_stream_ring_init(BgStreamRing *ring);
/* 1 when the object has a recognizable header, else 0. */
int bg_stream_ring_valid(const BgStreamRing *ring);
/* Number of playable stereo frames (0 for invalid or corrupted state). */
uint32_t bg_stream_ring_available(const BgStreamRing *ring);
/* Try to enqueue frames. Can return a partial count if full; never overwrites. */
uint32_t bg_stream_ring_push(BgStreamRing *ring, const int16_t *pcm, uint32_t frames);
/* Drain up to frames. Remaining output is silence. Returns real frame count. */
uint32_t bg_stream_ring_pop(BgStreamRing *ring, int16_t *pcm, uint32_t frames);
/* Producer signals that it will not add more audio. */
void bg_stream_ring_end(BgStreamRing *ring);
/* True only if producer ended and all buffered audio has been drained. */
int bg_stream_ring_finished(const BgStreamRing *ring);

/* Nonblocking, one outstanding media-key command at a time.
 * GAME must not perform network or filesystem I/O for media controls. */
int bg_stream_control_request(BgStreamRing *ring, uint32_t command);
int bg_stream_control_pending(const BgStreamRing *ring,
                              uint32_t *sequence, uint32_t *command);
void bg_stream_control_ack(BgStreamRing *ring, uint32_t sequence);

/* A typed, copied sceKernelStartModule argument; not a raw kernel pointer.
 * The ring allocation itself must reside in the PSP USER partition.
 * A module that receives it must validate address, size and header. */
#define BG_STREAM_LAUNCH_MAGIC 0x42534C31u /* 'BSL1' */
typedef struct BgStreamLaunch {
    uint32_t magic;
    uint32_t version;
    uint32_t ring_addr;
    uint32_t ring_bytes;
} BgStreamLaunch;

#endif
