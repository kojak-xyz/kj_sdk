# kj_log

日志接口组件（C99）。把日志调用统一成一组宏，宏负责编译期等级过滤，输出通过
一个小型注册端口转发到工程注册的后端。支持全局等级控制和文件级等级控制，
被过滤掉的日志在编译期完全消失。

## 用途

- 屏蔽不同平台打印系统的差异：业务代码只写 `kj_log_i()`、`kj_log_d()` 等，
  由配置头决定最终输出到哪里。
- 编译期裁剪日志：低于文件级或全局等级的日志不产生代码、不产生字符串常量，
  参数也不会被求值。
- 每个源文件可以定义自己的标签和等级上限。
- 断言输出复用同一个打印后端，不需要单独适配。

## 快速开始

```c
/* 必须在包含 kj_log.h 之前定义，未定义时使用下面的默认值 */
#define KJ_LOG_TAG "wifi"
#define KJ_LOG_LVL KJ_LOG_LVL_INFO

#include "kj_log.h"

void demo(int value)
{
    kj_log_i("connected, value=%d", value); /* 输出 */
    kj_log_d("detail=%d", value);           /* INFO 级别下被编译掉，value 不会被求值 */
}
```

默认配置下输出格式为（数值为 `KJ_LOG_LVL_*` 等级值）：

```text
[3][wifi]connected, value=42
```

组件由宏接口和端口源文件组成，编译时把 `src/kj_log_port.c` 一起编译，并把
`include/` 和 `config/` 加入头文件搜索路径：

```sh
cc -I components/kj_log/include -I components/kj_log/config \
   components/kj_log/src/kj_log_port.c ...
```

使用 CMake 时：

```cmake
add_subdirectory(components/kj_log)
target_link_libraries(your_target PRIVATE kj_log)
```

## 接口

契约头：`include/kj_log.h`

| 宏 | 说明 |
| --- | --- |
| `kj_log_a(...)` | ASSERT 等级，使用文件级 `KJ_LOG_TAG` |
| `kj_log_e(...)` | ERROR 等级 |
| `kj_log_w(...)` | WARN 等级 |
| `kj_log_i(...)` | INFO 等级 |
| `kj_log_d(...)` | DEBUG 等级 |
| `kj_log_v(...)` | VERBOSE 等级 |
| `kj_log_x_tag(tag, ...)` | 显式标签版本，`x` 为 `a/e/w/i/d/v` |
| `kj_log_hexdump(width, buf, size)` | 十六进制转储；有效等级达到 DEBUG 才展开 |
| `kj_log_hexdump_tag(tag, width, buf, size)` | 显式标签的十六进制转储 |
| `KJ_ASSERT(expr)` | 断言；条件为假时打印位置并执行配置的停机动作 |

所有日志宏都至少需要一个参数（格式串）：

```c
kj_log_i("hello");        /* 合法 */
kj_log_i("x=%d", x);      /* 合法 */
kj_log_i();               /* 非法：C99 可变参数宏需要一个格式串 */
```

等级常量（数值越小越严重）：

| 常量 | 值 |
| --- | --- |
| `KJ_LOG_LVL_ASSERT` | 0 |
| `KJ_LOG_LVL_ERROR` | 1 |
| `KJ_LOG_LVL_WARN` | 2 |
| `KJ_LOG_LVL_INFO` | 3 |
| `KJ_LOG_LVL_DEBUG` | 4 |
| `KJ_LOG_LVL_VERBOSE` | 5 |

另有 `KJ_LOG_FILTER_LVL_SILENT`（等于 ASSERT）、`KJ_LOG_FILTER_LVL_ALL`
（等于 VERBOSE）和 `KJ_LOG_LVL_TOTAL_NUM`（6）。

## 等级过滤

过滤完全在编译期完成。一条日志展开为输出调用，必须同时满足三个条件：

