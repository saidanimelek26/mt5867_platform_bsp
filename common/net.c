#include "net.h"
#include "env.h"
#include "libc.h"
#include "mt5867_mmap.h"
#include "mt5867_drivers.h"

#define ETH_TYPE_ARP        0x0806U
#define ETH_TYPE_IPV4       0x0800U
#define IP_PROTO_ICMP       1U
#define IP_PROTO_UDP        17U
#define TFTP_PORT           69U
#define TFTP_OP_RRQ         1U
#define TFTP_OP_DATA        3U
#define TFTP_OP_ACK         4U
#define TFTP_OP_ERR         5U
#define DHCP_CLIENT_PORT    68U
#define DHCP_SERVER_PORT    67U
#define DHCP_MAGIC_COOKIE   0x63825363UL
#define DHCP_DISCOVER       1U
#define DHCP_OFFER          2U
#define DHCP_REQUEST        3U
#define DHCP_ACK            5U

typedef struct __attribute__((packed)) {
    uint8_t  dst[6];
    uint8_t  src[6];
    uint16_t ethertype;
} eth_hdr_t;

typedef struct __attribute__((packed)) {
    uint16_t htype;
    uint16_t ptype;
    uint8_t  hlen;
    uint8_t  plen;
    uint16_t oper;
    uint8_t  sha[6];
    uint32_t spa;
    uint8_t  tha[6];
    uint32_t tpa;
} arp_pkt_t;

typedef struct __attribute__((packed)) {
    uint8_t  ver_ihl;
    uint8_t  tos;
    uint16_t tot_len;
    uint16_t id;
    uint16_t frag_off;
    uint8_t  ttl;
    uint8_t  proto;
    uint16_t check;
    uint32_t saddr;
    uint32_t daddr;
} ip_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  type;
    uint8_t  code;
    uint16_t csum;
    uint16_t id;
    uint16_t seq;
} icmp_hdr_t;

typedef struct __attribute__((packed)) {
    uint16_t sport;
    uint16_t dport;
    uint16_t len;
    uint16_t csum;
} udp_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  op;
    uint8_t  htype;
    uint8_t  hlen;
    uint8_t  hops;
    uint32_t xid;
    uint16_t secs;
    uint16_t flags;
    uint32_t ciaddr;
    uint32_t yiaddr;
    uint32_t siaddr;
    uint32_t giaddr;
    uint8_t  chaddr[16];
    uint8_t  sname[64];
    uint8_t  file[128];
    uint32_t cookie;
    uint8_t  options[64];
} dhcp_pkt_t;

static uint8_t  g_rx_frame[1600];
static uint8_t  g_tx_frame[1600];
static uint32_t g_arp_ip;
static uint8_t  g_arp_mac[6];
static int      g_arp_valid;
static uint16_t g_ip_id = 1U;

