/* BG-17: desktop Spotify audio -> PSP GAME ring.
 * Transport: local-network UDP, 44.1 kHz signed PCM16 stereo.
 * Sender uses WASAPI loopback of the Windows Spotify output device.
 * No decrypted music is saved; packets are never forwarded externally.
 * Run exclusively in the USER network companion, never GAME kernel. */
#include "stream_live_udp.h"
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspnet_inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <stdint.h>
#include <string.h>

#define LIVE_MODE_PATH "ms0:/seplugins/pspotify_bg/stream-live.txt"
#define LIVE_KEY_PATH "ms0:/seplugins/pspotify_bg/stream-key.txt"
#define LIVE_UDP_PORT 19116
#define LIVE_FRAMES 256u
#define LIVE_HEADER 20u
#define LIVE_CTRL_BYTES 20u
#define LIVE_PACKET_BYTES (LIVE_HEADER + LIVE_FRAMES * 4u)
#define LIVE_POLL_MS 50
#define LIVE_START_WAIT_US 15000000u
#define LIVE_STALL_US 5000000u
#define LIVE_FLAG_CHECK_US 2000000u

/* Static to avoid >1KB of packet/PCM storage on a small user thread stack. */
static unsigned char live_packet[LIVE_PACKET_BYTES] __attribute__((aligned(64)));
static const int16_t silence[LIVE_FRAMES * 2u] = {0};

static int still_enabled(void)
{
    char c = 0;
    SceUID fd = sceIoOpen(LIVE_MODE_PATH, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, &c, 1);
    sceIoClose(fd);
    return n == 1 && c == '1';
}

static int hex_digit(unsigned char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return (int)(c - 'A') + 10;
    return -1;
}

/* 16 hex characters, no newline: shared 8-byte LAN pairing secret.
 * Invalid or absent token = refuse streaming, not an open UDP speaker. */
