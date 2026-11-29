# kj_timestamp

时间戳、耗时测量、软延时与 UTC/日历换算组件（C99，纯软件，无动态内存分配）。

## 用途

- 读取调用方提供的毫秒/微秒自由运行计数器，测量一段代码的耗时。
- 基于计数器忙等实现软延时，不依赖 RTOS、系统节拍或芯片 SDK。
- 在 UTC 秒与年月日时分秒之间互相换算，支持固定小时时区。
- 组件不提供任何硬件计时器：毫秒和微秒计数器由调用方在初始化时注册，
  组件只负责计时逻辑和历法计算。

适合需要统一时间接口、又不希望组件绑定具体芯片或操作系统的工程。

## 接口

契约头：`include/kj_timestamp.h`

```c
#include "kj_timestamp.h"

/* 调用方提供的计数器，单位分别是毫秒和微秒。 */
static uint32_t board_ms_tick(void *ctx)
{
    (void)ctx;
    return board_get_ms();
}

static uint32_t board_us_tick(void *ctx)
{
    (void)ctx;
    return board_get_us();
}

void init(void)
{
    kj_timestamp_port_t port;

    port.ms_tick = board_ms_tick;
    port.ms_ctx = NULL;
    port.us_tick = board_us_tick;
    port.us_ctx = NULL;

    if (kj_timestamp_init(&port) != KJ_OK)
    {
        /* 两个回调都必须提供 */
    }
}

void measure(void)
{
    uint32_t start = kj_timestamp_get_us();

    do_work();

    /* 回绕安全，跨度需小于 2^32 us */
    printf("cost %lu us\n", (unsigned long)kj_timestamp_elapsed_us(start));
}
```

计时相关接口：

| 接口 | 说明 |
| --- | --- |
| `kj_timestamp_init(port)` | 注册毫秒/微秒计数器；两个回调都不能为 NULL |
| `kj_timestamp_deinit()` | 注销计数器；之后 get/elapsed 返回 0，delay 立即返回 |
| `kj_timestamp_get_ms()` | 读取毫秒计数器当前值 |
| `kj_timestamp_get_us()` | 读取微秒计数器当前值 |
| `kj_timestamp_elapsed_ms(start)` | 返回从 `start` 到当前经过的毫秒数，回绕安全 |
| `kj_timestamp_elapsed_us(start)` | 返回从 `start` 到当前经过的微秒数，回绕安全 |
| `kj_timestamp_delay_ms(ms)` | 使用毫秒计数器忙等延时 |
| `kj_timestamp_delay_us(us)` | 使用微秒计数器忙等延时 |

日历换算接口（纯计算，不访问已注册的端口）：

| 接口 | 说明 |
| --- | --- |
| `kj_timestamp_datetime_to_utc(dt, utc_s)` | 日历时间 → UTC 秒 |
| `kj_timestamp_utc_to_datetime(utc_s, dt)` | UTC 秒 → 日历时间 |
| `kj_timestamp_datetime_to_utc_with_tz(dt, tz, utc_s)` | 本地日历时间 → UTC 秒 |
| `kj_timestamp_utc_to_datetime_with_tz(utc_s, tz, dt)` | UTC 秒 → 本地日历时间 |
| `kj_timestamp_utc_of_local_day_start(tz, utc_s, out)` | 本地当天 0 点对应的 UTC 秒 |

命名统一使用组件名作为前缀：类型 `kj_timestamp_*_t`，函数 `kj_timestamp_*`。

## 计时器端口

`kj_timestamp_port_t` 由调用方填写：

```c
typedef struct kj_timestamp_port
{
    kj_timestamp_tick_fn_t ms_tick; /* 毫秒计数器，不能为 NULL */
    void *ms_ctx;                   /* 原样传给 ms_tick，可为 NULL */
    kj_timestamp_tick_fn_t us_tick; /* 微秒计数器，不能为 NULL */
    void *us_ctx;                   /* 原样传给 us_tick，可为 NULL */
} kj_timestamp_port_t;
```

回调原型为 `uint32_t (*)(void *ctx)`。要求：