static uint16_t htons(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

static uint32_t htonl(uint32_t v)
{
    return ((v & 0x000000FFU) << 24) |
           ((v & 0x0000FF00U) << 8)  |
           ((v & 0x00FF0000U) >> 8)  |
           ((v & 0xFF000000U) >> 24);
}

static uint16_t inet_csum(const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t sum = 0U;

    while (len > 1U) {
        sum += ((uint32_t)p[0] << 8) | (uint32_t)p[1];
        p += 2;
        len -= 2U;
    }
    if (len == 1U) {
        sum += (uint32_t)p[0] << 8;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    return htons((uint16_t)(~sum & 0xFFFFU));
}

int net_parse_ip(const char *s, uint32_t *out_ip)
{
    uint32_t ip = 0U;
    int i;

    if (!s || !out_ip) {
        return -1;
    }
    for (i = 0; i < 4; ++i) {
        const char *end = NULL;
        uint32_t octet = strtoul(s, &end, 10);
        if (end == s || octet > 255U) {
            return -1;
        }
        ip = (ip << 8) | octet;
        if (i < 3) {
            if (*end != '.') return -1;
            s = end + 1;
        }
    }
    *out_ip = htonl(ip);
    return 0;
}

void net_format_ip(uint32_t ip, char *buf, uint32_t len)
{
    uint32_t h = htonl(ip);
    ksnprintf(buf, len, "%u.%u.%u.%u",
              (h >> 24) & 0xFFU, (h >> 16) & 0xFFU,
              (h >> 8) & 0xFFU, h & 0xFFU);
}

static uint32_t net_local_ip(void)
{
    const char *s = env_get("ipaddr");
    uint32_t ip = 0U;
    if (s && net_parse_ip(s, &ip) == 0) {
        return ip;
    }
    (void)net_parse_ip("192.168.1.50", &ip);
    return ip;
}

static void net_send_arp_reply(const uint8_t dst_mac[6], uint32_t dst_ip)
{
    eth_hdr_t *eth = (eth_hdr_t *)g_tx_frame;
    arp_pkt_t *arp = (arp_pkt_t *)(g_tx_frame + sizeof(eth_hdr_t));
    uint8_t my_mac[6];

    mt5867_emac_get_mac_addr(my_mac);
    memcpy(eth->dst, dst_mac, 6U);
    memcpy(eth->src, my_mac, 6U);
    eth->ethertype = htons(ETH_TYPE_ARP);

    arp->htype = htons(1U);
    arp->ptype = htons(ETH_TYPE_IPV4);
    arp->hlen = 6U;
    arp->plen = 4U;
    arp->oper = htons(2U);
    memcpy(arp->sha, my_mac, 6U);
    arp->spa = net_local_ip();
    memcpy(arp->tha, dst_mac, 6U);
    arp->tpa = dst_ip;
    (void)mt5867_emac_send(g_tx_frame, sizeof(eth_hdr_t) + sizeof(arp_pkt_t));
}

static void net_handle_arp(const uint8_t *pkt, uint32_t len)
{
    const arp_pkt_t *arp;
    uint16_t op;

    if (len < sizeof(eth_hdr_t) + sizeof(arp_pkt_t)) {
        return;
    }
    arp = (const arp_pkt_t *)(pkt + sizeof(eth_hdr_t));
    op = htons(arp->oper);
    if (op == 1U && arp->tpa == net_local_ip()) {
        net_send_arp_reply(arp->sha, arp->spa);
    } else if (op == 2U) {
        g_arp_ip = arp->spa;
        memcpy(g_arp_mac, arp->sha, 6U);
        g_arp_valid = 1;
    }
}

static int net_resolve_arp(uint32_t dst_ip, uint8_t out_mac[6])
{
    eth_hdr_t *eth = (eth_hdr_t *)g_tx_frame;
    arp_pkt_t *arp = (arp_pkt_t *)(g_tx_frame + sizeof(eth_hdr_t));
    uint8_t my_mac[6];
    uint32_t tries, polls;

    if (g_arp_valid && g_arp_ip == dst_ip) {
        memcpy(out_mac, g_arp_mac, 6U);
        return 0;
    }

    mt5867_emac_get_mac_addr(my_mac);
    memset(eth->dst, 0xFF, 6U);
    memcpy(eth->src, my_mac, 6U);
    eth->ethertype = htons(ETH_TYPE_ARP);
    arp->htype = htons(1U);
    arp->ptype = htons(ETH_TYPE_IPV4);
    arp->hlen = 6U;
    arp->plen = 4U;
    arp->oper = htons(1U);
    memcpy(arp->sha, my_mac, 6U);
    arp->spa = net_local_ip();
    memset(arp->tha, 0, 6U);
    arp->tpa = dst_ip;

    for (tries = 0U; tries < 3U; ++tries) {
        if (mt5867_emac_send(g_tx_frame, sizeof(eth_hdr_t) + sizeof(arp_pkt_t)) != 0) {
            return -1;
        }
        for (polls = 0U; polls < 4000U; ++polls) {
            int n = mt5867_emac_recv(g_rx_frame, sizeof(g_rx_frame));
            if (n >= (int)sizeof(eth_hdr_t)) {
                const eth_hdr_t *rh = (const eth_hdr_t *)g_rx_frame;
                if (htons(rh->ethertype) == ETH_TYPE_ARP) {
                    net_handle_arp(g_rx_frame, (uint32_t)n);
                    if (g_arp_valid && g_arp_ip == dst_ip) {
                        memcpy(out_mac, g_arp_mac, 6U);
                        return 0;
                    }
                }
            }
            mt5867_udelay(50U);
        }
    }
    return -1;
}

static int net_send_ipv4_ex(const uint8_t dst_mac[6], uint32_t src_ip, uint32_t dst_ip,
                            uint8_t proto, const void *payload, uint32_t plen)
{
    eth_hdr_t *eth = (eth_hdr_t *)g_tx_frame;
    ip_hdr_t *ip = (ip_hdr_t *)(g_tx_frame + sizeof(eth_hdr_t));
    uint8_t my_mac[6];
    uint32_t tot = sizeof(ip_hdr_t) + plen;

    if (sizeof(eth_hdr_t) + tot > sizeof(g_tx_frame)) {
        return -1;
    }
    mt5867_emac_get_mac_addr(my_mac);
    memcpy(eth->dst, dst_mac, 6U);
    memcpy(eth->src, my_mac, 6U);
    eth->ethertype = htons(ETH_TYPE_IPV4);

    ip->ver_ihl = 0x45U;
    ip->tos = 0U;
    ip->tot_len = htons((uint16_t)tot);
    ip->id = htons(g_ip_id++);
    ip->frag_off = 0U;
    ip->ttl = 64U;
    ip->proto = proto;
    ip->check = 0U;
    ip->saddr = src_ip;
    ip->daddr = dst_ip;
    ip->check = inet_csum(ip, sizeof(ip_hdr_t));

    memcpy(g_tx_frame + sizeof(eth_hdr_t) + sizeof(ip_hdr_t), payload, plen);
    return mt5867_emac_send(g_tx_frame, sizeof(eth_hdr_t) + tot);
}

static int net_send_ipv4(const uint8_t dst_mac[6], uint32_t dst_ip, uint8_t proto,
                         const void *payload, uint32_t plen)
{
    return net_send_ipv4_ex(dst_mac, net_local_ip(), dst_ip, proto, payload, plen);
}

static void net_ensure_up(void)
{
    if (!mt5867_emac_is_up()) {
        uint8_t mac[6];
        mt5867_emac_get_mac_addr(mac);
        (void)mt5867_emac_ring_init((uint32_t)MT5867_EMAC_MEM_PHYS, mac, 0);
    }
}

int net_ping(uint32_t dst_ip, uint32_t count)
{
    uint8_t dst_mac[6];
    uint32_t seq, got = 0U;
    char ip_str[20];

    net_ensure_up();
    net_format_ip(dst_ip, ip_str, sizeof(ip_str));
    if (net_resolve_arp(dst_ip, dst_mac) != 0) {
        kprintf("ping %s: ARP timeout\n", ip_str);
        return -1;
    }

    for (seq = 1U; seq <= count; ++seq) {
        uint8_t buf[sizeof(icmp_hdr_t) + 16U];
        icmp_hdr_t *ic = (icmp_hdr_t *)buf;
        uint32_t polls;
        int replied = 0;

        memset(buf, 0x42, sizeof(buf));
        ic->type = 8U;
        ic->code = 0U;
        ic->csum = 0U;
        ic->id = htons(0x5867U);
        ic->seq = htons((uint16_t)seq);
        ic->csum = inet_csum(buf, sizeof(buf));

        if (net_send_ipv4(dst_mac, dst_ip, IP_PROTO_ICMP, buf, sizeof(buf)) != 0) {
            break;
        }

        for (polls = 0U; polls < 4000U; ++polls) {
            int n = mt5867_emac_recv(g_rx_frame, sizeof(g_rx_frame));
            if (n >= (int)(sizeof(eth_hdr_t) + sizeof(ip_hdr_t) + sizeof(icmp_hdr_t))) {
                const eth_hdr_t *eth = (const eth_hdr_t *)g_rx_frame;
                if (htons(eth->ethertype) == ETH_TYPE_ARP) {
                    net_handle_arp(g_rx_frame, (uint32_t)n);
                    continue;
                }
                if (htons(eth->ethertype) == ETH_TYPE_IPV4) {
                    const ip_hdr_t *ip = (const ip_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t));
                    if (ip->proto == IP_PROTO_ICMP && ip->saddr == dst_ip) {
                        const icmp_hdr_t *ric = (const icmp_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t) + sizeof(ip_hdr_t));
                        if (ric->type == 0U && htons(ric->seq) == seq) {
                            replied = 1;
                            got++;
                            kprintf("ping %s seq=%u ok\n", ip_str, seq);
                            break;
                        }
                    }
                }
            }
            mt5867_udelay(50U);
        }
        if (!replied) {
            kprintf("ping %s seq=%u timeout\n", ip_str, seq);
        }
    }
    return (got > 0U) ? 0 : -1;
}