1. `KJ_LOG_CONFIG_OUTPUT_ENABLE != 0`；
2. 日志等级 `<= KJ_LOG_LVL`（文件级上限）；
3. 日志等级 `<= KJ_LOG_CONFIG_OUTPUT_LVL`（全局上限）。

实际可输出的最高等级是 `KJ_LOG_LVL` 和 `KJ_LOG_CONFIG_OUTPUT_LVL` 中较小的
那个。不满足条件的日志宏展开为 `((void)0)`，因此：

- 不产生任何代码；
- 格式串和参数不会进入字符串表；
- 参数表达式不会被求值，参数里的函数调用和自增都不会发生。

`KJ_LOG_TAG` 和 `KJ_LOG_LVL` 必须在包含 `kj_log.h` **之前**定义。一个翻译
单元只能有一组文件级标签和等级；由于头文件有 include guard，同一个翻译单元
第一次包含 `kj_log.h` 时看到的定义即最终生效的定义。需要不同标签时使用
`kj_log_i_tag(tag, ...)` 这类显式标签形式；需要不同文件级等级时，把代码放到
不同源文件中。

## 配置

契约头与配置头分离：

```text
include/kj_log.h                 契约：等级常量、日志宏
config/kj_log_config.h           组件自带默认配置，参与构建与测试
config/kj_log_config_template.h  模板：复制成你自己的 kj_log_config.h
```

所有配置宏都带 `#ifndef` 保护，可以在包含 `kj_log.h` 之前预定义覆盖，也可以
通过 `-D` 传入。

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_LOG_CONFIG_OUTPUT_ENABLE` | `1` | 总开关；`0` 时所有日志宏展开为空 |
| `KJ_LOG_CONFIG_OUTPUT_LVL` | `KJ_LOG_LVL_VERBOSE` | 全局等级上限 |
| `KJ_LOG_CONFIG_ASSERT_ENABLE` | `1` | `1` = 启用 `KJ_ASSERT()`；`0` = 展开为空 |
| `KJ_LOG_CONFIG_ASSERT_HALT()` | 死循环 | 断言失败后的停机动作 |
| `KJ_LOG_CONFIG_NEWLINE_SIGN` | `"\n"` | 默认输出宏追加到格式串末尾的换行符 |
| `KJ_LOG_CONFIG_OUTPUT(...)` | 合并前缀后转发 | 把 `[level][tag]` 和换行合并进格式串，再转发到 `kj_log_set_output()` 注册的后端 |
| `KJ_LOG_CONFIG_HEXDUMP(...)` | 端口转发 | 转发到 `kj_log_set_hexdump()` 注册的后端 |

实际使用时，把 `kj_log_config_template.h` 复制为 `kj_log_config.h` 放到自己的
工程中，并保证该目录在 include 路径中优先于组件自带的 `config/`。

## 适配打印系统

推荐通过端口注册后端：

```c
#include "kj_log_port.h"

static void console_output(uint8_t level, const char *tag, const char *fmt,
                           va_list ap)
{
    (void)level;
    my_console_write(tag, fmt, ap);
}

static void console_hexdump(const char *tag, size_t width,
                            const uint8_t *buf, size_t size)
{
    my_dump(tag, width, buf, size);
}

