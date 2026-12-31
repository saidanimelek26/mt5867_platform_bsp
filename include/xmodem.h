#ifndef MT5867_XMODEM_H
#define MT5867_XMODEM_H

#include <stdint.h>

int xmodem_recv(uint32_t dst_addr, uint32_t max_bytes, uint32_t *out_bytes);

#endif /* MT5867_XMODEM_H */