static int net_send_udp_ex(const uint8_t dst_mac[6], uint32_t src_ip, uint32_t dst_ip,
                           uint16_t sport, uint16_t dport,
                           const void *data, uint32_t dlen)
{
    uint8_t ubuf[1472];
    udp_hdr_t *uh = (udp_hdr_t *)ubuf;

    if (sizeof(udp_hdr_t) + dlen > sizeof(ubuf)) {
        return -1;
    }
    uh->sport = htons(sport);
    uh->dport = htons(dport);
    uh->len = htons((uint16_t)(sizeof(udp_hdr_t) + dlen));
    uh->csum = 0U;
    memcpy(ubuf + sizeof(udp_hdr_t), data, dlen);
    return net_send_ipv4_ex(dst_mac, src_ip, dst_ip, IP_PROTO_UDP, ubuf, sizeof(udp_hdr_t) + dlen);
}

static int net_send_udp(const uint8_t dst_mac[6], uint32_t dst_ip,
                        uint16_t sport, uint16_t dport,
                        const void *data, uint32_t dlen)
{
    return net_send_udp_ex(dst_mac, net_local_ip(), dst_ip, sport, dport, data, dlen);
}

int net_tftp_get(uint32_t server_ip, const char *filename,
                 uint32_t dst_addr, uint32_t *out_bytes)
{
    uint8_t srv_mac[6];
    uint8_t rrq[128];
    uint32_t flen, rlen, total = 0U;
    uint16_t local_port = 10069U;
    uint16_t expect_blk = 1U;
    uint16_t srv_tid = 0U;
    char ip_str[20];

    if (!filename || filename[0] == '\0') {
        return -1;
    }
    net_ensure_up();
    net_format_ip(server_ip, ip_str, sizeof(ip_str));
    if (net_resolve_arp(server_ip, srv_mac) != 0) {
        kprintf("tftp %s: ARP timeout\n", ip_str);
        return -1;
    }

    flen = (uint32_t)strlen(filename);
    if (2U + flen + 1U + 6U > sizeof(rrq)) {
        return -1;
    }
    rrq[0] = 0U;
    rrq[1] = TFTP_OP_RRQ;
    memcpy(&rrq[2], filename, flen + 1U);
    memcpy(&rrq[2U + flen + 1U], "octet", 6U);
    rlen = 2U + flen + 1U + 6U;

    if (net_send_udp(srv_mac, server_ip, local_port, TFTP_PORT, rrq, rlen) != 0) {
        return -1;
    }

    for (;;) {
        uint32_t polls;
        int got_pkt = 0;

        for (polls = 0U; polls < 8000U; ++polls) {
            int n = mt5867_emac_recv(g_rx_frame, sizeof(g_rx_frame));
            if (n >= (int)(sizeof(eth_hdr_t) + sizeof(ip_hdr_t) + sizeof(udp_hdr_t) + 4U)) {
                const eth_hdr_t *eth = (const eth_hdr_t *)g_rx_frame;
                const ip_hdr_t *ip;
                const udp_hdr_t *uh;
                const uint8_t *tftp;
                uint32_t tlen;
                uint16_t op, blk;

                if (htons(eth->ethertype) == ETH_TYPE_ARP) {
                    net_handle_arp(g_rx_frame, (uint32_t)n);
                    continue;
                }
                if (htons(eth->ethertype) != ETH_TYPE_IPV4) {
                    continue;
                }
                ip = (const ip_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t));
                if (ip->proto != IP_PROTO_UDP || ip->saddr != server_ip) {
                    continue;
                }
                uh = (const udp_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t) + sizeof(ip_hdr_t));
                if (htons(uh->dport) != local_port) {
                    continue;
                }
                srv_tid = htons(uh->sport);
                tftp = (const uint8_t *)(uh + 1);
                tlen = (uint32_t)htons(uh->len) - sizeof(udp_hdr_t);
                if (tlen < 4U) {
                    continue;
                }
                op = (uint16_t)(((uint16_t)tftp[0] << 8) | tftp[1]);
                blk = (uint16_t)(((uint16_t)tftp[2] << 8) | tftp[3]);

                if (op == TFTP_OP_ERR) {
                    kprintf("tftp error %u: %s\n", (uint32_t)blk,
                            (tlen > 4U) ? (const char *)&tftp[4] : "");
                    return -1;
                }
                if (op == TFTP_OP_DATA && blk == expect_blk) {
                    uint32_t dlen = tlen - 4U;
                    uint8_t ack[4];

                    if (dlen > 0U) {
                        memcpy((void *)(uintptr_t)(dst_addr + total), &tftp[4], dlen);
                        total += dlen;
                    }
                    ack[0] = 0U;
                    ack[1] = TFTP_OP_ACK;
                    ack[2] = (uint8_t)(blk >> 8);
                    ack[3] = (uint8_t)(blk & 0xFFU);
                    (void)net_send_udp(srv_mac, server_ip, local_port, srv_tid, ack, 4U);
                    expect_blk++;
                    got_pkt = 1;
                    if (dlen < 512U) {
                        if (out_bytes) *out_bytes = total;
                        kprintf("tftp %s -> 0x%08x (%u bytes)\n", filename, dst_addr, total);
                        return 0;
                    }
                    break;
                }
            }
            mt5867_udelay(50U);
        }
        if (!got_pkt) {
            kprintf("tftp timeout at block %u\n", (uint32_t)expect_blk);
            return -1;
        }
    }
}

