# nr_micro_shell

微型命令行 shell，第三方实现（Ji Youzhou，MIT，V0.1）。组件只做 CMake 构建
封装和配置整理，**没有修改上游实现**。

## 目录结构

```text
components/kj_third_part/nr_micro_shell/
├── CMakeLists.txt
├── LICENSE
├── inc/
├── src/
├── compat/
│   └── sihoo_auxiliary.h
├── config/
│   ├── nr_micro_shell_config.h
│   └── nr_micro_shell_config_template.h
└── test/
    ├── test_nr_micro_shell.c
    └── test_nr_micro_shell_parser.c
```

## 对上游的改动

上游源码无条件包含 `"sihoo_auxiliary.h"` 并使用 `RETENTION_DEF`。为了让源码
保持原样，`compat/sihoo_auxiliary.h` 提供最小兼容头，`RETENTION_DEF` 默认展开
为空。这个目录只对本库源文件可见，不会影响使用方的 include 路径。

上游原始配置头依赖 RT-Thread 和 sihoo 目标工程，没有复制；改用
`config/nr_micro_shell_config.h` 中的可移植默认值。

## CMake

```cmake
add_subdirectory(components/kj_third_part/nr_micro_shell)
target_link_libraries(app PRIVATE nr_micro_shell)
```

| target | 类型 | 说明 |
| --- | --- | --- |
| `nr_micro_shell` | STATIC | 默认配置，命令通过 `NR_SHELL_CMD_EXPORT()` 导出 |
| `nr_micro_shell_static` | STATIC | `NR_SHELL_CONFIG_USING_EXPORT_CMD=0`，使用调用方的 `static_cmd[]` |

## 配置

`config/nr_micro_shell_config.h`：

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `NR_ANSI_LINE_SIZE` | `100` | 命令行缓冲区大小 |
| `NR_SHELL_USER_NAME_MAX_LENGTH` | `30` | 用户名最大长度 |
| `NR_SHELL_CMD_NAME_MAX_LENGTH` | `12` | 命令名最大长度 |
| `NR_SHELL_CMD_LINE_MAX_LENGTH` | `NR_ANSI_LINE_SIZE` | 单条命令行最大长度 |
| `NR_SHELL_CMD_PARAS_MAX_NUM` | `10` | 最大参数个数 |
| `NR_SHELL_MAX_CMD_HISTORY_NUM` | `3` | 历史命令条数 |
| `NR_SHELL_CMD_HISTORY_BUF_LENGTH` | `253` | 历史命令缓冲区字节数 |
| `NR_SHELL_USER_NAME` | `"nr>"` | 提示符 |
| `NR_SHELL_END_OF_LINE` | `0` | `0` = `\n`，`1` = `\r`，`2` = `\r\n` |
| `NR_SHLL_FULL_ANSI` | `1` | 是否使用完整 ANSI 控制序列 |
| `NR_SHELL_SHOW_LOG` | 未定义 | 定义后显示启动 logo |
| `NR_SHELL_CONFIG_USING_EXPORT_CMD` | `1` | `1` = section 导出命令；`0` = `static_cmd[]` |
| `shell_printf` | `printf` | shell 输出接口 |
| `shell_printf_nl(...)` | 输出后追加 `\r\n` | 上游配置中的便捷宏，库内部未使用 |
| `ansi_show_char(x)` | `putchar((int)(x))` | 单字符输出接口 |

所有宏都带 `#ifndef` 保护。需要换到平台打印接口时，在包含
`nr_micro_shell.h` 之前覆盖：

```c
#define shell_printf my_console_printf
#define ansi_show_char(x) my_uart_putc((x))
#include "nr_micro_shell.h"
```

或者把 `nr_micro_shell_config_template.h` 复制成自己的
`nr_micro_shell_config.h`，放在 include 路径中优先于组件的 `config/`。

## 命令导出方式

默认使用上游的 `NR_SHELL_CMD_EXPORT()`：

```c
#include "nr_micro_shell.h"

static void cmd_hello(char argc, char *argv)
{
    (void)argc;
    (void)argv;
    shell_printf("hello\r\n");
}
NR_SHELL_CMD_EXPORT(hello, cmd_hello);
```

这种方式依赖链接器把 `.rodata_keep.nr_shell_cmd*` 段按名称顺序排布，通常需要
目标工程的链接脚本配合。在 PC 或没有段排序保证的工具链上，应使用
`NR_SHELL_CONFIG_USING_EXPORT_CMD=0`，由调用方提供 `static_cmd[]`：

```c
const static_cmd_st static_cmd[] =
{
    {"hello", cmd_hello, "print hello"},
    {"", NULL, NULL},
};
```

然后链接 `nr_micro_shell_static`，或在自己的构建中定义
`NR_SHELL_CONFIG_USING_EXPORT_CMD=0`。

> 导出模式下如果没有任何命令，`nr_cmd_start_add` 会指向 `_nr_cmd_start_`
> 之后的内存，命令查找可能越界。使用导出模式时应至少导出一条命令，并确认
> 链接器段排布符合上游约定。

## 初始化

```c
#include "nr_micro_shell.h"

void demo(void)
{
    shell_init();          /* 初始化 nr_ansi 和 nr_shell，并打印提示符 */
    shell('a');            /* 每收到一个字符调用一次 */
    shell('\n');           /* 回车后解析当前命令行 */
}
```

## 编译告警

上游代码没有按 `-Wall -Wextra` 维护，组件在编译该库时使用 `-w` 关闭告警，
避免 `-Werror` 构建失败；使用方自己的代码不受影响。

## 测试

```sh
python test_util/kjtest.py run -c nr_micro_shell --report-dir component
```

- 2 个测试可执行文件、12 个 Unity 用例：
  - `test/test_nr_micro_shell.c`（7 项）：默认配置、全局实例、命令历史增删查、
    历史回卷、`_shell_init`、ANSI 行编辑。
  - `test/test_nr_micro_shell_parser.c`（5 项）：`static_cmd[]` 模式下的命令
    解析、无参数命令、未知命令、超长命令和重复历史抑制。
- 测试报告：`test_report.md`、`test_report.xml`。

## 限制

- 组件不修复上游实现的问题。
- 导出模式依赖链接器段排序；不确定时使用 `static_cmd[]` 模式。
- 命令行长度、参数个数和历史深度都是编译期常量。
- 组件只提供 shell 解析和行编辑，不包含串口驱动或 RTOS 线程适配。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-04 | 初始版本：引入 nr_micro_shell，可移植配置头，兼容头，两种命令表 target，host 测试 |
