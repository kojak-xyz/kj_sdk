#ifndef KJ_CRC16_H
#define KJ_CRC16_H

#include <stddef.h>
#include <stdint.h>

#include "kj_crc16_config.h"

/*
 * CRC16-CCITT (poly 0x1021, init 0xFFFF, no reflection, no final xor).
 */

/* Full-buffer CRC from the standard initial value. */
uint16_t kj_crc16_ccitt(const void *data, size_t len);

/* Continue a CRC over more data, e.g. for streaming or scatter-gather input. */
uint16_t kj_crc16_ccitt_update(uint16_t crc, const void *data, size_t len);

#endif /* KJ_CRC16_H */