void log_init(void)
{
    kj_log_set_output(console_output);
    kj_log_set_hexdump(console_hexdump);
}
```

默认配置在 `KJ_LOG_CONFIG_OUTPUT()` 展开时就把等级、标签和换行合并进格式串，
后端收到的 `fmt` 形如 `"[3][wifi]value=%d\n"`，直接用 `vsnprintf(fmt, ap)`
就能得到完整一行；`level` 和 `tag` 参数仍然保留，便于按等级分流或记录元数据。
后端不需要再单独拼接等级、标签或换行。未注册后端时日志静默丢弃。
`KJ_ASSERT()` 也通过同一个输出后端打印，不需要单独适配。

也可以覆盖 `KJ_LOG_CONFIG_OUTPUT` 直接绑定自己的打印系统。它的调用约定是：

```c
KJ_LOG_CONFIG_OUTPUT(level, tag, fmt, ...)
```

- `level`：`KJ_LOG_LVL_*`；
- `tag`：日志标签字符串；
- `fmt`：printf 风格的格式串（默认配置要求为字符串字面量以便拼接前缀）；
- `...`：格式串对应的参数，可以为空。

不传 `__FILE__` / `__func__` / `__LINE__`，避免每个日志点生成额外字符串常量。
例如按等级分流到不同控制台：

```c
#define KJ_LOG_CONFIG_OUTPUT(level, tag, fmt, ...) \
    do \
    { \
        if ((level) <= KJ_LOG_LVL_WARN) \
        { \
            my_error_console(tag, "[%d][%s]" fmt KJ_LOG_CONFIG_NEWLINE_SIGN, \
                             (int)(level), (tag), ##__VA_ARGS__); \
        } \
        else \
        { \
            my_debug_console(tag, "[%d][%s]" fmt KJ_LOG_CONFIG_NEWLINE_SIGN, \
                             (int)(level), (tag), ##__VA_ARGS__); \
        } \
    } while (0)
```

十六进制转储通过 `KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size)` 覆盖，具体格式
由后端决定。例如：

```text
wifi:
0000:  DE AD BE EF
0004:  01 02 03 04
```

目标平台已有专用转储接口时，可以直接转调：

```c
#define KJ_LOG_CONFIG_HEXDUMP(tag, width, buf, size) \
    platform_dump(tag, (width), (buf), (size))
```

## 编译器支持

组件要求 C99 或更新标准。为支持无额外格式参数的日志调用（如
`kj_log_i("hello")`），默认配置宏使用常见的 `##__VA_ARGS__` 写法删除空
可变参数前的逗号；GCC / Clang / ARM Compiler 5 和 6 均支持。严格
`-std=c99 -pedantic` 下该写法会给出扩展告警，如需消除可覆盖
`KJ_LOG_CONFIG_OUTPUT` 或改用 C23 的 `__VA_OPT__`。

| 编译器 | 支持情况 |
| --- | --- |
| GCC / Clang | 支持，`-std=c99` 通过 |
| ARM Compiler 6（armclang） | 支持 |
| ARM Compiler 5（armcc） | 支持，使用 `--c99` |

## 资源占用

- 端口源文件只有两个静态函数指针，不使用动态内存。
- 参与编译的日志宏展开为一次端口调用，代码体积取决于所选后端。
- 被等级过滤掉的日志不产生任何代码和数据。
- 栈占用取决于后端实现；端口本身不引入局部数组或递归。
- 线程安全由注册的后端决定；端口不做加锁。

## 限制

- 等级控制是编译期的，不支持运行时修改过滤等级。
- 一个翻译单元只能有一组 `KJ_LOG_TAG`/`KJ_LOG_LVL`；它们必须在第一次包含
  `kj_log.h` 之前定义。
- 日志宏至少要提供格式串，不能写出 `kj_log_i()` 这样的空调用。
- 端口本身不定义输出格式；默认配置只合并 `[level][tag]` 前缀和换行，
  时间戳、等级名、颜色等仍由注册的后端决定。日志宏不传源文件、函数名和行号。
- 默认配置的格式串需要是字符串字面量，以便与前缀和换行拼接；覆盖
  `KJ_LOG_CONFIG_OUTPUT` 可以支持运行期格式串。
- 同一时刻只保留一个输出后端和一个转储后端；需要多通道分发时，由后端内部
  实现。
- 未注册后端时日志静默丢弃，不报错也不回退到 `printf`。
- `KJ_ASSERT()` 默认执行死循环停机；在需要恢复的系统中应把
  `KJ_LOG_CONFIG_ASSERT_HALT()` 替换为复位或异常处理。
- 十六进制转储的门控等级固定为 DEBUG；有效等级低于 DEBUG 时整条语句被移除。
- 组件不提供日志缓冲区、异步输出或文件轮转，这些能力应由后端实现。

## 测试

```sh
python test_util/kjtest.py run -c kj_log --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- 共 7 个测试可执行文件、35 个 Unity 用例：
  - `test/test_log.c`（6 项）：默认配置。检查默认标签、默认全局等级、等级常量、
    六个等级宏和显式标签宏的参数只求值一次、默认十六进制转储可编译、断言为真
    时继续执行。
  - `test/test_log_file_level.c`（4 项）：文件级等级为 WARN。ASSERT/ERROR/WARN
    输出，INFO/DEBUG/VERBOSE 被编译掉且参数不求值；显式标签宏遵循同一过滤；
    等级不到 DEBUG 时十六进制转储被移除。
  - `test/test_log_global_level.c`（4 项）：文件请求 VERBOSE，全局上限为 INFO。
    验证实际输出等级取两者较小值，DEBUG/VERBOSE 和十六进制转储被移除。
  - `test/test_log_backend.c`（6 项）：输出后端契约。验证等级、标签和格式化
    文本完整转发；六个等级映射正确；显式标签生效；十六进制转储参数完整；
    断言失败通过同一后端打印后继续执行。
  - `test/test_log_disabled.c`（6 项）：`KJ_LOG_CONFIG_OUTPUT_ENABLE = 0`。
    所有日志宏和显式标签宏展开为空、参数不求值；十六进制转储被移除；断言仍然
    检查条件，但不再打印。
  - `test/test_log_assert_off.c`（3 项）：`KJ_LOG_CONFIG_ASSERT_ENABLE = 0`。
    `KJ_ASSERT()` 展开为空，条件表达式不被求值。
  - `test/test_log_port.c`（6 项）：输出端口。验证空后端丢弃、注册后转发
    等级/标签/文本、默认格式把 `[level][tag]` 与换行合并且支持空格式参数和
    显式标签、注销后停止、十六进制转储注册与注销。

测试通过 `test/log_capture.c` 记录后端收到的参数，不依赖平台打印系统。

## 原理说明

`kj_log.h` 在定义等级常量后包含配置头，然后根据 `KJ_LOG_OUTPUT_ENABLED(level)`
为每个等级选择两种定义之一：

```c
#if KJ_LOG_OUTPUT_ENABLED(KJ_LOG_LVL_INFO)
#define kj_log_i(...) \
    KJ_LOG_CONFIG_OUTPUT(KJ_LOG_LVL_INFO, KJ_LOG_TAG, __VA_ARGS__)
#else
#define kj_log_i(...) ((void)0)
#endif
```

`KJ_LOG_OUTPUT_ENABLED()` 把总开关、文件级上限和全局上限组合成一个常量表达式，
因此过滤结果在预处理阶段就确定了。启用时，日志宏只做参数转发，不产生中间变量
和函数调用；具体输出由 `kj_log` 端口注册的后端决定。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-04 | 初始版本：纯宏日志接口，默认 printf 后端，全局与文件级编译期等级过滤，可注入输出/转储/断言停机后端 |
| 0.2.0 | 2026-11-29 | 新增 `kj_log_port` 注册端口和源文件：默认输出转发到已注册后端，未注册时静默丢弃；common 不依赖上层 |
| 0.3.0 | 2026-11-29 | 输出后端签名去掉 `file` / `func` / `line` 参数，减少每个日志点的字符串常量和调用参数 |
| 0.4.0 | 2026-11-29 | 断言宏 `KJ_LOG_ASSERT` 更名为 `KJ_ASSERT`，内部打印宏同步为 `KJ_ASSERT_PRINT` |
| 0.5.0 | 2026-12-24 | 默认配置在输出宏中把 `[level][tag]` 与换行合并进格式串，后端直接展开即可得到完整一行 |
