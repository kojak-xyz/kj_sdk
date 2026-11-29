#ifndef KJ_TIMESTAMP_CONFIG_H
#define KJ_TIMESTAMP_CONFIG_H

/*
 * kj_timestamp 配置头模板。
 *
 * 使用方法：把本文件复制为 kj_timestamp_config.h，放到你的工程中，并按需
 * 修改下面的宏。组件自带的 config/kj_timestamp_config.h 是组件测试使用的
 * 默认配置，修改模板不会影响组件本身。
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
 * 该宏会展开在源文件的静态变量声明之前，使用 KJ_RETENTION 时组件会自动
 * 通过 kj_common.h 获得段属性。也可以换成工程自己的等价属性，例如：
 *
 *   #define KJ_TIMESTAMP_CONFIG_RETENTION __attribute__((section(".retention")))
 *
 * 日历换算函数没有静态状态，不受该配置影响。
 */
#ifndef KJ_TIMESTAMP_CONFIG_RETENTION
#define KJ_TIMESTAMP_CONFIG_RETENTION
#endif

#endif /* KJ_TIMESTAMP_CONFIG_H */
