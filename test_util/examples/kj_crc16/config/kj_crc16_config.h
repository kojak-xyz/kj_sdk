#ifndef KJ_CRC16_CONFIG_H
#define KJ_CRC16_CONFIG_H

/*
 * 0 = bitwise computation (small ROM footprint).
 * 1 = 256-entry lookup table (faster, ~512 bytes of extra ROM).
 */
#ifndef KJ_CRC16_USE_TABLE
#define KJ_CRC16_USE_TABLE 0
#endif

#endif /* KJ_CRC16_CONFIG_H */
