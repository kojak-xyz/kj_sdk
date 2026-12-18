# kj_things_model

面向极受限 MCU 的物模型与通信协议栈（C99，无动态内存，裸机/RTOS 均可运行）。

## 用途

- 用统一的“服务 / 属性 / 方法 / 事件 / 通道”模型描述设备能力
- 通过字节流自定界帧在 UART / BLE 直连链路上完成属性读写、方法调用、通知与事件
- 通道 bulk 原语承载大块数据，避免把大数据塞进属性或帧缓冲
- 属性元数据 `const` 放 flash，只有值缓存占用 RAM；支持业务层统一读写与自动上报
- 可选异步挂起上下文、可编译期裁剪通道/挂起/通知/超时等能力

v1 范围与取舍见：

- [CONTEXT.md](CONTEXT.md) — 领域词汇
- [docs/adr/0001-v1-thing-model-protocol-scope.md](docs/adr/0001-v1-thing-model-protocol-scope.md) — 架构决策
- [docs/protocol.md](docs/protocol.md) — 协议规范

## 目录结构

```text
components/kj_things_model/
├── CMakeLists.txt
├── Readme.md
├── CONTEXT.md
├── config/                 # 编译期配置头与模板
├── include/
│   ├── kj_tm_protocol.h    # 帧格式、操作码、状态码、值/参数编解码
│   └── kj_tm.h             # 运行时、模型宏、属性/方法/事件/通道 API
├── src/
│   ├── kj_tm_frame.c       # CRC、成帧、增量解析、值与参数编解码
│   └── kj_tm.c             # 服务分发、属性、方法、事件、通道、挂起、超时
├── test/                   # host 端 Unity 单元测试
├── docs/                   # 协议规范与 ADR
└── tools/
    └── kj_tm_sim.py        # PC 端 Python 主机模拟器
```

## 快速开始

### 定义模型（手写宏，设备/手机两端一致由用户保证）

```c
#include "kj_tm.h"

static kj_tm_call_result_e on_set_power(kj_tm_t *tm, const kj_tm_prop_t *self,
                                        const kj_tm_value_view_t *value,
                                        kj_tm_status_e *status_out,
                                        kj_tm_pending_t *pending_out)
{
    (void)pending_out;
    if (value->len != 1u)
    {
        *status_out = KJ_TM_STATUS_LENGTH_ERROR;
        return KJ_TM_CALL_DONE;
    }
    /* 由业务决定是否写入缓存；也可以直接返回错误拒绝 */
    *status_out = kj_tm_prop_write_bool(tm, self, value->data[0] != 0u, KJ_TM_NO_POST);
    return KJ_TM_CALL_DONE;
}

KJ_TM_PROP_DEFINE_BOOL(1, 1, prop_power, false, on_set_power, NULL, NULL,
                       KJ_TM_PERM_READ | KJ_TM_PERM_WRITE | KJ_TM_PERM_POST,
                       KJ_TM_POST_ON_CHANGE, NULL);

KJ_TM_PROP_DEFINE_STRING(1, 2, prop_name, "kj", 16u, NULL, NULL, NULL,
                         KJ_TM_PERM_READ | KJ_TM_PERM_WRITE, KJ_TM_POST_NEVER, NULL);

KJ_TM_PROP_ARRAY(props_s1)
{
    &prop_power,
    &prop_name,
};

KJ_TM_SERVICE_DEFINE(1, srv_base, props_s1, (uint8_t)KJ_ARRAY_SIZE(props_s1),
                     NULL, 0u, NULL, 0u, NULL, 0u);

static const kj_tm_service_t *const g_services[] = {&srv_base};
```

### 初始化与收包

```c
static kj_tm_t g_tm;

static kj_ret_t board_send(void *ctx, const uint8_t *data, uint16_t len)
{
    (void)ctx;
    return uart_write_bytes(data, len) == len ? KJ_OK : KJ_ERR_INTERNAL;
}

void app_init(void)
{
    kj_tm_cfg_t cfg;
    cfg.send = board_send;
    cfg.send_ctx = NULL;
    cfg.services = g_services;
    cfg.service_count = (uint8_t)(sizeof(g_services) / sizeof(g_services[0]));
    (void)kj_tm_init(&g_tm, &cfg);
}

void on_uart_rx(const uint8_t *data, uint16_t len)
{
    (void)kj_tm_feed_bytes(&g_tm, data, len);
}

void on_main_loop_tick(uint32_t now_ms)
{
    kj_tm_tick(&g_tm, now_ms);
}
```

- `kj_tm_feed_bytes()` 接受任意长度的字节流片段，内部增量成帧
- `kj_tm_tick()` 负责挂起上下文/通道无活动超时清理
- 传输层断开或重连时调用 `kj_tm_link_reset()`；请求方重连后发送 `RESET_REQ`

### 业务读写属性

```c
bool on;
kj_tm_prop_write_bool(&g_tm, &prop_power, true, KJ_TM_FOLLOW_TRIGGER);
kj_tm_prop_read_bool(&prop_power, &on);
```