- 计数器自由运行、单调递增，只在 `uint32_t` 回绕时突变。
- 返回值的单位必须与注册位置一致：`ms_tick` 返回毫秒，`us_tick` 返回微秒。
- 回调应当足够快；`delay_ms/delay_us` 会在循环中反复调用对应回调。
- 是否可在中断中调用 `kj_timestamp_get_*()`，取决于回调本身是否可重入、
  是否能在中断上下文执行。

组件不检查回调实现，只保存指针。`kj_timestamp_init()` 成功后再读取端口；
未初始化时 `get`/`elapsed` 返回 0，`delay` 立即返回。

## 计时语义

- `get_ms()`/`get_us()` 返回计数器原值，本身允许回绕。
- `elapsed_ms()/elapsed_us()` 用 `(uint32_t)(now - start)` 计算差值，
  计数器回绕时结果仍然正确；一次测量或延时的跨度必须小于 2^32 个计数单位。
- 采用“先读起点，再判断差值”的写法时，应始终通过 `get_*` 取得起点：

  ```c
  uint32_t start = kj_timestamp_get_ms();
  ...
  uint32_t cost = kj_timestamp_elapsed_ms(start);
  ```

- `delay_ms()` 只轮询毫秒计数器，`delay_us()` 只轮询微秒计数器。延时精度
  受计数器分辨率限制：实际等待时间不会短于请求值，最长可能多出一个计数
  单位。软延时是忙等，不进入低功耗。
- 参数为 0 时立即返回，不会读取计数器。

## UTC 与日历换算

`kj_timestamp_datetime_t` 字段：

| 字段 | 范围 | 说明 |
| --- | --- | --- |
| `year` | 1970..65535 | 公历年份 |
| `month` | 1..12 | 1 代表 1 月 |
| `day` | 1..31 | 对当月有效的日期 |
| `hour` | 0..23 | 24 小时制 |
| `minute` | 0..59 | 分钟 |
| `second` | 0..59 | 秒，不支持闰秒 |

换算规则：

- 输入日期会检查合法性：年份早于 1970、月份/日期越界、2 月 30 日、
  非闰年的 2 月 29 日等都会返回 `KJ_ERR_INVALID_PARAM`。
- 输出是自 1970-01-01 00:00:00 UTC 起的秒数。结果超出 `uint32_t` 范围
  （约 2106-02-07 06:28:15 UTC 之后）时返回 `KJ_ERR_DATA_SIZE`。
- `timezone` 是本地时间相对 UTC 的整小时偏移，合法范围 -23..23。
  东八区为 `8`，西五区为 `-5`。带时区的换算先按整小时偏移转换，再按
  上述规则检查结果范围。
- `kj_timestamp_utc_of_local_day_start()` 先取得本地日期，再把时分秒清零，
  最后换算回 UTC。常用于按本地自然日做统计或过期判断。

换算函数没有共享状态，可以重入，也可以独立于计时器使用（不调用 init 也可以）。

## 线程安全

| 接口 | 线程安全说明 |
| --- | --- |
| `get_*`、`elapsed_*` | 只读取端口，可重入；中断可用性取决于回调 |
| 日历换算 | 无共享状态，可重入 |
| `delay_*` | 忙等，会占满 CPU，不建议在中断或高优先级任务中长时间调用 |
| `init`、`deinit` | 不是线程安全，必须在其它接口之前完成，不能并发 |

组件内部只有一份静态端口状态，注册后不再修改，因此多个任务同时读取是安全的。
`init`/`deinit` 必须在系统启动、其它任务或中断使用时间接口之前完成。

## 构建与依赖

组件依赖同仓库的 `kj_common`（`kj_ret_t`、`KJ_RETENTION`）。组件的
`CMakeLists.txt` 会先检查 `kj_common` target 是否已经存在，不存在时自动从
同级目录引入，因此外部工程只需要引入 `kj_timestamp` 本身：

```cmake
add_subdirectory(components/kj_timestamp)
target_link_libraries(your_target PRIVATE kj_timestamp)
```

`kj_common` 通过 `target_link_libraries(kj_timestamp PUBLIC kj_common)` 传递。

## 配置

契约头与配置头分离：

```text
include/kj_timestamp.h                 契约：类型、接口
config/kj_timestamp_config.h           组件自带默认配置，参与构建与测试
config/kj_timestamp_config_template.h  模板：复制成你自己的配置头
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_TIMESTAMP_CONFIG_RETENTION` | 空 | 端口静态变量的 retention 属性 |

