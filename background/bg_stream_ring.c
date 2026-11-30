/* BG-16: transport-neutral SPSC streaming PCM buffer.
 * Never block the game's audio thread on network, disk or decoder calls. */
#include "bg_stream_ring.h"
#include <string.h>

#define BG_STREAM_MASK (BG_STREAM_RING_FRAMES - 1u)

/* MIPS sync (via GCC) ensures PCM writes precede publishing write_pos, and
 * reads finish before publishing read_pos. On host this also acts as a fence. */
#define BG_STREAM_FENCE() __sync_synchronize()

void bg_stream_ring_init(BgStreamRing *ring)
{
    if (!ring) return;
    memset(ring, 0, sizeof(*ring));
    ring->version = BG_STREAM_RING_VERSION;
    ring->rate = BG_STREAM_RATE;
    ring->channels = BG_STREAM_CHANNELS;
    BG_STREAM_FENCE();
    ring->magic = BG_STREAM_RING_MAGIC;
}

int bg_stream_ring_valid(const BgStreamRing *ring)
{
    return ring && ring->magic == BG_STREAM_RING_MAGIC &&
           ring->version == BG_STREAM_RING_VERSION &&
           ring->rate == BG_STREAM_RATE &&
           ring->channels == BG_STREAM_CHANNELS;
}

uint32_t bg_stream_ring_available(const BgStreamRing *ring)
{
    if (!bg_stream_ring_valid(ring)) return 0;
    BG_STREAM_FENCE();
    uint32_t available = ring->write_pos - ring->read_pos;
    return available <= BG_STREAM_RING_FRAMES ? available : 0;
}

uint32_t bg_stream_ring_push(BgStreamRing *ring, const int16_t *pcm, uint32_t frames)
{
    if (!bg_stream_ring_valid(ring) || !pcm || !frames || ring->eos) return 0;
    uint32_t w = ring->write_pos;
    BG_STREAM_FENCE();
    uint32_t used = w - ring->read_pos;
    if (used > BG_STREAM_RING_FRAMES) return 0;
    uint32_t room = BG_STREAM_RING_FRAMES - used;
    uint32_t take = frames < room ? frames : room;
    uint32_t off = w & BG_STREAM_MASK;
    uint32_t first = take < BG_STREAM_RING_FRAMES - off ? take : BG_STREAM_RING_FRAMES - off;
    memcpy(&ring->samples[off * 2u], pcm, (size_t)first * 4u);
    if (take > first)
        memcpy(&ring->samples[0], pcm + first * 2u, (size_t)(take - first) * 4u);
    BG_STREAM_FENCE();
    ring->write_pos = w + take;
    if (take < frames) ring->overruns++;
    return take;
}

uint32_t bg_stream_ring_pop(BgStreamRing *ring, int16_t *pcm, uint32_t frames)
{
    if (!pcm || !frames) return 0;
    /* Always return a completely initialized output block. */
    memset(pcm, 0, (size_t)frames * 4u);
    if (!bg_stream_ring_valid(ring)) return 0;
    uint32_t r = ring->read_pos;
    BG_STREAM_FENCE();
    uint32_t used = ring->write_pos - r;
    if (used > BG_STREAM_RING_FRAMES) return 0;
    uint32_t take = frames < used ? frames : used;
    uint32_t off = r & BG_STREAM_MASK;
    uint32_t first = take < BG_STREAM_RING_FRAMES - off ? take : BG_STREAM_RING_FRAMES - off;
    memcpy(pcm, &ring->samples[off * 2u], (size_t)first * 4u);
    if (take > first)
        memcpy(pcm + first * 2u, &ring->samples[0], (size_t)(take - first) * 4u);
    BG_STREAM_FENCE();
    ring->read_pos = r + take;
    if (take < frames) ring->underruns++;
    return take;
}

void bg_stream_ring_end(BgStreamRing *ring)
{
    if (!bg_stream_ring_valid(ring)) return;
    BG_STREAM_FENCE();
    ring->eos = 1;
}

int bg_stream_ring_finished(const BgStreamRing *ring)
{
    return bg_stream_ring_valid(ring) && ring->eos &&
           bg_stream_ring_available(ring) == 0;
}


/* BG-18 GAME -> USER mailbox, independent of PCM SPSC indexes.
 * A single outstanding command is permitted so short key taps are not
 * overwritten before they can be sent to the Spotify Desktop sender. */
int bg_stream_control_request(BgStreamRing *ring, uint32_t command)
{
    if (!bg_stream_ring_valid(ring) || !ring->control_active ||
        command < BG_STREAM_CONTROL_PLAY_PAUSE ||
        command > BG_STREAM_CONTROL_PREV)
        return 0;
    if (ring->control_seq != ring->control_ack)
        return 0;
    ring->control_cmd = command;
    BG_STREAM_FENCE();
    ring->control_seq++;
    return 1;
}

int bg_stream_control_pending(const BgStreamRing *ring,
                              uint32_t *sequence, uint32_t *command)
{
    if (!bg_stream_ring_valid(ring) || !sequence || !command ||
        !ring->control_active)
        return 0;
    uint32_t seq = ring->control_seq;
    BG_STREAM_FENCE();
    if (seq == ring->control_ack) return 0;
    uint32_t cmd = ring->control_cmd;
    if (cmd < BG_STREAM_CONTROL_PLAY_PAUSE ||
        cmd > BG_STREAM_CONTROL_PREV)
        return 0;
    *sequence = seq;
    *command = cmd;
    return 1;
}

void bg_stream_control_ack(BgStreamRing *ring, uint32_t sequence)
{
    if (!bg_stream_ring_valid(ring)) return;
    BG_STREAM_FENCE();
    ring->control_ack = sequence;
}
