# kj_things_model 协议规范（v1）

本文描述 v1 线协议、事务语义与运行时行为，与 `include/kj_tm_protocol.h`、`include/kj_tm.h` 保持一致。设计与取舍见 `docs/adr/0001-v1-thing-model-protocol-scope.md`。

## 1. 范围与约束

- 目标设备：Cortex-M0+/M3，Flash ≤ 64KB、RAM ≤ 16KB，无动态内存、无 OS（也支持 RTOS 任务中运行）
- 单链路 1:1 直连，单向主从：请求方（request）- 服务方（response）
- 单活跃事务：同一时刻只允许一个控制事务、挂起上下文或通道 bulk 上下文
- 默认收发各 128B 缓冲（`KJ_TM_CONFIG_FRAME_MAX_SIZE=128`），内容区（payload）默认最大 112B
  （`KJ_TM_CONFIG_FRAME_CONTENT_MAX=112`）；两个值均可编译期调大以适配资源更丰富的设备
- 属性值 ≤ 64B；事件/方法最多 2 个参数，参数编码总长 ≤ 96B
- 多字节整数统一小端（LE）；float 为 IEEE754 32 位小端
- 不包含：live 实时流运行时、多跳 mesh/中继固件、并发多事务、抢占中止、多帧属性、原子组事务、持久化、协议层安全/配对、订阅、运行期能力发现、IDL/代码生成

## 2. 帧格式

```
偏移:  0     1           2        3        4         5        6       7 ... 7+plen-1   7+plen   8+plen
     [0xA5][ver=1][flags][len_lo][len_hi][opcode][tid][payload...]              [crc_lo][crc_hi]
```

- `sync`：固定 `0xA5`
- `ver`：协议版本，当前 `0x01`。刻意放在长度之前：未来版本若要改变长度宽度或头布局，旧解析器只读版本字节即可拒绝
- `flags`：bit0 预留发起方位（0=请求方，1=服务方），v1 必须为 0；其余位保留必须为 0，否则丢弃。放在长度之前，便于未来用标志位引入扩展头/扩展长度
- `len`：2 字节小端，值为 `opcode + tid + payload` 的字节数（即 `2 + plen`），合法范围 `2 .. 2+KJ_TM_FRAME_CONTENT_MAX`；最大 65535，资源丰富设备调大帧缓冲后无需更换线格式
- `opcode`：操作码
- `tid`：事务标识，1 字节。请求方分配并在响应中原样回带；通知/ACK 帧为 0
- `payload`：操作码相关的负载，默认最大 112 字节
- `crc16`：CRC16-CCITT-FALSE（poly=0x1021，init=0xFFFF），覆盖从 `ver` 到 `payload` 末尾（sync 之后、CRC 之前）的全部字节，结果小端存放

默认开销：`sync(1)+ver(1)+flags(1)+len(2)+opcode(1)+tid(1)+crc(2)=9` 字节，最小整帧 9 字节。

字节流成帧：UART 与 BLE GATT 统一视为可靠有序字节流，按 `0xA5` + 版本/标志/长度解析，不依赖链路包边界。接收端遇到非法的版本、flags 或长度时，若当前字节本身是 `0xA5` 则把它当新的 sync 继续，否则回到找同步字节状态。CRC 错误、未知版本、非法 flags 的帧静默丢弃。

## 3. 值编码与参数编码

值编码（`value`）：

```
[type:1][len:1][data:len]
```

| type | 值 | 长度（字节） | 说明 |
| --- | --- | --- | --- |
| BOOL | 0x01 | 1 | 0/1 |
| INT8/UINT8 | 0x02/0x03 | 1 | 有符号/无符号 |
| INT16/UINT16 | 0x04/0x05 | 2 | 小端 |
| INT32/UINT32 | 0x06/0x07 | 4 | 小端 |
| INT64/UINT64 | 0x08/0x09 | 8 | 小端 |
| FLOAT32 | 0x0A | 4 | IEEE754 小端 |
| STRING | 0x0B | 0..64 | UTF-8 字节，不带 `\0` |
| BYTES | 0x0C | 0..64 | 原始字节；覆盖原 hex/array 语义 |