低功耗 retention：

- 组件只有一份静态状态：已注册的 `kj_timestamp_port_t`。
- 默认放在普通 RAM。进入低功耗并丢失 RAM 后，端口失效，需要重新调用
  `kj_timestamp_init()`。
- 如果希望注册信息跨低功耗保持，在工程配置头中定义为：

  ```c
  #define KJ_TIMESTAMP_CONFIG_RETENTION KJ_RETENTION
  ```

  `KJ_RETENTION` 来自 `kj_common`，段名由
  `KJ_COMMON_CONFIG_RETENTION_SECTION` 配置。
- 日历换算函数没有静态状态，不受该配置影响。

实际使用时，把 `kj_timestamp_config_template.h` 复制为
`kj_timestamp_config.h`，放到自己的工程中，并保证该目录在 include 路径中
优先于组件自带的 `config/`。**同一次构建中，组件源文件和所有包含
`kj_timestamp.h` 的文件必须看到同一份配置。**

## 资源占用

32 位平台：

- 静态 RAM：一个 `kj_timestamp_port_t`，16 字节（两个函数指针和两个
  上下文指针）。
- 代码：端口读取/延时逻辑、历法校验与换算。不参与调用的接口通常会被
  链接器裁掉。
- 栈：换算函数只在栈上使用少量局部变量；`utc_to_datetime` 的年份/月份
  推算使用循环，不分配数组。
- 无动态内存，无 RTOS 依赖，无硬件依赖。

## 测试

```sh
python test_util/kjtest.py run -c kj_timestamp --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- 四个测试可执行文件：
  - `test/test_timestamp.c`：端口注册、失败初始化不覆盖旧端口、上下文传递、
    重复初始化、注销、计数读取和回绕耗时。
  - `test/test_timestamp_delay.c`：毫秒/微秒软延时使用对应计数器、零延时、
    计数器回绕、步进较粗的计数器、未初始化行为。
  - `test/test_timestamp_convert.c`：已知时间点、往返换算、闰年规则、
    字段校验、`uint32_t` 上界、正/负时区、时区越界、时区导致的结果下溢。
  - `test_timestamp_retention`：同一份端口测试源码链接
    `KJ_TIMESTAMP_CONFIG_RETENTION=KJ_RETENTION` 的组件变体，验证 retention
    配置可编译且接口行为不变。

## 限制

- 计数器回调必须由调用方提供，组件不探测、不配置、不校准硬件计时器。
- 计数器差值按 `uint32_t` 回绕计算，单次测量或延时跨度必须小于 2^32 个
  计数单位。
- 软延时是忙等，不进入低功耗，也没有阻塞/让出 CPU 的能力。
- 软延时依赖计数器持续推进：如果回调返回的计数不再变化（计时器停止、
  调度器冻结等），`delay_*` 会一直等待。
- 只支持整小时时区偏移，不支持半小时/45 分钟时区，也不处理夏令时。
- 时间戳使用 `uint32_t` 秒，表示范围到 2106-02-07 06:28:15 UTC；超出范围
  的换算返回 `KJ_ERR_DATA_SIZE`。
- 不支持闰秒，秒字段只接受 0..59。
- 日历换算不读取 RTC：需要当前 UTC 时间时，由调用方从 RTC 取得秒数后
  再调用换算接口。
- 组件不提供线程同步；`init`/`deinit` 必须与其它调用串行。
- 未注册计时器时 `get`/`elapsed` 返回 0、`delay` 立即返回；调用方应保证
  在 init 成功后再使用计时接口。

## 编译器支持

组件要求 C99 或更新标准，不使用 GNU 扩展。

| 编译器 | 支持情况 |
| --- | --- |
| GCC / Clang | 支持 |
| ARM Compiler 6（armclang） | 支持 |
| ARM Compiler 5（armcc） | 支持，使用 `--c99`；不需要 `--gnu` |

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-29 | 初始版本：从 `unfiled/timestamp` 整理而来；计时器改为初始化时由调用方注册毫秒/微秒回调，提供耗时测量、忙等软延时、UTC 与日历时间互转、固定小时时区和本地自然日 0 点计算 |
