#ifndef MT5867_NET_H
#define MT5867_NET_H

#include <stdint.h>

int  net_parse_ip(const char *s, uint32_t *out_ip);
void net_format_ip(uint32_t ip, char *buf, uint32_t len);
int  net_ping(uint32_t dst_ip, uint32_t count);
int  net_tftp_get(uint32_t server_ip, const char *filename,
                  uint32_t dst_addr, uint32_t *out_bytes);
int  net_dhcp(uint32_t *out_ip, uint32_t *out_srv);

#endif /* MT5867_NET_H */