定长类型必须满足上表长度；变长类型不超过 64B 且不超过属性/通道声明的上限。其它 type 值视为非法。

参数列表（`args`）：

```
[arg_count:1]( [arg_id:1][type:1][len:1][data:len] )...
```

- `arg_count` 最大 2
- 每个条目 id 为 1 字节，参数编码总长（不含 `arg_count`）≤ 96 字节
- 解析时不允许尾随多余字节，不允许重复计数不匹配

属性/通道地址：`siid` 为服务 id，`piid/aiid/eiid/ciid` 为服务内对象 id，均为 1 字节。

## 4. 操作码与负载布局

| 操作码 | 值 | 方向 | 负载 |
| --- | --- | --- | --- |
| GET_PROP_REQ | 0x01 | 请求方→服务方 | `[siid][piid]` |
| GET_PROP_RSP | 0x02 | 服务方→请求方 | `[status][siid][piid]`，status=OK 时追加 `[value]` |
| SET_PROP_REQ | 0x03 | 请求方→服务方 | `[siid][piid][value]` |
| SET_PROP_RSP | 0x04 | 服务方→请求方 | `[status][siid][piid]` |
| INVOKE_ACTION_REQ | 0x05 | 请求方→服务方 | `[siid][aiid][args]` |
| INVOKE_ACTION_RSP | 0x06 | 服务方→请求方 | `[status][siid][aiid][out_count][out_args...]`；status≠OK 时 `out_count=0` |
| EVENT_NOTIFY | 0x07 | 服务方→请求方 | `[utc:4][seq:1][siid][eiid][args]` |
| EVENT_ACK | 0x08 | 请求方→服务方 | `[siid][eiid][seq][status]` |
| PROP_NOTIFY | 0x09 | 服务方→请求方 | `[siid][piid][value]` |
| RESET_REQ | 0x0A | 请求方→服务方 | 无 |
| RESET_RSP | 0x0B | 服务方→请求方 | `[status]` |
| CHANNEL_START_REQ | 0x10 | 请求方→服务方 | `[siid][ciid][dir][checksum_type][total:4][checksum:4]`（12B） |
| CHANNEL_START_RSP | 0x11 | 服务方→请求方 | `[status][siid][ciid]` |
| CHANNEL_DATA_REQ | 0x12 | 请求方→服务方 | `[siid][ciid][offset:4][data...]` |
| CHANNEL_DATA_RSP | 0x13 | 服务方→请求方 | `[status][siid][ciid][next_offset:4]` |
| CHANNEL_READ_REQ | 0x14 | 请求方→服务方 | `[siid][ciid][offset:4]` |
| CHANNEL_READ_RSP | 0x15 | 服务方→请求方 | `[status][siid][ciid][offset:4][data...]` |
| CHANNEL_END_REQ | 0x16 | 请求方→服务方 | `[siid][ciid]` |
| CHANNEL_END_RSP | 0x17 | 服务方→请求方 | `[status][siid][ciid]` |
| CHANNEL_ABORT_REQ | 0x18 | 请求方→服务方 | `[siid][ciid]` |
| CHANNEL_ABORT_RSP | 0x19 | 服务方→请求方 | `[status][siid][ciid]` |

说明：

- `EVENT_NOTIFY` 的 `utc` 为 4 字节无符号秒级 UTC 时间戳，`seq` 由服务方分配，用于与 `EVENT_ACK` 关联
- `PROP_NOTIFY` 为单帧单向通知，无响应
- 请求方不应处理 `PROP_NOTIFY`/`EVENT_NOTIFY` 之外的异常方向帧

## 5. 状态码

