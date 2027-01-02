#include "platform/ps2/net_ps2.h"

#ifdef PLATFORM_PS2

#include <cstdio>
#include <cstring>

#include <kernel.h>
#include <delaythread.h>
#include <loadfile.h>
#include <sifrpc.h>
#include "platform/time.h"
extern "C" {
#include <netman.h>
#include <ps2ip.h>
}
#include <sys/socket.h>

extern "C" {
extern unsigned char netman_irx[];
extern unsigned int  size_netman_irx;
extern unsigned char smap_irx[];
extern unsigned int  size_smap_irx;
}

namespace {

bool g_netReady = false;
// Init stages, set only on success so a failed attempt (no cable, DHCP
// timeout, ...) can be retried by a later connect instead of failing
// for the rest of the process lifetime. Module loads are not repeated
// once they succeeded; ps2ipInit is not repeated once it succeeded.
bool g_netmanModuleLoaded = false;
bool g_smapModuleLoaded = false;
bool g_netmanReady = false;
bool g_ps2ipReady = false;
unsigned long long g_lastAttemptUs = 0;
constexpr unsigned long long kRetryGapUs = 5000000ULL;  // 5s between attempts

static int ethGetNetIFLinkStatus(void) {
    return (NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0)
            == NETMAN_NETIF_ETH_LINK_STATE_UP) ? 1 : 0;
}


static bool waitLinkUp(int timeout_ms) {
    for (int elapsed = 0; elapsed < timeout_ms; elapsed += 250) {
        if (ethGetNetIFLinkStatus()) return true;
        DelayThread(250 * 1000);
    }
    return ethGetNetIFLinkStatus() != 0;
}

static bool applyDhcp(int timeout_ms) {
    t_ip_info ip_info;
    std::memset(&ip_info, 0, sizeof(ip_info));
    // "sm0" is the SMAP interface name in ps2ip.
    if (ps2ip_getconfig(const_cast<char*>("sm0"), &ip_info) < 0) {
        return false;
    }
    ip_info.dhcp_enabled = 1;
    if (ps2ip_setconfig(&ip_info) < 0) {
        return false;
    }
    // Wait for a non-zero IP.
    for (int elapsed = 0; elapsed < timeout_ms; elapsed += 250) {
        t_ip_info cur;
        std::memset(&cur, 0, sizeof(cur));
        if (ps2ip_getconfig(const_cast<char*>("sm0"), &cur) >= 0) {
            const struct ip4_addr* ip = reinterpret_cast<const struct ip4_addr*>(&cur.ipaddr);
            if (ip4_addr1(ip) != 0 || ip4_addr2(ip) != 0 || ip4_addr3(ip) != 0 || ip4_addr4(ip) != 0) {
                return true;
            }
        }
        DelayThread(250 * 1000);
    }
    // Last check
    t_ip_info cur;
    std::memset(&cur, 0, sizeof(cur));
    if (ps2ip_getconfig(const_cast<char*>("sm0"), &cur) >= 0) {
        const struct ip4_addr* ip = reinterpret_cast<const struct ip4_addr*>(&cur.ipaddr);
        return (ip4_addr1(ip) | ip4_addr2(ip) | ip4_addr3(ip) | ip4_addr4(ip)) != 0;
    }
    return false;
}

} // namespace

extern "C" bool ps2NetInitOnce(char* err, std::size_t err_cap) {
    if (g_netReady) return true;

    auto fail = [&](const char* msg) -> bool {
        if (err && err_cap) std::snprintf(err, err_cap, "%s", msg);
        return false;
    };

    // A failed attempt waits 5s before the next one: link/DHCP waits
    // below block for up to ~15s, and the caller retries on a timer.
    const unsigned long long now = sysTimeUs64();
    if (g_lastAttemptUs != 0 && now - g_lastAttemptUs < kRetryGapUs) {
        return fail("PS2 network init recently failed; retrying shortly");
    }
    g_lastAttemptUs = now;

    int ret = 0;
    // DEV9 should already be loaded by boot_ps2.cpp; loading again is
    // harmless if it fails. Each stage is retried until it succeeds.
    if (!g_netmanModuleLoaded &&
        SifExecModuleBuffer(netman_irx, size_netman_irx, 0, NULL, &ret) >= 0) {
        g_netmanModuleLoaded = true;
    }
    if (!g_smapModuleLoaded &&
        SifExecModuleBuffer(smap_irx, size_smap_irx, 0, NULL, &ret) >= 0) {
        g_smapModuleLoaded = true;
    }
    if (!g_netmanReady && NetManInit() >= 0) {
        g_netmanReady = true;
    }
    if (!g_netmanReady) {
        return fail("PS2 network modules failed to load");
    }

    if (!g_ps2ipReady) {
        struct ip4_addr ipaddr, netmask, gw;
        IP4_ADDR(&ipaddr, 0, 0, 0, 0);
        IP4_ADDR(&netmask, 0, 0, 0, 0);
        IP4_ADDR(&gw, 0, 0, 0, 0);
        if (ps2ipInit(&ipaddr, &netmask, &gw) < 0) {
            return fail("ps2ipInit failed");
        }
        g_ps2ipReady = true;
    }

    // Give the link some time to come up, then request DHCP.
    if (!waitLinkUp(5000)) {
        return fail("PS2 network link down");
    }
    if (!applyDhcp(10000)) {
        return fail("PS2 DHCP failed (no IP)");
    }

    g_netReady = true;
    return true;
}

#else

extern "C" bool ps2NetInitOnce(char* err, std::size_t err_cap) {
    (void)err; (void)err_cap;
    return false;
}

#endif
