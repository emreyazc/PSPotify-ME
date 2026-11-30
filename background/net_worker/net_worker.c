/* BG-15: explicitly armed HTTP reachability probe from a manual-only
 * user-mode network worker. No Spotify credentials, TLS or GAME hooks.
 */
#include <pspkernel.h>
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

PSP_MODULE_INFO("PSPotify BG Network", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);

#define LOG_PATH "ms0:/seplugins/pspotify_bg/net-worker.log"
#define ENABLE_PATH "ms0:/seplugins/pspotify_bg/net-worker-enable.txt"
#define HTTP_PROBE_PATH "ms0:/seplugins/pspotify_bg/http-probe.txt"
#define HTTP_HOST "example.com"
#define HTTP_DNS_TIMEOUT 2
#define HTTP_SOCKET_TIMEOUT_SECONDS 3
#define PROFILE_TIMEOUT_STEPS 150
#define WAIT_STEP_US 100000
#define NET_PREFLIGHT_LIFETIME_US 45000000u
static unsigned int preflight_started_us;

static int preflight_expired(void)
{
    return (unsigned int)(sceKernelGetSystemTimeLow() - preflight_started_us) >=
           NET_PREFLIGHT_LIFETIME_US;
}
#define NET_ALREADY_LOADED ((int)0x80110801u)
#define NET_ALREADY_INITIALIZED ((int)0x80410201u)

static volatile int stop_requested;
static SceUID worker_id = -1;
static int own_common, own_inet_module, own_net, own_inet, own_resolver, own_apctl;
static int own_connection;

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

/* This companion is the only owner of anything it successfully creates.
 * Inherited/previously initialized services are never terminated. */
static int initialize_network(void)
{
    int ret = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
    if (ret == 0) own_common = 1;
    else if (ret != NET_ALREADY_LOADED) { log_error("BGNET: common load failed", ret); return -1; }

    ret = sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
    if (ret == 0) own_inet_module = 1;
    else if (ret != NET_ALREADY_LOADED) { log_error("BGNET: inet module load failed", ret); return -1; }

    ret = sceNetInit(0x20000, 0x20, 0x1000, 0x20, 0x1000);
    if (ret == 0) own_net = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: net init failed", ret); return -1; }

    ret = sceNetInetInit();
    if (ret == 0) own_inet = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: inet init failed", ret); return -1; }

    ret = sceNetResolverInit();
    if (ret == 0) own_resolver = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: resolver init failed", ret); return -1; }

    ret = sceNetApctlInit(0x1800, 0x30);
    if (ret == 0) own_apctl = 1;
    else if (ret != NET_ALREADY_INITIALIZED) { log_error("BGNET: apctl init failed", ret); return -1; }

    log_text("BGNET: user-mode network services initialized");
    return 0;
}

static void cleanup_network(void)
{
    /* Do not disconnect an existing connection owned by the game. */
    if (own_connection) {
        sceNetApctlDisconnect();
        own_connection = 0;
    }
    if (own_apctl) { sceNetApctlTerm(); own_apctl = 0; }
    if (own_resolver) { sceNetResolverTerm(); own_resolver = 0; }
    if (own_inet) { sceNetInetTerm(); own_inet = 0; }
    if (own_net) { sceNetTerm(); own_net = 0; }
    if (own_inet_module) {
        sceUtilityUnloadNetModule(PSP_NET_MODULE_INET);
        own_inet_module = 0;
    }
    if (own_common) {
        sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON);
        own_common = 0;
    }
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
                return 0;
            }
            sceKernelDelayThread(WAIT_STEP_US);
        }
        int disconnect_ret = sceNetApctlDisconnect();
        if (disconnect_ret < 0)
            log_error("BGNET: profile disconnect error", disconnect_ret);
        own_connection = 0;
        log_text("BGNET: profile timed out or failed; trying next");
        sceKernelDelayThread(250000);
    }
    if (!found) log_text("BGNET: no saved infrastructure profiles");
    else log_text("BGNET: no profile acquired GOT_IP");
    return -1;
}

