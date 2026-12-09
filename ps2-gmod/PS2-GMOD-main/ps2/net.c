// Multiplayer transport for the PS2: UDP over the network adapter (fat PS2 with the adapter, slim
// PS2, or PCSX2's emulated one), with the same game protocol as the PSP's ad-hoc version.
//
// The engine names peers by a 6-byte "MAC". Here that's the peer's IPv4 address plus the port.
// "Send to everyone" goes to the subnet's broadcast address, which is how clients find hosts.
// The IP comes from DHCP (your router, or PCSX2's built-in DHCP server).

#include "net.h"

#include <kernel.h>
#include <netman.h>
#include <ps2ip.h>
#include <stdio.h>
#include <string.h>

#include "pspkernel.h"

#define NET_PORT 18256
#define CONNECT_TIMEOUT_US 20000000
#define JOIN_RESEND 0.5f
#define HOST_EXPIRE 4.0f

int g_net_hw; // set by main.c when the DEV9/SMAP drivers loaded (a network adapter is present)

static struct {
    NetState state;
    int stack_up; // ps2ipInit can only run once
    int sock;
    uint32_t ip, mask; // network byte order
    uint8_t mac[6];
    char nick[16];
    char status[64];
    SceInt64 t_start;
    // Lobby
    int joining;
    uint32_t nonce;
    NetHost join_target;
    float join_timer;
    char welcome_map[32];
    int welcome_slot;
} N = {.sock = -1};

static void set_status(const char *msg) { snprintf(N.status, sizeof(N.status), "%s", msg); }

static int fail(const char *msg) {
    set_status(msg);
    net_stop();
    N.state = NET_FAILED;
    return -1;
}

int net_active(void) { return N.state == NET_READY; }
const char *net_status(void) { return N.status; }
const uint8_t *net_my_mac(void) { return N.mac; }

const char *net_nickname(void) {
    if (!N.nick[0] || N.nick[0] == 'P') {
        const uint8_t *b = (const uint8_t *)&N.ip;
        if (N.ip) snprintf(N.nick, sizeof(N.nick), "PS2-%d", b[3]);
        else snprintf(N.nick, sizeof(N.nick), "PS2");
    }
    return N.nick;
}

static int link_up(void) {
    return NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0) == NETMAN_NETIF_ETH_LINK_STATE_UP;
}

static int dhcp_bound(t_ip_info *info) {
    if (ps2ip_getconfig("sm0", info) < 0) return 0;
    return info->dhcp_enabled ? info->dhcp_status == DHCP_STATE_BOUND : 1;
}

int net_start(void) {
    if (N.state == NET_READY || N.state == NET_CONNECTING) return 0;
    N.joining = 0;
    if (!g_net_hw) return fail("No network adapter (PCSX2: Settings > Network & HDD)");
    if (!N.stack_up) {
        NetManInit();
        NetManSetLinkMode(NETMAN_NETIF_ETH_LINK_MODE_AUTO);
        struct ip4_addr ip, nm, gw;
        IP4_ADDR(&ip, 169, 254, 0, 1); // placeholder until DHCP answers
        IP4_ADDR(&nm, 255, 255, 0, 0);
        ip4_addr_set_zero(&gw);
        ps2ipInit(&ip, &nm, &gw);
        t_ip_info info;
        if (ps2ip_getconfig("sm0", &info) >= 0) {
            info.dhcp_enabled = 1;
            ps2ip_setconfig(&info);
        }
        N.stack_up = 1;
    }
    N.state = NET_CONNECTING;
    N.t_start = sceKernelGetSystemTimeWide();
    set_status("Connecting...");
    return 0;
}

NetState net_poll(void) {
    if (N.state != NET_CONNECTING) return N.state;
    t_ip_info info;
    if (link_up() && dhcp_bound(&info)) {
        memcpy(&N.ip, &info.ipaddr, 4); // network byte order
        memcpy(&N.mask, &info.netmask, 4);
        memcpy(N.mac, &N.ip, 4);
        N.mac[4] = NET_PORT >> 8;
        N.mac[5] = NET_PORT & 0xFF;
        N.sock = socket(AF_INET, SOCK_DGRAM, 0);
        if (N.sock < 0) {
            fail("Couldn't open a socket");
            return N.state;
        }
        int one = 1;
        setsockopt(N.sock, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(NET_PORT);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(N.sock, (struct sockaddr *)&a, sizeof(a)) < 0) {
            fail("Couldn't bind the game port");
            return N.state;
        }
        N.nick[0] = 0;
        N.state = NET_READY;
        const uint8_t *b = (const uint8_t *)&N.ip;
        char msg[64];
        snprintf(msg, sizeof(msg), "Connected as %d.%d.%d.%d", b[0], b[1], b[2], b[3]);
        set_status(msg);
    } else if (sceKernelGetSystemTimeWide() - N.t_start > CONNECT_TIMEOUT_US) {
        fail(link_up() ? "No address from DHCP" : "Network cable not connected");
    }
    return N.state;
}

