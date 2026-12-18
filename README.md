# kj_sdk

面向单片机（裸机与 FreeRTOS）的 C99 组件库。每个组件都是独立的构建单元，可以
单独复制、单独引入、单独测试，也可以按需组合。

自有组件不依赖动态内存，存储区和控制块由调用方提供；契约头与配置头分离；
线程安全属性在契约头中标注。第三方实现保持上游原样，只增加 CMake 封装和配置
整理。

## 设计原则

- **C99**，目标工具链为 ARMCC 5（非 GNU）、armclang（ARM Compiler 6）、GCC、Clang。
- **无动态内存**：自有组件不调用 `malloc/free`，所需存储由调用方传入。
- **契约与配置分离**：接口头文件不包含可配置项，配置集中在 `config/`，每个宏都有
  `#ifndef` 保护，并提供配置模板。
- **组件可独立引入**：组件之间的依赖由组件自己的 `CMakeLists.txt` 处理，调用方只需
  `add_subdirectory()` 后链接目标。
- **允许依赖，不允许成环**：依赖关系见下表。
- **测试随组件走**：每个组件都附带测试和测试报告，host 端一键编译运行。

## 目录结构

```text
kj_sdk/
├── components/              # 自有组件，每个子目录一个组件
│   └── kj_third_part/       # 第三方组件的构建封装
├── test_util/               # host 端测试框架（可整体复制到其他工程）
├── tools/                   # 开发辅助工具（kjlint）
├── CLAUDE.md                # 编码规范与协作约定
├── LICENSE                  # MIT
└── README.md
```

> `unfiled/` 是本地未整理的参考实现，已加入 `.gitignore`，不属于仓库内容。

## 组件一览

### 自有组件

| 组件 | 类型 | 说明 | 依赖 |
| --- | --- | --- | --- |
| [kj_common](components/kj_common/Readme.md) | 纯头文件 | 统一错误码 `kj_ret_t`、编译器差异抽象、通用宏 | — |
| [kj_log](components/kj_log/Readme.md) | 纯头文件 | 宏日志接口，编译期裁剪，可重定向到任意打印后端 | — |
| [kj_dlink](components/kj_dlink/Readme.md) | 纯头文件 | 侵入式双向循环链表，O(1) 插入、摘除与拼接 | kj_common |
| [kj_queue](components/kj_queue/Readme.md) | 静态库 | 定长队列，裸机环形缓冲 / FreeRTOS 静态队列双实现 | kj_common |
| [kj_pool](components/kj_pool/Readme.md) | 静态库 | 定长内存池，裸机 / FreeRTOS 双实现 | kj_common |
| [kj_event](components/kj_event/Readme.md) | 静态库 | 事件总线，按主题与事件号订阅，可选跨板转发 | kj_common、kj_queue |
| [kj_pt](components/kj_pt/Readme.md) | 静态库 | 基于 protothread 的协程调度器，无独立协程栈 | kj_common、kj_dlink、kj_queue、kj_pool |
| [kj_timestamp](components/kj_timestamp/Readme.md) | 静态库 | 计时器可注册的耗时测量、软延时与 UTC/日历换算 | kj_common |
| [kj_things_model](components/kj_things_model/Readme.md) | 静态库 | 极受限 MCU 物模型协议栈（直连 v1：属性/方法/事件/通道 bulk） | kj_common |

`kj_queue`、`kj_pool`、`kj_event`、`kj_pt` 通过配置头在裸机实现和 FreeRTOS 实现之间
切换，上层接口不变。

### 第三方组件

位于 [components/kj_third_part](components/kj_third_part/Readme.md)，保持上游实现
不变，只增加构建封装和调整目录结构：

| 组件 | 版本 | 说明 | 许可证 |
| --- | --- | --- | --- |
| [lwrb](components/kj_third_part/lwrb/Readme.md) | v3.2.0 | 轻量环形缓冲区 | MIT |
| [openfsm](components/kj_third_part/openfsm/Readme.md) | 2019-05-27 | 单头文件状态机 | MIT |
| [nr_micro_shell](components/kj_third_part/nr_micro_shell/Readme.md) | V0.1 | 微型命令行 shell | MIT |

## 快速开始

### 环境要求

- CMake 3.23+
- Python 3.11+（测试框架只使用标准库）
- GCC 或 Clang（不支持 MSVC）
- Ninja、`make` 或 `mingw32-make` 任意一种

### 引入组件

把组件目录加入工程即可，依赖会自动解析：

```cmake
add_subdirectory(path/to/kj_sdk/components/kj_pt)
target_link_libraries(app PRIVATE kj_pt)
```

```c
#include "kj_common.h"
#include "kj_pt.h"
```

需要修改默认配置时，复制组件的 `config/*_config_template.h` 为自己的
`*_config.h`，放在 include 路径中优先于组件的 `config/`。

### 运行测试

```sh
# 编译并运行全部组件测试，报告写入 test_util/output/latest/
python test_util/kjtest.py

# 只测试一个组件
python test_util/kjtest.py run -c kj_pt

# 列出发现的组件与测试数量
python test_util/kjtest.py list

# 把报告写回各组件目录（test_report.md / test_report.xml）
python test_util/kjtest.py run --report-dir component
```

测试只做 host 端运行，不支持片上执行。VS Code 中也可以直接运行
`kjtest: run all tests` 任务。详见 [test_util/readme.md](test_util/readme.md)。

### 代码检查

使用 clang-tidy 检查 `components/` 下的自有组件：

```sh
# 需要先生成 test_util/build/compile_commands.json
python test_util/kjtest.py list

python tools/kjlint.py              # 检查全部自有组件
python tools/kjlint.py --changed    # 只检查相对 HEAD 有改动的组件
python tools/kjlint.py -c kj_pool   # 只检查指定组件
```

第三方组件不参与检查。规则定义在根目录 [.clang-tidy](.clang-tidy)，工具说明见
[tools/readme.md](tools/readme.md)。

## 测试与报告

测试框架基于 [Unity](https://github.com/ThrowTheSwitch/Unity) 2.6.0（vendored）与
CMake/CTest，每个测试源文件生成一个独立可执行文件，进程间状态隔离。

- 运行时报告：`test_util/output/<时间戳>/summary.md` 与 `junit.xml`，并同步到
  `test_util/output/latest/`。
- 组件内报告：加 `--report-dir component` 后写入各组件根目录的
  `test_report.md` / `test_report.xml`，随组件一起提交。

## 编码约定

- 除宏和枚举值外，标识符使用全小写 + 下划线。
- 全局变量前缀 `g_`，文件静态变量前缀 `m_`，局部变量无前缀。
- 一般类型后缀 `_t`，枚举类型后缀 `_e`。
- `if`、`for`、`while` 后的花括号另起一行。
- 文档与注释使用中文，全链路统一 UTF-8。

完整约定见 [CLAUDE.md](CLAUDE.md)，其中的命名规则由 `kjlint` 自动检查。

## 许可证

自有代码使用 [MIT 许可证](LICENSE)。第三方组件和 vendored 的 Unity 同样为 MIT，
版权归各自作者所有，详见各组件的 `LICENSE` 文件与文件头声明。