| 状态码 | 值 | 含义 |
| --- | --- | --- |
| OK | 0x00 | 成功 |
| ERROR | 0x01 | 通用错误 |
| BUSY | 0x02 | 设备正忙（存在活跃事务/挂起/通道） |
| INVALID_SERVICE | 0x03 | siid 不存在 |
| INVALID_ID | 0x04 | piid/aiid/eiid/ciid 不存在 |
| TYPE_MISMATCH | 0x05 | 数据类型不匹配 |
| LENGTH_ERROR | 0x06 | 长度/偏移/总长错误 |
| PERMISSION_DENIED | 0x07 | 属性访问能力不允许 |
| VALUE_ERROR | 0x08 | 值/业务校验失败 |
| UNSUPPORTED_VERSION | 0x09 | 版本不支持（保留） |
| TIMEOUT | 0x0A | 挂起事务超时 |
| ABORTED | 0x0B | 事务被中止 |
| NOT_SUPPORTED | 0x0C | 功能未启用/不支持 |
| INVALID_ARGUMENT | 0x0D | 参数非法（如方向/参数编码非法） |
| INVALID_OFFSET | 0x0E | 通道偏移非法 |
| CHECKSUM_ERROR | 0x0F | 整体校验错误 |
| STATE_ERROR | 0x10 | 当前状态不允许该操作 |

处理原则：

- 所有能完整解析到 opcode 的已知请求都必须回应对应响应，包括未知 siid/piid/aiid/ciid、权限拒绝、类型/长度错误、BUSY
- 帧损坏（CRC 错误、非法长度、未知版本、保留 flags 非 0）在成帧层丢弃，不回应
- 负载截断时尽量从已可读的前两个字节回带 siid/id；无法读取时填 0

## 6. 事务、挂起与并发规则

- 帧头 `tid` 由请求方分配，服务方响应原样回带；v1 运行时没有通用事务表
- 控制事务（属性读写、方法调用）在同步路径中处理完后立即响应；期间不能处理新请求（由单线程事件循环自然串行化）
- 存在**活跃通道**时：
  - 仅允许同一 `tid` 的通道请求（START 除外，新的 START 返回 BUSY）
  - 其他控制请求返回 BUSY（保留原请求的 siid/id 字段）
  - 事件 ACK 与 RESET 请求仍可处理
- 存在**异步挂起上下文**时：
  - 除 RESET_REQ 与 EVENT_ACK 外的请求返回 BUSY
- 异步挂起：
  - 回调返回 `KJ_TM_CALL_PENDING` 时，回调从框架获得一个 `kj_tm_pending_t` 句柄值
  - 业务完成时调用 `kj_tm_resp_prop_set/get/action()` 传入该句柄与结果；框架校验句柄 token 后发响应
  - 同一时刻最多一个挂起上下文；重复使用旧句柄/超时后使用返回 `KJ_ERR_INVALID_STATE`
  - 响应 API 只能在主循环/任务上下文调用，不能在中断中调用
  - 默认超时 `KJ_TM_CONFIG_PENDING_TIMEOUT_MS`，通过 `kj_tm_tick(now_ms)` 检查；超时后框架自动回对应错误响应并释放上下文
- 复位与断连清理：
  - 传输层断开/重连时由应用调用 `kj_tm_link_reset()`：复位帧解析器（丢弃半帧）、清除 TX 在途状态、清空重放缓存、失效挂起上下文、触发通道 `on_abort(KJ_TM_ABORT_LINK_RESET)`；`inst == NULL` 安全返回，可重复调用
  - `kj_tm_rx_reset()` 只复位帧解析器（供传输层接收空闲超时使用），不影响挂起上下文、通道状态、TX 在途状态与重放缓存；`inst == NULL` 安全返回
  - 请求方重连后应发送 `RESET_REQ`；服务方即使处于忙碌状态也处理 RESET，先清空重放缓存，再失效挂起/通道，清除上下文并回 `RESET_RSP`（`RESET_RSP` 本身按重放规则缓存）
