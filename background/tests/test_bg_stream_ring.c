/* Host-only logic tests: cc -std=c99 -Wall -Wextra -Werror
 *   ../bg_stream_ring.c test_bg_stream_ring.c -o test_bg_stream_ring */
#include "../bg_stream_ring.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BgStreamRing ring;
static int16_t src[BG_STREAM_RING_FRAMES * 2u];
static int16_t dst[BG_STREAM_RING_FRAMES * 2u];

static void pattern(unsigned base, unsigned frames)
{
    for (unsigned i=0;i<frames;i++) {
        src[i*2] = (int16_t)((base + i) & 0x7fffu);
        src[i*2+1] = (int16_t)(~(base + i) & 0x7fffu);
    }
}
static void check(unsigned base, unsigned frames)
{
    for (unsigned i=0;i<frames;i++) {
        assert(dst[i*2] == (int16_t)((base + i) & 0x7fffu));
        assert(dst[i*2+1] == (int16_t)(~(base + i) & 0x7fffu));
    }
}
int main(void)
{
    assert(!bg_stream_ring_valid(&ring));
    bg_stream_ring_init(&ring);
    assert(bg_stream_ring_valid(&ring));
    assert(bg_stream_ring_available(&ring) == 0);
    memset(dst, 0xA5, 4096);
    assert(bg_stream_ring_pop(&ring, dst, 1024) == 0);
    for (int i=0;i<2048;i++) assert(dst[i] == 0);
    assert(ring.underruns == 1);

    pattern(0, BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_push(&ring, src, BG_STREAM_RING_FRAMES) == BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_available(&ring) == BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_push(&ring, src, 123) == 0);
    assert(ring.overruns == 1);
    assert(bg_stream_ring_pop(&ring, dst, BG_STREAM_RING_FRAMES) == BG_STREAM_RING_FRAMES);
    check(0, BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_available(&ring) == 0);

    /* Wrap boundary and partial enqueue/dequeue behavior. */
    pattern(1234, 1500);
    assert(bg_stream_ring_push(&ring, src, 1500) == 1500);
    assert(bg_stream_ring_pop(&ring, dst, 800) == 800);
    check(1234, 800);
    assert(bg_stream_ring_pop(&ring, dst, 1024) == 700);
    check(2034, 700);
    for (int i=1400;i<2048;i++) assert(dst[i]==0);

    pattern(2000, 32768);
    assert(bg_stream_ring_push(&ring, src, 32768) == 32768);
    assert(bg_stream_ring_pop(&ring, dst, 32768) == 32768);
    check(2000, 32768);
    assert(bg_stream_ring_available(&ring) == 0);

    pattern(0, BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_push(&ring, src, BG_STREAM_RING_FRAMES) == BG_STREAM_RING_FRAMES);
    bg_stream_ring_end(&ring);
    assert(!bg_stream_ring_finished(&ring));
    assert(bg_stream_ring_push(&ring, src, 1) == 0);
    assert(bg_stream_ring_pop(&ring, dst, BG_STREAM_RING_FRAMES) == BG_STREAM_RING_FRAMES);
    assert(bg_stream_ring_finished(&ring));
    /* BG-18: cross-module media controls must not touch PCM indexes. */
    bg_stream_ring_init(&ring);
    uint32_t ctrl_seq = 0, ctrl_cmd = 0;
    assert(!bg_stream_control_request(&ring, BG_STREAM_CONTROL_NEXT));
    ring.control_active = 1;
    assert(!bg_stream_control_request(&ring, 0));
    assert(!bg_stream_control_request(&ring, 4));
    assert(bg_stream_control_request(&ring, BG_STREAM_CONTROL_NEXT));
    assert(!bg_stream_control_request(&ring, BG_STREAM_CONTROL_PREV));
    assert(bg_stream_control_pending(&ring, &ctrl_seq, &ctrl_cmd));
    assert(ctrl_seq == 1 && ctrl_cmd == BG_STREAM_CONTROL_NEXT);
    assert(bg_stream_ring_available(&ring) == 0);
    bg_stream_control_ack(&ring, ctrl_seq);
    assert(!bg_stream_control_pending(&ring, &ctrl_seq, &ctrl_cmd));
    assert(bg_stream_control_request(&ring, BG_STREAM_CONTROL_PREV));
    assert(bg_stream_control_pending(&ring, &ctrl_seq, &ctrl_cmd));
    assert(ctrl_seq == 2 && ctrl_cmd == BG_STREAM_CONTROL_PREV);
    bg_stream_control_ack(&ring, ctrl_seq);
    assert(bg_stream_control_request(&ring, BG_STREAM_CONTROL_PLAY_PAUSE));
    assert(bg_stream_control_pending(&ring, &ctrl_seq, &ctrl_cmd));
    assert(ctrl_seq == 3 && ctrl_cmd == BG_STREAM_CONTROL_PLAY_PAUSE);
    ring.control_active = 0;
    assert(!bg_stream_control_request(&ring, BG_STREAM_CONTROL_NEXT));
    puts("BG-16 PCM ring + BG-18 media mailbox tests: PASS");
    return 0;
}
