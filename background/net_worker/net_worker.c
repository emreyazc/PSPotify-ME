/* BG-15B: bounded nonblocking DNS-free HTTP reachability probe from a manual-only
 * user-mode network worker. No Spotify credentials, TLS or GAME hooks.
 */
#include <pspkernel.h>
#include <pspsysmem.h>
#include <pspiofilemgr.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <pspnet_resolver.h>
#include <psputility_netmodules.h>
#include <psputility_netparam.h>
#include <pspwlan.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <stdint.h>
#include "../bg_stream_ring.h"
#include "../bg_pcm_source.h"
#include "stream_live_udp.h"
#ifdef PSPOTIFY_BG_NATIVE
#include "../native_worker/native_runner.h"
#define STREAM_NATIVE_PATH "ms0:/seplugins/pspotify_bg/native-mode.txt"
#endif

PSP_MODULE_INFO("PSPotify BG Network", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
#ifdef PSPOTIFY_BG_NATIVE
/* BG-19 heap isolation:
 * libcglue's auto-sized newlib heap can reserve nearly ALL remaining
 * USER RAM on the first stdio/malloc call (usually spotify_config_load).
 * That matched the device's 19 MiB -> 512 KiB cliff, leaving no memory
 * for a Spotify keepalive thread or TLS. Cap the native PRX heap at
 * 4 MiB and leave the remaining partition memory to the GAME, WLAN,
 * per-thread stacks and other separately loaded libraries.
 *
 * This symbol is an official PSPSDK override. The BG-18 non-native
 * PRX is unaffected. Never reduce the GAME memory safety guard to
 * compensate for an unconstrained libc heap. */
PSP_HEAP_SIZE_KB(4096);
#endif

#define LOG_PATH "ms0:/seplugins/pspotify_bg/net-worker.log"
#define ENABLE_PATH "ms0:/seplugins/pspotify_bg/net-worker-enable.txt"
#define HTTP_PROBE_PATH "ms0:/seplugins/pspotify_bg/http-probe.txt"
#define STREAM_DEMO_PATH "ms0:/seplugins/pspotify_bg/stream-demo.txt"
#define STREAM_LIVE_PATH "ms0:/seplugins/pspotify_bg/stream-live.txt"
#define STREAM_DEMO_WAV1 "ms0:/seplugins/pspotify_bg/music01.wav"
#define STREAM_DEMO_WAV0 "ms0:/seplugins/pspotify_bg/music.wav"
#define HTTP_HOST "one.one.one.one"
#define HTTP_IPV4 0x01010101u /* 1.1.1.1, Cloudflare-owned public endpoint */
#define HTTP_SOCKET_TIMEOUT_US 3000000u
#define HTTP_CONNECT_DEADLINE_US 5000000u
#define HTTP_IO_DEADLINE_US 5000000u
#define HTTP_POLL_SLICE_MS 100
#define PROFILE_TIMEOUT_STEPS 150
#define WAIT_STEP_US 100000
#define NET_PREFLIGHT_LIFETIME_US 45000000u
static unsigned int preflight_started_us;
static int live_connected;

static int preflight_expired(void)
{
    /* Live audio lasts until its sender stops, the opt-in is disabled,
     * or the GAME unloads. Retain 45s cap during initial Wi-Fi setup. */
    if (live_connected) return 0;
    return (unsigned int)(sceKernelGetSystemTimeLow() - preflight_started_us) >=
           NET_PREFLIGHT_LIFETIME_US;
}
#define NET_ALREADY_LOADED ((int)0x80110801u)
#define NET_ALREADY_INITIALIZED ((int)0x80410201u)

static volatile int stop_requested;
static SceUID worker_id = -1;
static int own_common, own_inet_module, own_net, own_inet, own_resolver, own_apctl;
static int own_connection;
static BgStreamRing *stream_ring;
static int16_t stream_pcm[BG_FRAMES * 2] __attribute__((aligned(64)));

static void log_text(const char *text)
{
    SceUID fd = sceIoOpen(LOG_PATH, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd < 0) return;
    sceIoWrite(fd, text, (int)strlen(text));
    sceIoWrite(fd, "\n", 1);
    sceIoClose(fd);
}

static void log_error(const char *prefix, int code)
{
    static const char digits[] = "0123456789ABCDEF";
    char buffer[96];
    int i = 0;
    while (prefix[i] && i < 65) { buffer[i] = prefix[i]; ++i; }
    buffer[i++] = ' ';
    buffer[i++] = '0'; buffer[i++] = 'x';
    for (int shift = 28; shift >= 0; shift -= 4)
        buffer[i++] = digits[((unsigned int)code >> shift) & 15u];
    buffer[i] = '\0';
    log_text(buffer);
}

static int flag_on(const char *path)
{
    char ch = 0;
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    int n = sceIoRead(fd, &ch, 1);
    sceIoClose(fd);
    return n == 1 && ch == '1';
}

static int enabled(void) { return flag_on(ENABLE_PATH); }

#ifdef PSPOTIFY_BG_NATIVE
/* BG-19: track unexpected memory loss across successive WLAN setup calls.
 * Log-only and native-only: no memory allocation, timing, or ownership changes.
 * Never write credentials to the diagnostic log. */
static void bg19_memory_stage(const char *stage)
{
    if (!flag_on(STREAM_NATIVE_PATH)) return;
    log_text(stage);
    log_error("BG19MEM: total USER free",
              (int)sceKernelTotalFreeMemSize());
    log_error("BG19MEM: largest USER block",
              (int)sceKernelMaxFreeMemSize());
}
#endif

/* This companion is the only owner of anything it successfully creates.
 * Inherited/previously initialized services are never terminated. */
static int initialize_network(void)
{
#ifdef PSPOTIFY_BG_NATIVE
    /* BG-19 hardware #4: native PRX now loads/starts successfully, but
     * PSP_NET_MODULE_COMMON returns 0x800208D9 inside a running GAME.
     * Record the two USER RAM metrics before allocating any network PRX.
     * The code previously logged memory only after Wi-Fi connection, so
     * it never reached that diagnostic. Do not infer error semantics
     * from a single undocumented firmware code. No credentials logged. */
    if (flag_on(STREAM_NATIVE_PATH)) {
        log_error("BG19: USER free bytes before COMMON",
                  (int)sceKernelTotalFreeMemSize());
        log_error("BG19: USER largest free block before COMMON",
                  (int)sceKernelMaxFreeMemSize());
    }
#endif
    int ret = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
    if (ret == 0) own_common = 1;
    else if (ret != NET_ALREADY_LOADED) { log_error("BGNET: common load failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after utility COMMON");
#endif

    ret = sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
    if (ret == 0) own_inet_module = 1;
    else if (ret != NET_ALREADY_LOADED) { log_error("BGNET: inet module load failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after utility INET");
#endif

    ret = sceNetInit(0x20000, 0x20, 0x1000, 0x20, 0x1000);
    if (ret == 0) own_net = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: net init failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after sceNetInit");
#endif

    ret = sceNetInetInit();
    if (ret == 0) own_inet = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: inet init failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after sceNetInetInit");
#endif

    ret = sceNetResolverInit();
    if (ret == 0) own_resolver = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: resolver init failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after sceNetResolverInit");
#endif

    ret = sceNetApctlInit(0x1800, 0x30);
    if (ret == 0) own_apctl = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: apctl init failed", ret); return -1; }
#ifdef PSPOTIFY_BG_NATIVE
    bg19_memory_stage("BG19MEM: after sceNetApctlInit");
#endif

    log_text("BGNET: user-mode network services initialized");
    return 0;
}

static int log_cleanup_result(const char *name, int ret)
{
    if (ret < 0) {
        log_error(name, ret);
        return 1;
    }
    return 0;
}

static int cleanup_network(void)
{
    int failures = 0;
    /* Do not disconnect an existing connection owned by the game.
     * Preserve the BG-14I resource ownership rules and teardown order. */
    if (own_connection) {
        failures += log_cleanup_result("BGNET: disconnect failed",
                                       sceNetApctlDisconnect());
        own_connection = 0;
    }
    if (own_apctl) {
        failures += log_cleanup_result("BGNET: apctl term failed",
                                       sceNetApctlTerm());
        own_apctl = 0;
    }
    if (own_resolver) {
        failures += log_cleanup_result("BGNET: resolver term failed",
                                       sceNetResolverTerm());
        own_resolver = 0;
    }
    if (own_inet) {
        failures += log_cleanup_result("BGNET: inet term failed",
                                       sceNetInetTerm());
        own_inet = 0;
    }
    if (own_net) {
        failures += log_cleanup_result("BGNET: net term failed",
                                       sceNetTerm());
        own_net = 0;
    }
    if (own_inet_module) {
        failures += log_cleanup_result("BGNET: inet module unload failed",
                     sceUtilityUnloadNetModule(PSP_NET_MODULE_INET));
        own_inet_module = 0;
    }
    if (own_common) {
        failures += log_cleanup_result("BGNET: common module unload failed",
                     sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON));
        own_common = 0;
    }
    return failures;
}

/* The saved profile number alone does not identify the current SSID.
 * Read live APCTL information only after GOT_IP. Never log keys or BSSID.
 * SSIDs may contain non-ASCII bytes; preserve those and replace control
 * characters so arbitrary AP names cannot forge log lines. */
static void log_apctl_value(const char *label, int info_code)
{
    SceNetApctlInfo info;
    memset(&info, 0, sizeof(info));
    int rc = sceNetApctlGetInfo(info_code, &info);
    if (rc < 0) {
        log_error("BGNET: APCTL address info read failed", rc);
        return;
    }

    const char *value = NULL;
    if (info_code == PSP_NET_APCTL_INFO_IP) value = info.ip;
    else if (info_code == PSP_NET_APCTL_INFO_GATEWAY) value = info.gateway;
    else if (info_code == PSP_NET_APCTL_INFO_PRIMDNS) value = info.primaryDns;
    if (!value) return;

    char line[96];
    unsigned int pos = 0;
    while (label[pos] && pos < sizeof(line) - 1) {
        line[pos] = label[pos];
        ++pos;
    }
    /* The firmware-defined address fields are each 16 bytes. */
    for (unsigned int i = 0; i < 16 && pos < sizeof(line) - 1; ++i) {
        unsigned char byte = (unsigned char)value[i];
        if (byte == 0) break;
        line[pos++] = (byte >= 32 && byte <= 126) ? (char)byte : '_';
    }
    line[pos] = '\0';
    log_text(line);
}

static void log_connected_network(int profile)
{
    if (profile > 0)
        log_error("BGNET: connected saved profile", profile);
    else
        log_text("BGNET: using pre-existing APCTL connection");

    SceNetApctlInfo info;
    memset(&info, 0, sizeof(info));
    int rc = sceNetApctlGetInfo(PSP_NET_APCTL_INFO_SSID_LENGTH, &info);
    unsigned int ssid_length = 32;
    if (rc == 0 && info.ssidLength > 0 && info.ssidLength <= 32)
        ssid_length = info.ssidLength;

    memset(&info, 0, sizeof(info));
    rc = sceNetApctlGetInfo(PSP_NET_APCTL_INFO_SSID, &info);
    if (rc < 0) {
        log_error("BGNET: APCTL SSID read failed", rc);
    } else {
        char line[64] = "BGNET: connected SSID ";
        unsigned int pos = (unsigned int)strlen(line);
        for (unsigned int i = 0; i < ssid_length && pos < sizeof(line) - 1; ++i) {
            unsigned char byte = info.ssid[i];
            if (byte == 0) break;
            line[pos++] = (byte >= 32 && byte != 127) ? (char)byte : '_';
        }
        line[pos] = '\0';
        log_text(line);
    }
    log_apctl_value("BGNET: assigned IP ", PSP_NET_APCTL_INFO_IP);
    log_apctl_value("BGNET: gateway ", PSP_NET_APCTL_INFO_GATEWAY);
    log_apctl_value("BGNET: primary DNS ", PSP_NET_APCTL_INFO_PRIMDNS);
}

static int connect_saved_profile(void)
{
    int state = 0;
    int state_ret = sceNetApctlGetState(&state);
    if (state_ret < 0) {
        log_error("BGNET: initial APCTL state read failed", state_ret);
        return -1;
    }
    if (state == PSP_NET_APCTL_STATE_GOT_IP) {
        log_text("BGNET: pre-existing connection GOT_IP; no new connection requested");
        log_connected_network(0);
        return 0;
    }
    /* Do not take over a game's connection currently in progress. */
    if (state != PSP_NET_APCTL_STATE_DISCONNECTED) {
        log_error("BGNET: APCTL already busy; no connect attempted, state", state);
        return -1;
    }
    if (!sceWlanGetSwitchState()) {
        log_text("BGNET: WLAN switch OFF");
        return -1;
    }

    int found = 0;
    for (int profile = 1; profile <= 10 && !stop_requested && !preflight_expired(); ++profile) {
        if (sceUtilityCheckNetParam(profile) != 0) continue;
        ++found;
        log_error("BGNET: trying saved profile", profile);
#ifdef PSPOTIFY_BG_NATIVE
        bg19_memory_stage("BG19MEM: before profile connect");
#endif
        int ret = sceNetApctlConnect(profile);
        if (ret < 0) {
            log_error("BGNET: profile connect request failed", ret);
            continue;
        }
        /* The connection request is asynchronous; GOT_IP is success. */
        own_connection = 1;
        for (int i = 0; i < PROFILE_TIMEOUT_STEPS && !stop_requested && !preflight_expired(); ++i) {
            state = 0;
            ret = sceNetApctlGetState(&state);
            if (ret < 0) {
                log_error("BGNET: profile state read failed", ret);
                break;
            }
            if (state == PSP_NET_APCTL_STATE_GOT_IP) {
                log_text("BGNET: profile connected and GOT_IP");
                log_connected_network(profile);
#ifdef PSPOTIFY_BG_NATIVE
                bg19_memory_stage("BG19MEM: after profile GOT_IP");
#endif
                return 0;
            }
            sceKernelDelayThread(WAIT_STEP_US);
        }
        int disconnect_ret = sceNetApctlDisconnect();
        if (disconnect_ret < 0)
            log_error("BGNET: profile disconnect error", disconnect_ret);
        own_connection = 0;
        log_text("BGNET: profile timed out or failed; trying next");
#ifdef PSPOTIFY_BG_NATIVE
        bg19_memory_stage("BG19MEM: after profile timeout");
#endif
        sceKernelDelayThread(250000);
    }
    if (!found) log_text("BGNET: no saved infrastructure profiles");
    else log_text("BGNET: no profile acquired GOT_IP");
    return -1;
}

/* BG-15B: one opt-in DNS-free HTTP transport diagnostic.
 * No credentials, audio stream or response body is ever stored.
 * All connect/send/recv readiness waits are polled in short slices; no
 * network operation should enter a synchronous, indefinitely blocked
 * connect() state while the GAME is running. */
static int http_wait_ready(int sock, short event, unsigned int started_us,
                           unsigned int budget_us)
{
    while (!stop_requested && !preflight_expired()) {
        unsigned int elapsed =
            (unsigned int)(sceKernelGetSystemTimeLow() - started_us);
        if (elapsed >= budget_us) return 0;

        unsigned int remaining_ms = (budget_us - elapsed + 999u) / 1000u;
        int slice_ms = remaining_ms < HTTP_POLL_SLICE_MS
                       ? (int)remaining_ms : HTTP_POLL_SLICE_MS;
        if (slice_ms < 1) slice_ms = 1;

        SceNetInetPollfd pfd;
        memset(&pfd, 0, sizeof(pfd));
        pfd.fd = sock;
        pfd.events = event | SCE_NET_INET_POLLERR |
                     SCE_NET_INET_POLLHUP | SCE_NET_INET_POLLNVAL;
        int rc = sceNetInetPoll(&pfd, 1, slice_ms);
        if (rc < 0) {
            log_error("BGHTTP: poll failed errno", sceNetInetGetErrno());
            return -1;
        }
        if (rc == 0) continue;
        /* Data can remain readable even when the peer has closed. */
        if (pfd.revents & event) return 1;
        if (pfd.revents & (SCE_NET_INET_POLLERR |
                            SCE_NET_INET_POLLHUP |
                            SCE_NET_INET_POLLNVAL)) {
            log_error("BGHTTP: poll error events", pfd.revents);
            return -1;
        }
    }
    return 0;
}

static void http_reachability_probe(void)
{
    if (!flag_on(HTTP_PROBE_PATH)) {
        log_text("BGHTTP: probe OFF (http-probe.txt != 1)");
        return;
    }
    if (stop_requested || preflight_expired()) {
        log_text("BGHTTP: skipped; network lifetime exhausted");
        return;
    }

    log_text("BGHTTP: BG-15B direct-IP probe 1.1.1.1:80; DNS skipped");
    int sock = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error("BGHTTP: socket failed errno", sceNetInetGetErrno());
        return;
    }

    int rc;
    unsigned int one = 1;
    rc = sceNetInetSetsockopt(sock, SOL_SOCKET, SO_NONBLOCK,
                             &one, sizeof(one));
    if (rc < 0) {
        log_error("BGHTTP: nonblocking enable failed errno", sceNetInetGetErrno());
        goto done;
    }
    log_text("BGHTTP: socket nonblocking enabled");

    /* PSP native SO_*TIMEO values are 4-byte microsecond counters.
     * These are defense in depth; our actual deadlines use poll(). */
    unsigned int timeout = HTTP_SOCKET_TIMEOUT_US;
    rc = sceNetInetSetsockopt(sock, SOL_SOCKET, SO_SNDTIMEO,
                             &timeout, sizeof(timeout));
    if (rc < 0) {
        log_error("BGHTTP: send timeout setup failed errno", sceNetInetGetErrno());
        goto done;
    }
    rc = sceNetInetSetsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                             &timeout, sizeof(timeout));
    if (rc < 0) {
        log_error("BGHTTP: recv timeout setup failed errno", sceNetInetGetErrno());
        goto done;
    }

    struct sockaddr_in remote;
    memset(&remote, 0, sizeof(remote));
    remote.sin_len = sizeof(remote);
    remote.sin_family = AF_INET;
    remote.sin_port = htons(80);
    /* The four octets of 1.1.1.1 are identical in either byte order. */
    remote.sin_addr.s_addr = htonl(HTTP_IPV4);

    log_text("BGHTTP: TCP connect starting (nonblocking)");
    unsigned int phase_started = sceKernelGetSystemTimeLow();
    rc = sceNetInetConnect(sock, (const struct sockaddr *)&remote,
                           sizeof(remote));
    if (rc < 0) {
        log_error("BGHTTP: initial connect errno", sceNetInetGetErrno());
        int ready = http_wait_ready(sock, SCE_NET_INET_POLLOUT,
                                    phase_started, HTTP_CONNECT_DEADLINE_US);
        if (ready != 1) {
            log_text(ready == 0 ? "BGHTTP: connect deadline/cancel"
                                : "BGHTTP: connect poll error");
            goto done;
        }
        int soerr = 0;
        socklen_t soerr_len = sizeof(soerr);
        rc = sceNetInetGetsockopt(sock, SOL_SOCKET, SO_ERROR,
                                  &soerr, &soerr_len);
        if (rc < 0) {
            log_error("BGHTTP: SO_ERROR query failed errno", sceNetInetGetErrno());
            goto done;
        }
        if (soerr_len != sizeof(soerr) || soerr != 0) {
            log_error("BGHTTP: TCP connect SO_ERROR", soerr);
            goto done;
        }
    }
    log_text("BGHTTP: TCP connected port 80");

    if (stop_requested || preflight_expired()) {
        log_text("BGHTTP: request skipped; lifetime exhausted");
        goto done;
    }

    static const char request[] =
        "GET / HTTP/1.0\r\n"
        "Host: " HTTP_HOST "\r\n"
        "User-Agent: PSPotify-ME-Network-Probe/1.0\r\n"
        "Connection: close\r\n\r\n";

    phase_started = sceKernelGetSystemTimeLow();
    int req_len = (int)sizeof(request) - 1;
    int sent = 0;
    while (sent < req_len && !stop_requested && !preflight_expired()) {
        int ready = http_wait_ready(sock, SCE_NET_INET_POLLOUT,
                                    phase_started, HTTP_IO_DEADLINE_US);
        if (ready != 1) {
            log_text(ready == 0 ? "BGHTTP: send deadline/cancel"
                                : "BGHTTP: send poll error");
            goto done;
        }
        int n = (int)sceNetInetSend(sock, request + sent, req_len - sent, 0);
        if (n > 0) {
            sent += n;
        } else if (n == 0) {
            log_text("BGHTTP: send returned zero");
            goto done;
        } else {
            /* Nonblocking send can race poll and yield would-block.
             * Retry only while the shared phase deadline remains. */
            sceKernelDelayThread(10000);
        }
    }
    if (sent != req_len) {
        log_text("BGHTTP: request canceled");
        goto done;
    }
    log_text("BGHTTP: request sent; awaiting status line");

    char reply[128];
    int used = 0, last_recv_errno = 0, line_complete = 0;
    phase_started = sceKernelGetSystemTimeLow();
    while (used < (int)sizeof(reply) - 1 &&
           !stop_requested && !preflight_expired()) {
        int ready = http_wait_ready(sock, SCE_NET_INET_POLLIN,
                                    phase_started, HTTP_IO_DEADLINE_US);
        if (ready != 1) {
            log_text(ready == 0 ? "BGHTTP: receive deadline/cancel"
                                : "BGHTTP: receive poll error");
            break;
        }
        int n = (int)sceNetInetRecv(sock, reply + used,
                                   sizeof(reply) - 1 - used, 0);
        if (n > 0) {
            used += n;
            reply[used] = '\0';
            if (strstr(reply, "\r\n") != NULL) {
                line_complete = 1;
                break;
            }
        } else if (n == 0) {
            log_text("BGHTTP: peer closed before complete status line");
            break;
        } else {
            last_recv_errno = sceNetInetGetErrno();
            sceKernelDelayThread(10000);
        }
    }

    if (line_complete && used >= 12 &&
        !memcmp(reply, "HTTP/1.", 7) &&
        reply[8] == ' ' && reply[9] >= '1' && reply[9] <= '5' &&
        reply[10] >= '0' && reply[10] <= '9' &&
        reply[11] >= '0' && reply[11] <= '9') {
        int status = (reply[9] - '0') * 100 +
                     (reply[10] - '0') * 10 + (reply[11] - '0');
        log_error("BGHTTP: HTTP response status", status);
        log_text("BGHTTP: HTTP response received; reachability verified");
    } else {
        if (last_recv_errno)
            log_error("BGHTTP: last receive errno", last_recv_errno);
        log_error("BGHTTP: no complete HTTP status line; bytes", used);
    }

done:
    rc = sceNetInetClose(sock);
    if (rc < 0)
        log_error("BGHTTP: socket close failed errno", sceNetInetGetErrno());
    log_text("BGHTTP: probe finished");
}