- 协议不做自动重传；请求方负责超时与重试，只应重试幂等操作（属性读写、通道按 offset 重试）；非幂等方法需业务侧自身幂等保护

### 6.1 异步 TX 契约

所有传输层统一遵循异步 TX 契约（不再提供同步兼容模式）：

- `send` 返回 `KJ_OK` 表示传输层接受发送责任，组件进入 `tx_busy`（在收到 `kj_tm_tx_done()` 前不得改写该帧缓冲——`tx_buf` 或重放缓存帧——也不组下一帧）
- 同步/阻塞传输（如阻塞式 UART）：在 `send` 回调内完成物理发送后调用 `kj_tm_tx_done(inst, KJ_OK)` 并返回 `KJ_OK`；组件识别为同步完成，不留下 `tx_busy`，可在同一次 `feed_stream` 中继续处理后续字节/帧。也可以返回 `KJ_OK` 后在发送完成事件（同帧处理之外）调用 `kj_tm_tx_done()`
- `send` 返回非 `KJ_OK`：未接受，组件不进入 `tx_busy`，应答丢弃并向调用方返回错误；组件不做自动重发
- `kj_tm_tx_done(inst, result)`：传输层在整帧物理发送完成或中止后调用，释放 `tx_buf` 并清 `tx_busy`；`result` 仅用于诊断/统计；非在途状态或 `link_reset` 后调用安全（忽略）
- `kj_tm_tx_busy(inst)`：查询当前是否 TX 在途；`inst == NULL` 返回 false
- 输入背压 `kj_tm_feed_stream(inst, data, len, consumed_out)`：
  - 逐字节喂入解析器，每字节后检查是否由 TX 空闲变为 `tx_busy`；一旦某字节触发了应答/重放发送并被接受且仍处于在途（异步传输），立即停止消费，返回 `KJ_OK`，`*consumed_out` 为已消费字节数（含触发的字节），剩余字节由调用方保留等 `tx_done` 后再喂
  - 同步传输在 `send` 回调内完成 `tx_done` 时不进入在途，继续消费后续字节；一次输入粘有多帧时，异步传输最多产生一个在途应答
  - 损坏帧/`EVENT_ACK`/未知操作码等不产生应答的帧不触发 `tx_busy`，继续消费
  - 入口时 `tx_busy == true`：不消费任何字节，返回 `KJ_ERR_BUSY`，`*consumed_out = 0`（若非 NULL）
  - `consumed_out == NULL` 等价要求一次消费完 `len`；若在非末尾字节因 `tx_busy` 停止返回 `KJ_ERR_BUSY`（不推荐）
  - 应答/重放发送被 `send` 拒绝时：停止消费，返回 `send` 的错误码，`*consumed_out` 包含已处理的帧字节；该帧已处理且不会被缓存（发送失败不写重放缓存）
- 兼容包装 `kj_tm_feed_bytes(inst, data, len)` 等价于 `kj_tm_feed_stream(..., NULL)`；异步模式下仅推荐一次喂一帧且 TX 空闲，否则中途触发 `tx_busy` 返回 `KJ_ERR_BUSY`
- 异步应答 API：`kj_tm_resp_prop_set/get/action()` 先校验句柄（无效返回 `KJ_ERR_INVALID_STATE`）；若 `tx_busy == true` 返回 `KJ_ERR_BUSY`，不消耗挂起上下文、不递增 token；只有 `send` 返回 `KJ_OK` 才失效挂起上下文，`send` 失败则挂起保持有效并返回该错误，调用方可重试
- `kj_tm_tick()` 超时应答：挂起超时到期时若 `tx_busy == true` 本次不发送、不失效挂起上下文，保持到期状态；后续某次 `tick` 在 TX 空闲时发送 `TIMEOUT` 应答并失效上下文（若 `send` 失败则下次 tick 重试）；通道无活动超时触发的 `on_abort(TIMEOUT)` 不发送帧，不受 `tx_busy` 影响
- 通知接口 `kj_tm_prop_notify()` / `kj_tm_event_notify()`：`tx_busy == true` 或正在处理请求帧回调期间返回 `KJ_TM_STATUS_BUSY`，不改写 `tx_buf`；发送被接受后进入 `tx_busy`，等待 `tx_done`；组件不内置通知队列