void net_stop(void) {
    if (N.sock >= 0) close(N.sock);
    N.sock = -1;
    N.joining = 0;
    if (N.state != NET_FAILED) {
        N.state = NET_OFF;
        set_status("Offline");
    }
}

int net_send(const uint8_t *mac, const void *data, int len) {
    if (N.sock < 0) return -1;
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(NET_PORT);
    if (mac) {
        memcpy(&to.sin_addr.s_addr, mac, 4);
    } else {
        to.sin_addr.s_addr = N.ip | ~N.mask; // subnet broadcast
    }
    return sendto(N.sock, data, len, 0, (struct sockaddr *)&to, sizeof(to));
}

int net_recv(uint8_t mac[6], void *buf, int max) {
    if (N.sock < 0) return 0;
    for (;;) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int len = recvfrom(N.sock, buf, max, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
        if (len <= 0) return 0; // nothing waiting
        if (len < (int)sizeof(NetHeader) || ((const NetHeader *)buf)->magic != NET_MAGIC) continue;
        if (from.sin_addr.s_addr == N.ip) continue; // our own broadcast
        memcpy(mac, &from.sin_addr.s_addr, 4);
        mac[4] = NET_PORT >> 8;
        mac[5] = NET_PORT & 0xFF;
        return len;
    }
}

// --- Lobby (same as the PSP's) ------------------------------------------------------------------

void net_lobby_join(const NetHost *h) {
    N.joining = 1;
    N.nonce = sceKernelGetSystemTimeLow() | 1;
    N.join_target = *h;
    N.join_timer = 0.0f;
}

void net_lobby_result(char *map, int map_len, int *slot, uint8_t host_mac[6]) {
    snprintf(map, map_len, "%s", N.welcome_map);
    *slot = N.welcome_slot;
    memcpy(host_mac, N.join_target.mac, 6);
}

int net_lobby_update(float dt, NetHost *hosts, int max_hosts, int *num_hosts) {
    if (net_poll() != NET_READY) return 0;
    int result = 0;
    for (int i = 0; i < *num_hosts; i++) hosts[i].age += dt;
    union {
        NetHeader h;
        PkBeacon beacon;
        PkWelcome welcome;
        uint8_t raw[1500];
    } pk;
    uint8_t from[6];
    int len;
    while ((len = net_recv(from, &pk, sizeof(pk))) > 0) {
        if (pk.h.type == PK_BEACON && len >= (int)sizeof(PkBeacon) && pk.h.version == NET_VERSION) {
            int k;
            for (k = 0; k < *num_hosts && memcmp(hosts[k].mac, from, 6) != 0; k++) {
            }
            if (k == *num_hosts) {
                if (*num_hosts >= max_hosts) continue;
                (*num_hosts)++;
            }
            NetHost *h = &hosts[k];
            memcpy(h->mac, from, 6);
            snprintf(h->map, sizeof(h->map), "%.31s", pk.beacon.map);
            snprintf(h->host, sizeof(h->host), "%.15s", pk.beacon.host);
            h->players = pk.beacon.players;
            h->max = pk.beacon.max;
            h->age = 0.0f;
        } else if (N.joining && memcmp(from, N.join_target.mac, 6) == 0) {
            if (pk.h.type == PK_WELCOME && len >= (int)sizeof(PkWelcome)) {
                snprintf(N.welcome_map, sizeof(N.welcome_map), "%.31s", pk.welcome.map);
                N.welcome_slot = pk.h.slot;
                N.joining = 0;
                result = 1;
            } else if (pk.h.type == PK_FULL) {
                N.joining = 0;
                result = -1;
            }
        }
    }
    for (int i = 0; i < *num_hosts;) {
        if (hosts[i].age > HOST_EXPIRE) {
            hosts[i] = hosts[--(*num_hosts)];
        } else {
            i++;
        }
    }
    if (N.joining) {
        N.join_timer -= dt;
        if (N.join_timer <= 0.0f) {
            PkJoin j;
            memset(&j, 0, sizeof(j));
            j.h = (NetHeader){NET_MAGIC, PK_JOIN, 0, NET_VERSION};
            snprintf(j.name, sizeof(j.name), "%s", net_nickname());
            j.nonce = N.nonce;
            net_send(N.join_target.mac, &j, sizeof(j));
            N.join_timer = JOIN_RESEND;
        }
    }
    return result;
}