/* A real audio-producing pipeline verification, not Spotify or a
 * generic HTTP reachability test. A user companion reads a known-good
 * local PCM WAV and transfers its frames to the GAME audio channel via
 * the cross-module ring. Deliberately opt-in, never starts Wi-Fi. */
static void stream_demo_from_wav(void)
{
    if (!stream_ring || !flag_on(STREAM_DEMO_PATH)) return;
    BgWav wav;
    SceUID fd = bg_pcm_open(STREAM_DEMO_WAV1, &wav);
    if (fd < 0) fd = bg_pcm_open(STREAM_DEMO_WAV0, &wav);
    if (fd < 0) {
        log_text("BGSTREAM: no valid PCM16/44100 WAV demo source");
        bg_stream_ring_end(stream_ring);
        return;
    }
    log_text("BGSTREAM: USER WAV producer started (no WLAN or Spotify)");
    unsigned int started = sceKernelGetSystemTimeLow();
    unsigned int pushed = 0;
    while (!stop_requested && !preflight_expired() &&
           (unsigned int)(sceKernelGetSystemTimeLow() - started) < 30000000u) {
        int frames = bg_pcm_read(fd, &wav, stream_pcm, &stop_requested);
        if (frames <= 0) break;
        int sent = 0;
        while (sent < frames && !stop_requested && !preflight_expired()) {
            unsigned int n = bg_stream_ring_push(
                stream_ring, stream_pcm + sent * 2, (unsigned int)(frames - sent));
            if (n == 0) {
                sceKernelDelayThread(10000);
                continue;
            }
            sent += (int)n;
            pushed += n;
        }
        if (sent < frames) break;
    }
    bg_pcm_close(fd);
    bg_stream_ring_end(stream_ring);
    log_error("BGSTREAM: PCM frames delivered to GAME ring", (int)pushed);
    log_text("BGSTREAM: USER producer finished; EOS signaled");
}