/* One tiny, opt-in, unencrypted HTTP/1.0 diagnostic.
 * No streaming, no redirects, no payload persistence, no user secrets.
 * DNS and socket waits are deliberately bounded. */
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

    log_text("BGHTTP: probe armed; resolving example.com");
    int rid = -1;
    char resolver_buffer[1024];
    struct in_addr resolved;
    memset(&resolved, 0, sizeof(resolved));
    int rc = sceNetResolverCreate(&rid, resolver_buffer, sizeof(resolver_buffer));
    if (rc < 0) {
        log_error("BGHTTP: resolver create failed", rc);
        return;
    }
    rc = sceNetResolverStartNtoA(rid, HTTP_HOST, &resolved, HTTP_DNS_TIMEOUT, 1);
    sceNetResolverDelete(rid);
    if (rc < 0) {
        log_error("BGHTTP: DNS lookup failed", rc);
        return;
    }
    log_text("BGHTTP: DNS resolved");

    if (stop_requested || preflight_expired()) {
        log_text("BGHTTP: skipped after DNS; lifetime exhausted");
        return;
    }

    int sock = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error("BGHTTP: socket failed", sock);
        return;
    }

    SceNetInetTimeval timeout = { HTTP_SOCKET_TIMEOUT_SECONDS, 0 };
    rc = sceNetInetSetsockopt(sock, SOL_SOCKET, SO_SNDTIMEO,
                             &timeout, sizeof(timeout));
    if (rc < 0) {
        log_error("BGHTTP: send timeout setup failed errno", sceNetInetGetErrno());
        sceNetInetClose(sock);
        return;
    }
    rc = sceNetInetSetsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                             &timeout, sizeof(timeout));
    if (rc < 0) {
        log_error("BGHTTP: recv timeout setup failed errno", sceNetInetGetErrno());
        sceNetInetClose(sock);
        return;
    }

    struct sockaddr_in remote;
    memset(&remote, 0, sizeof(remote));
    remote.sin_family = AF_INET;
    remote.sin_port = htons(80);
    remote.sin_addr = resolved;
    rc = sceNetInetConnect(sock, (const struct sockaddr *)&remote, sizeof(remote));
    if (rc < 0) {
        log_error("BGHTTP: TCP connect failed errno", sceNetInetGetErrno());
        sceNetInetClose(sock);
        return;
    }
    log_text("BGHTTP: TCP connected port 80");

    if (stop_requested || preflight_expired()) {
        log_text("BGHTTP: skipped request; lifetime exhausted");
        sceNetInetClose(sock);
        return;
    }
    static const char request[] =
        "GET / HTTP/1.0\\r\\n"
        "Host: example.com\\r\\n"
        "User-Agent: PSPotify-ME-Network-Probe/1.0\\r\\n"
        "Connection: close\\r\\n\\r\\n";
    const int req_len = (int)(sizeof(request) - 1);
    int sent = 0;
    while (sent < req_len && !stop_requested && !preflight_expired()) {
        int n = (int)sceNetInetSend(sock, request + sent, req_len - sent, 0);
        if (n <= 0) {
            log_error("BGHTTP: send failed errno", sceNetInetGetErrno());
            sceNetInetClose(sock);
            return;
        }
        sent += n;
    }
    if (sent != req_len) {
        log_text("BGHTTP: request canceled");
        sceNetInetClose(sock);
        return;
    }

    char reply[128];
    int received = (int)sceNetInetRecv(sock, reply, sizeof(reply) - 1, 0);
    if (received <= 0) {
        log_error("BGHTTP: receive failed errno", sceNetInetGetErrno());
        sceNetInetClose(sock);
        return;
    }
    reply[received] = '\\0';
    /* Only status-line code is logged, never server response body. */
    if (received >= 12 && !memcmp(reply, "HTTP/1.", 7) &&
        reply[8] == ' ' && reply[9] >= '1' && reply[9] <= '5' &&
        reply[10] >= '0' && reply[10] <= '9' &&
        reply[11] >= '0' && reply[11] <= '9') {
        int status = (reply[9]-'0') * 100 +
                     (reply[10]-'0') * 10 + (reply[11]-'0');
        log_error("BGHTTP: HTTP response status", status);
        log_text("BGHTTP: HTTP response received; reachability verified");
    } else {
        log_text("BGHTTP: received bytes but no complete HTTP status line");
    }
    sceNetInetClose(sock);
}

static int network_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    preflight_started_us = sceKernelGetSystemTimeLow();
    log_text("BGNET: user-mode network companion started");
    log_text("BGNET: autonomous 45s network preflight enabled");
    if (initialize_network() == 0 && !stop_requested) {
        if (connect_saved_profile() == 0 && !stop_requested) {
            log_text("BGNET: connectivity preflight finished (no Spotify traffic)");
            http_reachability_probe();
            /* User-mode worker owns lifecycle; never depend on GAME
             * kernel thread stop/unload for releasing network resources. */
            while (!stop_requested && !preflight_expired())
                sceKernelDelayThread(100000);
        }
    }
    if (preflight_expired())
        log_text("BGNET: 45s lifetime reached; autonomous cleanup");
    else if (stop_requested)
        log_text("BGNET: external stop requested; cleanup");
    else
        log_text("BGNET: preflight failed or ended; cleanup");
    cleanup_network();
    log_text("BGNET: companion stopped and owned resources released");
    return 0;
}

int module_start(SceSize args, void *argp)
{
    (void)args; (void)argp;
    if (!enabled()) return 0;
    stop_requested = 0;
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