static int read_live_key(unsigned char out[8])
{
    unsigned char ascii[17];
    SceUID fd = sceIoOpen(LIVE_KEY_PATH, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, ascii, sizeof ascii);
    sceIoClose(fd);
    if (n != 16) return 0;
    for (int i = 0; i < 8; ++i) {
        int hi = hex_digit(ascii[2 * i]);
        int lo = hex_digit(ascii[2 * i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return 1;
}

static uint32_t read_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static void write_be32(unsigned char *p, uint32_t value)
{
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

/* Send only to the authenticated current audio sender's source socket.
 * PC can receive controls on that same UDP socket, no PC firewall inbound
 * listening port or extra handshake. Do not ACK on send failure. */
static void send_pending_control(int s, BgStreamRing *ring,
                                 const struct sockaddr_in *peer,
                                 const unsigned char key[8],
                                 void (*log_text)(const char *))
{
    uint32_t sequence, command;
    if (!bg_stream_control_pending(ring, &sequence, &command)) return;
    unsigned char data[LIVE_CTRL_BYTES];
    memcpy(data, "PSC1", 4);
    memcpy(data + 4, key, 8);
    write_be32(data + 12, sequence);
    data[16] = 0;
    data[17] = (unsigned char)command;
    data[18] = data[19] = 0;
    /* Small redundant datagrams survive occasional WLAN packet loss.
     * PC deduplicates by sequence; control never waits for a response. */
    int sent = 0;
    for (int i = 0; i < 3; ++i) {
        int n = (int)sceNetInetSendto(s, data, sizeof data, 0,
                                     (const struct sockaddr *)peer, sizeof(*peer));
        if (n == (int)sizeof data) sent = 1;
    }
    if (sent) {
        bg_stream_control_ack(ring, sequence);
        log_text(command == BG_STREAM_CONTROL_NEXT ? "BGCTRL: NEXT sent to PC" :
                 command == BG_STREAM_CONTROL_PREV ? "BGCTRL: PREV sent to PC" :
                 "BGCTRL: PLAY_PAUSE sent to PC");
    }
}

void bg_live_udp_receive(BgStreamRing *ring, volatile int *stop,
                         void (*log_text)(const char *),
                         void (*log_code)(const char *, int))
{
    if (!ring || !stop || !log_text || !log_code || !bg_stream_ring_valid(ring))
        return;

    unsigned char key[8];
    if (!read_live_key(key)) {
        log_text("BGSPOTIFY: missing/invalid stream-key.txt; no UDP listener");
        bg_stream_ring_end(ring);
        return;
    }

    int s = sceNetInetSocket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        log_code("BGSPOTIFY: UDP socket failed", sceNetInetGetErrno());
        bg_stream_ring_end(ring);
        return;
    }
    int nonblocking = 1;
    if (sceNetInetSetsockopt(s, SOL_SOCKET, SO_NONBLOCK,
                            &nonblocking, sizeof(nonblocking)) < 0) {
        log_code("BGSPOTIFY: UDP nonblocking failed", sceNetInetGetErrno());
        goto finish;
    }
    struct sockaddr_in local;
    memset(&local, 0, sizeof local);
    local.sin_len = sizeof local;
    local.sin_family = AF_INET;
    local.sin_port = htons(LIVE_UDP_PORT);
    local.sin_addr.s_addr = 0;
    if (sceNetInetBind(s, (const struct sockaddr *)&local, sizeof local) < 0) {
        log_code("BGSPOTIFY: UDP bind failed", sceNetInetGetErrno());
        goto finish;
    }

    log_text("BGSPOTIFY: LIVE UDP ready on port 19116; waiting for Spotify PC");
    unsigned int began = sceKernelGetSystemTimeLow(), last_packet = began;
    unsigned int last_flag = began;
    uint32_t expected = 0;
    uint32_t received = 0, dropped = 0, lost = 0;
    int has_seq = 0;
    struct sockaddr_in peer;
    memset(&peer, 0, sizeof peer);
    int have_peer = 0;

    while (!*stop) {
        unsigned int now = sceKernelGetSystemTimeLow();
        if ((unsigned int)(now - last_flag) >= LIVE_FLAG_CHECK_US) {
            last_flag = now;
            if (!still_enabled()) {
                log_text("BGSPOTIFY: stream-live.txt OFF; shutting down");
                break;
            }
        }
        unsigned int inactive = (unsigned int)(now - last_packet);
        if (inactive >= (received ? LIVE_STALL_US : LIVE_START_WAIT_US)) {
            log_text(received ? "BGSPOTIFY: desktop sender stopped; WAV fallback"
                              : "BGSPOTIFY: no desktop sender; WAV fallback");
            break;
        }

        if (have_peer)
            send_pending_control(s, ring, &peer, key, log_text);

        SceNetInetPollfd pfd;
        memset(&pfd, 0, sizeof pfd);
        pfd.fd = s;
        pfd.events = SCE_NET_INET_POLLIN;
        int polled = sceNetInetPoll(&pfd, 1, LIVE_POLL_MS);
        if (polled < 0) {
            log_code("BGSPOTIFY: UDP poll failed", sceNetInetGetErrno());
            break;
        }
        if (polled == 0 || !(pfd.revents & SCE_NET_INET_POLLIN))
            continue;

        struct sockaddr_in source;
        memset(&source, 0, sizeof source);
        socklen_t source_len = sizeof source;
        int n = (int)sceNetInetRecvfrom(s, live_packet,
                                        sizeof live_packet, 0,
                                        (struct sockaddr *)&source, &source_len);
        /* PC sender's independent control thread sends an authenticated
         * heartbeat while the Windows audio capture may be idle during
         * Spotify PAUSE. Only accept from the established sender socket.
         * Heartbeats do not inject PCM and cannot activate a new stream. */
        if (n == 12 && has_seq && have_peer &&
            source_len == sizeof source &&
            source.sin_addr.s_addr == peer.sin_addr.s_addr &&
            source.sin_port == peer.sin_port &&
            !memcmp(live_packet, "PSH1", 4) &&
            !memcmp(live_packet + 4, key, 8)) {
            last_packet = sceKernelGetSystemTimeLow();
            continue;
        }
        if (n < (int)LIVE_HEADER)
            continue;
        if (memcmp(live_packet, "PSA1", 4) ||
            memcmp(live_packet + 4, key, 8))
            continue; /* No key, no audio. */
        uint32_t seq = read_be32(live_packet + 12);
        unsigned int frames = ((unsigned int)live_packet[16] << 8) |
                               (unsigned int)live_packet[17];
        if (!frames || frames > LIVE_FRAMES ||
            live_packet[18] != 0 || live_packet[19] != 0 ||
            n != (int)(LIVE_HEADER + frames * 4u) ||
            source_len != sizeof source || source.sin_family != AF_INET)
            continue;
        /* Authenticated packets select PC's return address. */
        peer = source;
        have_peer = 1;
        /* PCM is little-endian on sender and PSP Allegrex. Copy into
         * aligned scratch rather than dereferencing unaligned UDP data. */
        static int16_t samples[LIVE_FRAMES * 2u] __attribute__((aligned(64)));
        memcpy(samples, live_packet + LIVE_HEADER, frames * 4u);

        if (!has_seq) {
            expected = seq;
            has_seq = 1;
            ring->control_active = 1;
            log_text("BGSPOTIFY: first authenticated Spotify audio packet");
            log_text("BGCTRL: media control mailbox ready");
        }
        uint32_t gap = seq - expected;
        if (gap != 0) {
            if (gap > 0x80000000u) {
                ++dropped; /* late or duplicate packet */
                continue;
            }
            /* A new PC sender starts its sequence at zero; don't wedge
             * the receiver on the old sequence. Never reset a live ring. */
            if (gap > 1000u) {
                expected = seq;
                gap = 0;
            }
            /* Preserve time alignment for a few missing UDP datagrams. */
            unsigned int fill = gap > 8u ? 8u : gap;
            for (unsigned int i = 0; i < fill; ++i)
                bg_stream_ring_push(ring, silence, LIVE_FRAMES);
            lost += gap;
        }
        expected = seq + 1u;
        uint32_t accepted = bg_stream_ring_push(ring, samples, frames);
        if (accepted != frames) ++dropped;
        ++received;
        last_packet = sceKernelGetSystemTimeLow();
    }
    log_code("BGSPOTIFY: packets received", (int)received);
    log_code("BGSPOTIFY: packet sequence gaps", (int)lost);
    log_code("BGSPOTIFY: late/overflow packets", (int)dropped);

finish:
    ring->control_active = 0;
    sceNetInetClose(s);
    bg_stream_ring_end(ring);
    log_text("BGSPOTIFY: live PCM receiver finished; EOS signaled");
}