static int network_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    preflight_started_us = sceKernelGetSystemTimeLow();
    log_error("BGNET: session start t_us", (int)preflight_started_us);
    log_text("BGNET: user-mode network companion started");
    int want_live = stream_ring && flag_on(STREAM_LIVE_PATH);
    int want_demo = stream_ring && flag_on(STREAM_DEMO_PATH);
#ifdef PSPOTIFY_BG_NATIVE
    int want_native = stream_ring && flag_on(STREAM_NATIVE_PATH);
    if (flag_on(STREAM_NATIVE_PATH) && !stream_ring) {
        log_text("BG19: native Spotify requires an attached GAME PCM ring");
        return 0;
    }
    if (want_native && (want_live || want_demo)) {
        log_text("BG19: native/live/demo modes conflict; refusing launch");
        return 0;
    }
#endif
    if (!stream_ring && flag_on(STREAM_LIVE_PATH)) {
        log_text("BGSPOTIFY: LIVE requested without GAME ring; refusing start");
        return 0;
    }
    if (want_live && want_demo) {
        log_text("BGSPOTIFY: both live/demo flags ON; refusing ambiguous source");
        return 0;
    }
    if (want_demo) {
        stream_demo_from_wav();
        log_text("BGSTREAM: demo completed; network services not initialized");
        return 0;
    }