### 6.2 同 tid 重复请求识别与应答重放

配置项见第 10 章；默认开启。

- 请求签名：`tid(1) + opcode(1) + payload_len(2, 小端) + payload 的 CRC16-CCITT-FALSE(2)`，共 6 字节；`payload_len == 0` 时 CRC 为初始值 `0xFFFF`
- 缓存项：有效期标记、签名、缓存时间戳 `cache_ms`（取自 `inst->now_ms`）、应答帧长度与整帧字节（最多 `KJ_TM_CONFIG_DUP_REPLAY_MAX` 字节）
- 在 `process_frame` 处理完整请求帧时、进入挂起/通道忙检查和业务分发之前匹配：
  - 缓存有效、签名完全一致且 `(now_ms - cache_ms) <= DUP_REPLAY_TIMEOUT_MS`（有符号差值处理回绕；`0` 表示不超时）：视为重复请求，直接用缓存整帧调用 `send` 重放，不调用任何 hook、不改变挂起/通道/属性状态；重放被接受后进入 `tx_busy`，`feed_stream` 停止消费
  - 否则视为新请求：先清空旧缓存，再按原逻辑分发
- 应答被 `send` 接受后，若整帧长度 `<= DUP_REPLAY_MAX`，缓存该应答与当前请求签名并记录 `cache_ms = now_ms`；包括正常结果、错误状态、`BUSY` 和 `RESET_RSP`；超过长度的应答不缓存并保持清空状态
- 挂起类请求：激活挂起时保存请求签名到挂起上下文；当时不写缓存（旧缓存已清）；最终应答由 `kj_tm_resp_*` 或 `tick` 超时发出并被接受后，用保存的签名写入缓存；挂起期间重发同请求因缓存为空进入忙分支返回 `BUSY`（该 `BUSY` 应答按规则缓存，随后最终应答覆盖）
- `EVENT_ACK`、未知请求操作码、被成帧层丢弃的损坏帧不改变缓存、不触发发送
- 清理时机：`kj_tm_link_reset()`、`kj_tm_deinit()` 清空；`RESET_REQ` 先清缓存再失效挂起/通道再回 `RESET_RSP`；TTL 过期后不匹配，按新请求执行并覆盖缓存
- 重放发送同样遵循异步 TX 契约；重放帧来自缓存缓冲，不经过 `tx_buf`；若重放 `send` 返回错误，不进入 `tx_busy`，缓存保留

## 7. 属性语义

属性元数据（`const` 放 flash）包含：siid、piid、data_type、max_len、permission、post_trigger、值缓存指针、`on_set`、`on_get`、`on_post`、`user_data`。

### 7.1 访问能力

- `PERM_READ`：允许请求方读
- `PERM_WRITE`：允许请求方写
- `PERM_POST`：允许主动上报（属性自动上报、手动上报）

权限仅是访问能力，不是身份授权。内部业务写入 API 不受 `PERM_WRITE` 限制。`post_trigger != NEVER` 时必须在模型中配置 `PERM_POST`（宏静态断言检查）。

### 7.2 缓存与 hook

- 未配置 `on_set`：请求方写入直接写入缓存（无自动上报）
- 配置 `on_set`：框架校验类型/长度/权限后调用 hook，由 hook 决定是否调用内部写 API；hook 返回的状态原样回给请求方
- 未配置 `on_get`：框架从缓存读值
- 配置 `on_get`：hook 把线上格式字节写入框架提供的输出缓冲并设置长度；长度/类型需合法
- hook 拿到的是线上编码（小端）的原始字节指针，只在回调期间有效；可用 `kj_tm_le16/le32/le64/le_float`、`kj_tm_store_le*` 助手读写
- hook 必须同步、快速、非阻塞；长耗时操作返回 PENDING 转异步
- `user_data` 是不透明业务上下文，协议栈只提供 `kj_tm_prop_get_user_data()` 提取，不内置持久化；持久化由业务按 key 自行读写
- 协议请求方写入不自动回发属性上报；业务内部调用 `kj_tm_prop_write_*` 才能触发上报

