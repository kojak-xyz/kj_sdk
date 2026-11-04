# lwrb

轻量环形缓冲区，第三方组件 [LwRB](https://github.com/MaJerle/lwrb) v3.2.0
（Tilen MAJERLE，MIT）。组件只做 CMake 构建封装和配置整理，**没有修改上游
实现**。

## 目录结构

```text
components/kj_third_part/lwrb/
├── CMakeLists.txt
├── lwrb.c
├── lwrb.h
├── lwrb_ex.c
├── config/
│   ├── lwrb_config.h
│   └── lwrb_config_template.h
└── test/
    ├── test_lwrb.c
    └── test_lwrb_ex.c
```

## 对上游的改动

`lwrb.h` 原来硬编码：

```c
#define LWRB_DISABLE_ATOMIC 1
```

改为：

```c
#include "lwrb_config.h"
```

除此之外，`lwrb.c`、`lwrb.h`、`lwrb_ex.c` 与上游文件一致。

## CMake

```cmake
add_subdirectory(components/kj_third_part/lwrb)
target_link_libraries(app PRIVATE lwrb)
```

| target | 类型 | 说明 |
| --- | --- | --- |
| `lwrb` | STATIC | 默认构建，不编译 `lwrb_ex.c` 中的扩展函数 |
| `lwrb_dev` | STATIC | `LWRB_CONFIG_DEV=1`，包含 `lwrb_overwrite`、`lwrb_move` |

头文件包含方式：

```c
#include "lwrb.h"      /* 推荐 */
#include "lwrb/lwrb.h" /* 同样支持，上游源文件使用这种写法 */
```

## 配置

`config/lwrb_config.h`：

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `LWRB_CONFIG_DISABLE_ATOMIC` | `1` | `1` = 不使用 C11 原子操作；`0` = 使用 `<stdatomic.h>` |
| `LWRB_CONFIG_DEV` | `0` | `1` = 编译 `lwrb_ex.c` 中的 `lwrb_overwrite`、`lwrb_move` |

所有宏都带 `#ifndef` 保护，可以通过 `-D` 或在包含 `lwrb.h` 之前覆盖。

`LWRB_CONFIG_DISABLE_ATOMIC=0` 需要工具链完整支持 C11 原子操作。默认值保持
上游在嵌入式目标上的行为，同时兼容 C99。

需要固定配置时，把 `lwrb_config_template.h` 复制为 `lwrb_config.h` 放到自己的
工程中，并保证该目录在 include 路径中优先于组件的 `config/`。

## 使用示例

```c
#include "lwrb.h"

static uint8_t m_storage[64];
static lwrb_t m_rb;

void demo(void)
{
    char out[16];

    lwrb_init(&m_rb, m_storage, sizeof(m_storage));
    lwrb_write(&m_rb, "hello", 5);
    lwrb_read(&m_rb, out, sizeof(out));
}
```

## 编译告警

默认配置下可以用 `-Wall -Wextra -Werror` 编译通过。

## 测试

```sh
python test_util/kjtest.py run -c lwrb --report-dir component
```

- 2 个测试可执行文件、11 个 Unity 用例：
  - `test/test_lwrb.c`（7 项）：初始化与释放、读写、写满、peek/skip、线性块、
    事件回调、`lwrb_write_ex`。
  - `test/test_lwrb_ex.c`（4 项）：`LWRB_CONFIG_DEV=1` 时的覆盖写和缓冲区搬移。
- 测试报告：`test_report.md`、`test_report.xml`。

## 限制

- 组件不修复上游实现的问题。
- 默认关闭 C11 原子操作，多任务环境下的并发安全需要调用方自行保证。
- 默认不编译 `lwrb_overwrite`、`lwrb_move`，需要时链接 `lwrb_dev` 或定义
  `LWRB_CONFIG_DEV=1`。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-04 | 初始版本：lwrb v3.2.0，配置头，`lwrb`/`lwrb_dev` 两个 target，host 测试 |