#ifdef PSPOTIFY_BG_NATIVE
    log_text(want_native ? "BG19: native PSP Spotify mode, no Windows sender"
                         : want_live ? "BGSPOTIFY: live Spotify desktop PCM mode"
                                     : "BGNET: autonomous 45s preflight enabled");
#else
    log_text(want_live ? "BGSPOTIFY: live Spotify desktop PCM mode"
                       : "BGNET: autonomous 45s network preflight enabled");
#endif
    if (initialize_network() == 0 && !stop_requested) {
        if (connect_saved_profile() == 0 && !stop_requested) {
#ifdef PSPOTIFY_BG_NATIVE
            if (want_native) {
                live_connected = 1;
                log_text("BG19: saved Wi-Fi connected; native Spotify session starting");
                bg19_memory_stage("BG19MEM: entering native Spotify runner");
                bg_native_run(stream_ring, &stop_requested, log_text, log_error);
                live_connected = 0;
            } else
#endif
            if (want_live) {
                live_connected = 1;
                log_text("BGSPOTIFY: Wi-Fi GOT_IP; starting Spotify PCM receiver");
                bg_live_udp_receive(stream_ring, &stop_requested, log_text, log_error);
                live_connected = 0;
            } else {
                log_text("BGNET: connectivity preflight finished (no Spotify traffic)");
                http_reachability_probe();
                /* User-mode worker owns lifecycle; never depend on GAME
                 * kernel thread stop/unload for releasing network resources. */
                while (!stop_requested && !preflight_expired())
                    sceKernelDelayThread(100000);
            }
        }
    }
