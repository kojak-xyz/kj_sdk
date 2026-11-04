# openfsm

简单的状态机组件，第三方实现（schips，MIT，2019-05-27）。单头文件、所有函数
为 `static inline`，组件只做 CMake 构建封装，**没有修改上游实现**，也没有需要
剥离的配置项。

## 目录结构

```text
components/kj_third_part/openfsm/
├── CMakeLists.txt
├── openfsm.h
├── LICENSE
└── test/
    └── test_openfsm.c
```

## CMake

```cmake
add_subdirectory(components/kj_third_part/openfsm)
target_link_libraries(app PRIVATE openfsm)
```

`openfsm` 是 INTERFACE target，只导出头文件路径：

```c
#include "openfsm.h"         /* 推荐 */
#include "openfsm/openfsm.h" /* 同样支持 */
```

## 使用示例

```c
#include "openfsm.h"

static void *funct_idle(void *arg)
{
    set_next_state((FSM *)arg, state_run);
    return NULL;
}

static Procedure m_procedures[] = {funct_idle, funct_run};
static FSM m_fsm;

void demo(void)
{
    set_procedures(&m_fsm, m_procedures);
    set_default_state(&m_fsm, state_idle);
    reset_state_machine(&m_fsm);

    run_state_machine_once(&m_fsm);
}
```

注意：`reset_state_machine()` 之后、首次 `run_state_machine_once()` 之前，
`get_curr_state()` 返回 `-1`，表示当前状态尚未确定。

## 编译告警

`openfsm.h` 在 64 位 host 上会有指针与 32 位整数互转的告警
（`-Wpointer-to-int-cast`、`-Wint-to-pointer-cast`）。实现不能修改，使用方如
开启 `-Werror`，需要在包含该头文件时关闭这两类告警。组件测试就是这样处理的。

## 测试

```sh
python test_util/kjtest.py run -c openfsm --report-dir component
```

- 1 个测试可执行文件、6 个 Unity 用例：状态推进、状态查询、复位、错误标志、
  空指针保护和数据域。
- 测试报告：`test_report.md`、`test_report.xml`。

## 限制

- 组件不修复上游实现的问题。
- 状态值直接作为函数表下标，必须从 0 开始连续编号，且不做越界检查。
- `run_state_machine_once()` 依赖 `set_procedures()` 已设置有效的函数表。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-04 | 初始版本：引入 openfsm 单头文件实现，CMake INTERFACE target，host 测试 |
