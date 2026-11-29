#ifndef KJ_TIMESTAMP_CONFIG_H
#define KJ_TIMESTAMP_CONFIG_H

/*
 * kj_timestamp 组件配置。
 *
 * 本文件是组件自带的默认配置，参与构建与测试。实际使用时请把
 * kj_timestamp_config_template.h 复制为 kj_timestamp_config.h 放到自己的
 * 工程中，并保证该目录在 include 路径中优先于本组件目录。
 */

/*
 * 组件静态状态的 retention 属性。
 *
 * kj_timestamp 只有一份静态状态：已注册的毫秒/微秒计时器端口。
 * 默认展开为空，即放在普通 RAM；低功耗唤醒后端口丢失，需要重新调用
 * kj_timestamp_init()。
 *
 * 需要让注册信息跨低功耗保持时，在本工程配置中定义为 KJ_RETENTION：
 *
 *   #define KJ_TIMESTAMP_CONFIG_RETENTION KJ_RETENTION
 *
 * 日历换算函数没有静态状态，不受该配置影响。
 */
#ifndef KJ_TIMESTAMP_CONFIG_RETENTION
#define KJ_TIMESTAMP_CONFIG_RETENTION
#endif

#endif /* KJ_TIMESTAMP_CONFIG_H */
