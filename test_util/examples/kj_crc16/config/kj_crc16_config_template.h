#ifndef KJ_CRC16_CONFIG_H
#define KJ_CRC16_CONFIG_H

/*
 * 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_crc16_config.h，放到你的工程中，并按需修改
 * 下面的宏。组件自带的 config/kj_crc16_config.h 是组件测试使用的默认配置，
 * 修改模板不会影响组件本身。
 */

/*
 * 0 = 逐位计算（ROM 占用小）。
 * 1 = 256 项查表（速度快，额外约 512 字节 ROM）。
 */
#ifndef KJ_CRC16_USE_TABLE
#define KJ_CRC16_USE_TABLE 0
#endif

#endif /* KJ_CRC16_CONFIG_H */