#ifdef PSPOTIFY_BG_NATIVE
    if (want_native)
        log_text("BG19: native Spotify worker ended; owned network cleanup");
    else
#endif
    if (want_live)
        log_text("BGSPOTIFY: live receiver exited; releasing owned network services");
    else if (preflight_expired())
        log_text("BGNET: 45s lifetime reached; autonomous cleanup");
    else if (stop_requested)
        log_text("BGNET: external stop requested; cleanup");
    else
        log_text("BGNET: preflight failed or ended; cleanup");
    int cleanup_failures = cleanup_network();
    log_error("BGNET: cleanup sequence completed; errors", cleanup_failures);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    if (!enabled()) return 0;
    stream_ring = NULL;
    /* sceKernelStartModule copies args from GAME before this function.
     * Validate descriptor and user-memory range before dereferencing. */
    if (argp && args >= (SceSize)sizeof(BgStreamLaunch)) {
        BgStreamLaunch launch;
        memcpy(&launch, argp, sizeof(launch));
        const uint32_t start = launch.ring_addr;
        const uint32_t end = 0x0C000000u; /* top of PSP-3000 USER RAM */
        if (launch.magic == BG_STREAM_LAUNCH_MAGIC &&
            launch.version == BG_STREAM_RING_VERSION &&
            launch.ring_bytes == sizeof(BgStreamRing) &&
            start >= 0x08800000u && start <= end &&
            launch.ring_bytes <= end - start &&
            (start & 3u) == 0u) {
            BgStreamRing *candidate = (BgStreamRing *)(uintptr_t)start;
            if (bg_stream_ring_valid(candidate)) {
                stream_ring = candidate;
                log_text("BGSTREAM: shared GAME PCM ring attached");
            }
        }
        if (!stream_ring)
            log_text("BGSTREAM: invalid USER PCM descriptor; stream disabled");
    }
    stop_requested = 0;
    live_connected = 0;
    worker_id = sceKernelCreateThread("pspotify_bg_net", network_thread,
                                      0x32, 0x10000, PSP_THREAD_ATTR_USER, NULL);
    if (worker_id < 0) {
        log_error("BGNET: create user worker failed", worker_id);
        return 0;
    }
    if (sceKernelStartThread(worker_id, 0, NULL) < 0) {
        sceKernelDeleteThread(worker_id);
        worker_id = -1;
    }
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args; (void)argp;
    stop_requested = 1;
    if (worker_id >= 0) {
        SceUInt timeout = 3000000;
        if (sceKernelWaitThreadEnd(worker_id, &timeout) == 0) {
            sceKernelDeleteThread(worker_id);
        } else {
            /* Never force-kill a thread during network-module teardown. */
            log_text("BGNET: shutdown wait timed out; worker remains active");
            return -1;
        }
        worker_id = -1;
    }
    return 0;
}