### 7.3 自动上报

`kj_tm_prop_write_*(tm, prop, ..., behavior)`：

- `KJ_TM_NO_POST`：只写缓存
- `KJ_TM_FORCE_POST`：写入后上报（要求 `PERM_POST`）
- `KJ_TM_FOLLOW_TRIGGER`：按属性的 `post_trigger`：
  - `POST_NEVER`：不上报
  - `POST_ON_CHANGE`：逻辑值变化（长度或内容）时上报
  - `POST_ON_EVERY_SET`：每次写入都上报

规则：

- 需要上报但属性无 `PERM_POST`：返回 `PERMISSION_DENIED`，**不修改缓存**
- 写入成功后若需上报，先询问 `on_post` hook，返回 false 则否决上报
- 上报发送失败不影响写入成功结果；通知不排队、不重试；TX 忙时自动上报被跳过（写入仍成功）；`kj_tm_prop_notify()` 可手动上报（同样检查 `PERM_POST` 与 `on_post`）

### 7.4 事件

- 事件由业务调用 `kj_tm_event_notify(tm, evt, args, count, utc_s, seq)` 发送单帧 `EVENT_NOTIFY`
- 最多 2 个参数，总编码 ≤ 96B
- 框架不保存待确认事件；请求方回 `EVENT_ACK` 时调用事件描述符的 `on_ack` 回调（无超时/重试）
- 通知可在 bulk 帧之间插入；发送失败直接返回错误，不内置队列；异步 TX 在途或处理请求帧回调期间返回 `KJ_TM_STATUS_BUSY`

## 8. 通道 bulk

模型描述符：`siid`、`ciid`、`direction`（UPLOAD 请求方→服务方 / DOWNLOAD 服务方→请求方）、`checksum_type`（NONE 或 CRC32）、`max_size`（0 表示不限制）、`format`（业务自定义）、以及 `on_open/on_write/on_read/on_finish/on_abort` 回调。

请求方驱动停等流程：

- `START_REQ`：校验 siid/ciid、方向、校验算法、`total <= max_size`、所需回调存在；调用 `on_open`；成功后建立唯一活跃通道上下文（记录 tid、total、offset、CRC）
- UPLOAD：
  - 请求方发 `DATA_REQ(offset, data)`，单块数据 ≤ `KJ_TM_CONFIG_CHANNEL_MAX_CHUNK`（默认 96），帧负载 ≤ 112
  - `offset == 当前进度`：调用 `on_write`，成功后推进进度并更新 CRC，回 `DATA_RSP(OK, next_offset)`
  - `offset < 当前进度`：视为重复块，不重复调用 `on_write`，回 `DATA_RSP(OK, 当前进度)`（幂等重试）
  - `offset > 当前进度`：回 `INVALID_OFFSET`，`next_offset` 为当前进度
  - `on_write` 返回错误时不推进进度，原样回状态
  - `END_REQ`：要求进度等于 total；CRC32 模式下核对累计 CRC 与 START 中的校验值；通过后调用 `on_finish`；失败或 finish 返回错误则调用 `on_abort(ERROR)`；响应 `END_RSP(status)`
- DOWNLOAD：
  - 请求方发 `READ_REQ(offset)`（offset 不大于当前进度；较小 offset 可重试读取同一段）
  - 服务方调用 `on_read(offset, out, cap, &len)`，单次最多 `KJ_TM_CONFIG_CHANNEL_MAX_CHUNK` 字节，回 `READ_RSP(OK, offset, data)`
  - 进度推进为 `max(当前进度, offset + len)`
  - `END_REQ`：要求进度等于 total，调用 `on_finish` 后响应；服务方不核对下载 CRC（请求方自行校验）