static int dhcp_parse_opts(const uint8_t *opts, uint32_t len, uint8_t *msg_type, uint32_t *srv_id)
{
    uint32_t i = 0U;
    *msg_type = 0U;
    while (i < len) {
        uint8_t code = opts[i++];
        uint8_t olen;
        if (code == 0xFFU) break;
        if (code == 0x00U) continue;
        if (i >= len) break;
        olen = opts[i++];
        if (i + olen > len) break;
        if (code == 53U && olen == 1U) {
            *msg_type = opts[i];
        } else if (code == 54U && olen == 4U && srv_id) {
            memcpy(srv_id, &opts[i], 4U);
        }
        i += olen;
    }
    return 0;
}

static int dhcp_wait_reply(uint32_t xid, uint8_t want_type, uint32_t *yiaddr, uint32_t *srv_id)
{
    uint32_t polls;

    for (polls = 0U; polls < 6000U; ++polls) {
        int n = mt5867_emac_recv(g_rx_frame, sizeof(g_rx_frame));
        if (n >= (int)(sizeof(eth_hdr_t) + sizeof(ip_hdr_t) + sizeof(udp_hdr_t) + 240U)) {
            const eth_hdr_t *eth = (const eth_hdr_t *)g_rx_frame;
            const ip_hdr_t *ip;
            const udp_hdr_t *uh;
            const dhcp_pkt_t *dp;
            uint32_t opt_len;
            uint8_t mtype = 0U;

            if (htons(eth->ethertype) != ETH_TYPE_IPV4) {
                continue;
            }
            ip = (const ip_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t));
            if (ip->proto != IP_PROTO_UDP) {
                continue;
            }
            uh = (const udp_hdr_t *)(g_rx_frame + sizeof(eth_hdr_t) + sizeof(ip_hdr_t));
            if (htons(uh->dport) != DHCP_CLIENT_PORT) {
                continue;
            }
            dp = (const dhcp_pkt_t *)(uh + 1);
            if (dp->op != 2U || dp->xid != xid || htonl(dp->cookie) != DHCP_MAGIC_COOKIE) {
                continue;
            }
            opt_len = (uint32_t)htons(uh->len) - (uint32_t)sizeof(udp_hdr_t) - 240U;
            if (opt_len > 64U) opt_len = 64U;
            *srv_id = dp->siaddr ? dp->siaddr : ip->saddr;
            (void)dhcp_parse_opts(dp->options, opt_len, &mtype, srv_id);
            if (mtype == want_type) {
                *yiaddr = dp->yiaddr;
                return 0;
            }
        }
        mt5867_udelay(50U);
    }
    return -1;
}

