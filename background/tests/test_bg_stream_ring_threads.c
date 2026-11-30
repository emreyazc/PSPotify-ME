/* Host-only concurrent single producer/single consumer stress test.
 * Requires pthreads; deliberately not linked into a PSP PRX. */
#include "../bg_stream_ring.h"
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <sched.h>

#define TOTAL_FRAMES 250000u
static BgStreamRing ring;
static volatile int failure;

static void *producer(void *p)
{
    (void)p;
    uint32_t position = 0;
    int16_t samples[1024 * 2];
    while (position < TOTAL_FRAMES && !failure) {
        uint32_t count = TOTAL_FRAMES - position;
        if (count > 1024) count = 1024;
        for (uint32_t i=0; i<count; ++i) {
            samples[2*i]=(int16_t)((position+i) & 0x7fff);
            samples[2*i+1]=(int16_t)(((position+i) ^ 0x5244u) & 0x7fff);
        }
        uint32_t written = bg_stream_ring_push(&ring, samples, count);
        position += written;
        if (!written) sched_yield();
    }
    bg_stream_ring_end(&ring);
    return NULL;
}
static void *consumer(void *p)
{
    (void)p;
    uint32_t position=0;
    int16_t samples[1024 * 2];
    while (position < TOTAL_FRAMES && !failure) {
        uint32_t avail = bg_stream_ring_available(&ring);
        if (!avail) { sched_yield(); continue; }
        uint32_t count = avail > 1024 ? 1024 : avail;
        if (count > TOTAL_FRAMES-position) count = TOTAL_FRAMES-position;
        uint32_t read = bg_stream_ring_pop(&ring,samples,count);
        if(read != count) { failure=1; break; }
        for (uint32_t i=0;i<read;++i) {
            if (samples[2*i] != (int16_t)((position+i) & 0x7fff) ||
                samples[2*i+1] != (int16_t)(((position+i) ^ 0x5244u) & 0x7fff)) {
                failure=2; break;
            }
        }
        position+=read;
    }
    return NULL;
}
int main(void)
{
    bg_stream_ring_init(&ring);
    pthread_t prod,cons;
    assert(pthread_create(&prod,0,producer,0)==0);
    assert(pthread_create(&cons,0,consumer,0)==0);
    pthread_join(prod,0);pthread_join(cons,0);
    assert(!failure && bg_stream_ring_finished(&ring));
    puts("BG-16 concurrent producer-consumer test: PASS");
    return 0;
}