- `ABORT_REQ`：调用 `on_abort(BY_REQUEST)` 并释放上下文，回 `ABORT_RSP`
- 不支持断点续传：失败/断开后需从头重新 START
- 通道无活动超过 `KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS` 时，`kj_tm_tick()` 调用 `on_abort(TIMEOUT)` 并释放上下文
- 传输层断开/复位时触发 `on_abort(LINK_RESET)`

## 9. 事件与通知的发送行为

- 通知帧（`PROP_NOTIFY`、`EVENT_NOTIFY`）可在通道 bulk 的数据/应答帧之间插入，不占事务上下文
- `tx_busy` 期间通知接口返回 `KJ_TM_STATUS_BUSY` 且不改写 `tx_buf`；组件不内置通知队列，由业务在 TX 空闲后重试
- 发送接口返回错误时通知直接丢弃；属性状态可重读，事件由业务决定是否重发
- 事件帧固定携带 4 字节无符号秒级 UTC 与 1 字节 seq；ACK 中的 seq 原样回带

## 10. 编译期裁剪

配置头 `kj_tm_config.h`：

| 宏 | 默认 | 作用 |
| --- | --- | --- |
| `KJ_TM_CONFIG_ENABLE_CHANNEL_BULK` | 1 | 通道 bulk 功能（默认编入） |
| `KJ_TM_CONFIG_ENABLE_ASYNC_PENDING` | 1 | 异步挂起上下文与响应 API（默认编入） |
| `KJ_TM_CONFIG_ENABLE_EVENT_ACK` | 1 | 处理事件无状态 ACK |
| `KJ_TM_CONFIG_ENABLE_NOTIFY` | 1 | 设备主动通知 |
| `KJ_TM_CONFIG_ENABLE_TIMEOUT` | 1 | `kj_tm_tick` 超时释放 |
| `KJ_TM_CONFIG_ENABLE_DUP_REPLAY` | 1 | 同 tid 重复请求识别与应答重放（关闭后不占重放缓存 RAM） |
| `KJ_TM_CONFIG_DUP_REPLAY_MAX` | 32 | 可缓存应答帧最大字节数（整帧）；超过不缓存；静态断言 ≤ `FRAME_MAX_SIZE` |
| `KJ_TM_CONFIG_DUP_REPLAY_TIMEOUT_MS` | 10000 | 重放有效期（毫秒）；0 表示不超时 |
| `KJ_TM_CONFIG_FRAME_MAX_SIZE` | 128 | 单帧最大字节数（含 sync/头/CRC） |
| `KJ_TM_CONFIG_FRAME_CONTENT_MAX` | 112 | 单帧 payload 最大字节数 |
| `KJ_TM_CONFIG_PROP_VALUE_MAX` | 64 | 属性/参数值最大字节数（构建期断言 ≤64） |
| `KJ_TM_CONFIG_MAX_ARGS` | 2 | 事件/方法参数最大个数（构建期断言 ≤2） |
| `KJ_TM_CONFIG_ARGS_MAX_BYTES` | 96 | 参数编码总长上限 |
| `KJ_TM_CONFIG_CHANNEL_MAX_CHUNK` | 96 | 通道单块最大字节数 |
| `KJ_TM_CONFIG_PENDING_TIMEOUT_MS` | 3000 | 挂起超时 |
| `KJ_TM_CONFIG_CHANNEL_TIMEOUT_MS` | 5000 | 通道无活动超时 |

## 11. 非目标与后续演进

- 中继：后续在报文外层增加本地短地址寻址头，设备端裸报文保持不变
- 多活跃事务/live 实时流：后续在保留的 tid 与 flags 基础上扩展运行时槽位与链路优先级
- 模型描述：v1 手写宏，设备与手机两端一致由用户保证
- 安全：v1 不内置配对/加密/授权，交由 BLE 链路配对或应用层