int net_dhcp(uint32_t *out_ip, uint32_t *out_srv)
{
    static const uint8_t bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    dhcp_pkt_t pkt;
    uint8_t my_mac[6];
    uint32_t xid = htonl(0x58670001UL);
    uint32_t offered_ip = 0U, srv_ip = 0U, ack_ip = 0U;
    char ip_s[20], srv_s[20];
    uint32_t p;

    net_ensure_up();
    mt5867_emac_get_mac_addr(my_mac);

    memset(&pkt, 0, sizeof(pkt));
    pkt.op = 1U;
    pkt.htype = 1U;
    pkt.hlen = 6U;
    pkt.xid = xid;
    pkt.flags = htons(0x8000U);
    memcpy(pkt.chaddr, my_mac, 6U);
    pkt.cookie = htonl(DHCP_MAGIC_COOKIE);
    pkt.options[0] = 53U;
    pkt.options[1] = 1U;
    pkt.options[2] = DHCP_DISCOVER;
    pkt.options[3] = 0xFFU;

    if (net_send_udp_ex(bcast, 0U, 0xFFFFFFFFU, DHCP_CLIENT_PORT, DHCP_SERVER_PORT,
                        &pkt, sizeof(pkt)) != 0) {
        return -1;
    }
    if (dhcp_wait_reply(xid, DHCP_OFFER, &offered_ip, &srv_ip) != 0) {
        kprintf("DHCP: no OFFER\n");
        return -1;
    }

    memset(pkt.options, 0, sizeof(pkt.options));
    p = 0U;
    pkt.options[p++] = 53U; pkt.options[p++] = 1U; pkt.options[p++] = DHCP_REQUEST;
    pkt.options[p++] = 50U; pkt.options[p++] = 4U; memcpy(&pkt.options[p], &offered_ip, 4U); p += 4U;
    pkt.options[p++] = 54U; pkt.options[p++] = 4U; memcpy(&pkt.options[p], &srv_ip, 4U); p += 4U;
    pkt.options[p++] = 0xFFU;

    if (net_send_udp_ex(bcast, 0U, 0xFFFFFFFFU, DHCP_CLIENT_PORT, DHCP_SERVER_PORT,
                        &pkt, sizeof(pkt)) != 0) {
        return -1;
    }
    if (dhcp_wait_reply(xid, DHCP_ACK, &ack_ip, &srv_ip) != 0) {
        kprintf("DHCP: no ACK\n");
        return -1;
    }

    net_format_ip(ack_ip, ip_s, sizeof(ip_s));
    net_format_ip(srv_ip, srv_s, sizeof(srv_s));
    (void)env_set("ipaddr", ip_s);
    (void)env_set("serverip", srv_s);
    g_arp_valid = 0;

    if (out_ip) *out_ip = ack_ip;
    if (out_srv) *out_srv = srv_ip;
    kprintf("DHCP ok: ip=%s server=%s\n", ip_s, srv_s);
    return 0;
}