- 协议写入默认不自动回显属性上报；业务内部写入按 `post_behavior` 与属性 `post_trigger` 决定是否上报
- 请求上报但属性没有 `KJ_TM_PERM_POST` 时返回 `PERMISSION_DENIED`，且不修改缓存
- `user_data` 通过 `kj_tm_prop_get_user_data()` 提取，供业务绑定持久化 key 等上下文，协议栈不内置持久化

### 异步方法 / 属性 hook

回调返回 `KJ_TM_CALL_PENDING` 并从 `pending_out` 保存 `kj_tm_pending_t` 句柄，完成后调用：

```c
kj_tm_resp_prop_set(pending, KJ_TM_STATUS_OK);
kj_tm_resp_prop_get(pending, KJ_TM_STATUS_OK, &value_view);
kj_tm_resp_action(pending, KJ_TM_STATUS_OK, out_args, out_count);
```

- 同一时刻最多一个挂起上下文
- 超时由 `kj_tm_tick()` 触发并自动回 `TIMEOUT` 响应
- 重复使用/过期句柄返回 `KJ_ERR_INVALID_STATE`
- 响应 API 只能在主循环/任务上下文调用，不能在中断中调用

### 事件上报与通道

```c
kj_tm_event_notify(&g_tm, &evt_alert, args, 1u, utc_seconds, seq);
kj_tm_prop_notify(&g_tm, &prop_power);
```

通道 bulk 由请求方驱动（START / DATA 或 READ / END / ABORT），模型使用
`KJ_TM_CHANNEL_DEFINE(...)` 声明方向、校验算法、最大长度和业务回调，详见
[docs/protocol.md](docs/protocol.md)。

## 接口概览

| 接口 | 说明 |
| --- | --- |
| `kj_tm_init(inst, cfg)` / `kj_tm_deinit(inst)` | 初始化/反初始化实例（调用方静态分配 `kj_tm_t`） |
| `kj_tm_feed_bytes(inst, data, len)` | 输入字节流，增量解析并分发 |
| `kj_tm_tick(inst, now_ms)` | 更新当前时间并处理超时 |
| `kj_tm_link_reset(inst)` | 链路断开/复位时清除挂起与通道上下文 |
| `kj_tm_find_prop(inst, siid, piid)` | 按地址查找属性元数据 |
| `kj_tm_prop_write_*` / `kj_tm_prop_read_*` | 业务层统一读写属性（支持全部类型） |
| `kj_tm_prop_notify` / `kj_tm_event_notify` | 主动上报属性 / 事件 |
| `kj_tm_resp_*` | 异步挂起响应 |
| 模型宏 | `KJ_TM_PROP_DEFINE_*`、`KJ_TM_ACTION_DEFINE`、`KJ_TM_EVENT_DEFINE`、`KJ_TM_CHANNEL_DEFINE`、`KJ_TM_SERVICE_DEFINE` |

## 配置

组件自带默认配置 `config/kj_tm_config.h`；实际工程复制
`config/kj_tm_config_template.h` 为 `kj_tm_config.h` 并放到 include 路径中优先于组件目录。

主要开关：`KJ_TM_CONFIG_ENABLE_CHANNEL_BULK`、`KJ_TM_CONFIG_ENABLE_ASYNC_PENDING`、
`KJ_TM_CONFIG_ENABLE_EVENT_ACK`、`KJ_TM_CONFIG_ENABLE_NOTIFY`、
`KJ_TM_CONFIG_ENABLE_TIMEOUT`；默认全部开启（P0 极简也默认编入 bulk 与 async pending）。
上限：`KJ_TM_CONFIG_PROP_VALUE_MAX=64`、`KJ_TM_CONFIG_MAX_ARGS=2`、
`KJ_TM_CONFIG_ARGS_MAX_BYTES=96`、`KJ_TM_CONFIG_CHANNEL_MAX_CHUNK=96`。

## 测试

```sh
# 在仓库根目录
python test_util/kjtest.py run -c kj_things_model
```

测试覆盖帧编解码/CRC/增量解析、属性读写与 hook/权限/上报、方法同步与异步挂起、
超时/复位、事件通知与 ACK、通道上传/下载/校验/重试/中止。

## PC 端主机模拟器

`tools/kj_tm_sim.py` 为纯标准库 Python 脚本（串口模式需要可选 `pyserial`）：

```sh
# 自测（含帧布局、CRC 与内置回环 MockDevice）
python components/kj_things_model/tools/kj_tm_sim.py selftest

# 与内置 MockDevice 交互
python components/kj_things_model/tools/kj_tm_sim.py --loopback get 1 2

# 串口 / TCP 联调
python components/kj_things_model/tools/kj_tm_sim.py --port COM5 --baud 115200 get 1 2
python components/kj_things_model/tools/kj_tm_sim.py --tcp 127.0.0.1:9000 set 1 2 uint16 0x1234
```

支持命令：`get`、`set`、`action`、`event-ack`、`reset`、`upload`、`download`。
模拟器收到设备通知（`PROP_NOTIFY` / `EVENT_NOTIFY`）会打印解码结果。
