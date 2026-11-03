# test_util

kj_sdk 的 host 端测试框架。基于 [Unity](https://github.com/ThrowTheSwitch/Unity) 与 CMake/CTest，
提供统一的编译、执行和报告生成流程。

整个 `test_util/` 目录可以原样复制到任意工程中使用，不依赖网络。

## 环境要求

- Python 3.11+（使用标准库 `tomllib`，无第三方依赖）
- CMake 3.23+
- GCC 或 Clang（Windows 使用 MinGW GCC；Linux 使用系统 GCC/Clang）
- 构建工具：Ninja、`mingw32-make` 或 `make` 任意一种
- 不支持 MSVC，不支持 C++ 实现的待测模块

## 快速开始

```sh
# 运行配置中发现的全部待测组件
python test_util/kjtest.py

# 只运行某个待测组件
python test_util/kjtest.py run -c kj_crc16

# 只运行某个测试可执行文件
python test_util/kjtest.py run -t test_crc16

# 查看发现了哪些待测组件、各有多少测试
python test_util/kjtest.py list

# 运行本工具自身的端到端测试
python test_util/kjtest.py selftest
```

也可以使用包装脚本：`test_util/kjtest`（POSIX sh）或 `test_util/kjtest.cmd`（Windows）。

在 VS Code 中，可以通过 `Terminal > Run Task...` 运行以下任务：

- `kjtest: run all tests`：一键运行全部测试
- `kjtest: list tests`：一键列出所有待测组件及其测试数量

`test_util/examples/kj_crc16/` 是自带的接入示例，可直接参考。

## 配置

配置文件：`test_util/kj_test.toml`。所有相对路径都相对于 `test_util/` 解析，
与当前工作目录无关。

```toml
[components]
# 扫描这些目录的直接子目录；子目录含 CMakeLists.txt 即视为待测组件
roots = ["../components", "examples"]
# 显式指定待测组件目录，不扫描；roots 可以为空，只用 dirs
dirs = []
# 按待测组件名排除
exclude = []

[build]
# 空 = 自动探测：Ninja -> MinGW Makefiles -> Unix Makefiles
generator = ""
build_dir = "build"
jobs = 0                  # 0 = CPU 核数
warnings_as_errors = true

[report]
output_dir = "output"
keep_runs = 10            # 保留最近 N 次时间戳目录，0 = 不清理
```

把 `test_util/` 复制到别的工程后，只需要修改 `roots` / `dirs`，即可让工具找到
你的待测组件。

## CLI

```text
kjtest run     [默认子命令]
kjtest list
kjtest clean
kjtest selftest
```

`run` 参数：

| 参数 | 说明 |
| --- | --- |
| `-c/--component NAME` | 只运行指定待测组件，可重复 |
| `-t/--test NAME` | 只运行指定测试；可用 `test_name` 或 `component/test_name` |
| `--root DIR` | 本次追加扫描根目录 |
| `--dir DIR` | 本次追加显式待测组件目录 |
| `--report-dir MODE\|PATH` | `output`（默认）、`component` 或任意目录 |
| `-j/--jobs N` | 并行编译与测试数，0 = CPU 核数 |
| `--clean` | 配置前清空构建目录 |
| `-v/--verbose` | 打印执行的完整命令 |
| `--` | 其后参数原样传给 `ctest` |

退出码：

- `0`：全部通过
- `1`：存在测试失败
- `2`：配置、参数或编译错误

`list` 会配置工程并列出待测组件、测试数量、来源（scan/explicit）和绝对路径。
`clean` 删除构建目录；`clean --all` 同时删除报告输出目录。

## 待测组件如何接入

### 1. 目录位置

把待测组件放在 `roots` 的某个子目录下，或通过 `dirs` 直接指定目录。
test_util 不约束待测组件内部的目录结构，源码如何组织由待测组件自己决定。

### 2. 提供 CMakeLists.txt

待测组件根目录需要有一个 `CMakeLists.txt`，test_util 会通过 `add_subdirectory()`
将它引入。该文件需要同时完成两件事：

```cmake
# 1) 原生建库：外部工程 add_subdirectory 后可直接链接、交叉编译
add_library(kj_crc16 STATIC src/crc16.c)
target_include_directories(kj_crc16 PUBLIC include config)

# 2) 仅在 test_util 构建时注册测试
if(KJ_TEST_UTIL)
    kj_add_test(test_crc16
        SOURCES test/test_crc16.c
        LIBS    kj_crc16
    )
endif()
```

### 3. 约定

- `KJ_TEST_UTIL` 由 test_util 在引入待测组件前设为 `ON`；外部工程不会定义它，
  因此测试段不会被编译，也不会去找 Unity。
- 待测组件的 `CMakeLists.txt` 是“片段”：不要写 `project()` / `cmake_minimum_required()`，
  不能单独 configure；由宿主工程负责工程级设置。
- `kj_add_test(<test_name> SOURCES ... [LIBS ...] [INCLUDE_DIRS ...] [DEFINES ...] [COMPILE_OPTIONS ...])`
  为每个测试源文件生成一个可执行文件，并注册为 CTest 测试。
- 待测组件名取自其目录名；CTest 测试名为 `<目录名>/<test_name>`，
  同时附带同名标签，便于 CLI 按待测组件筛选。
- 默认一个测试源文件一个可执行文件、一个 CTest 测试项，进程间状态隔离。
- 组件可以依赖 `components/` 下的其它组件，但依赖由组件自己的
  `CMakeLists.txt` 处理（例如 `if(NOT TARGET kj_queue) add_subdirectory(...)`），
  不要依赖 test_util 的配置。依赖组件的测试会随 `add_subdirectory` 一并注册；
  test_util 发现同名 target 已存在时会跳过该组件，避免重复添加。
- 组件依赖不允许成环。

## 报告

- 默认写入 `test_util/output/<yyyy-mm-dd_HHMMSS>/summary.md` 和 `junit.xml`，
  并同步一份到 `test_util/output/latest/`。
- `--report-dir component`：把每个待测组件的 `test_report.md` 与 `test_report.xml`
  写入该待测组件的目录，覆盖式更新，便于随待测组件一起提交。
- `--report-dir <路径>`：全部写入指定目录。
- 无论测试通过还是失败都会生成报告；编译/配置失败时也会在 output/指定目录
  写入带错误输出的 `summary.md`。

## 目录布局

```text
test_util/
├── kjtest.py                 # CLI 入口
├── kjtest / kjtest.cmd       # 包装脚本
├── kj_test.toml              # 配置
├── CMakeLists.txt            # 测试工程顶层
├── cmake/kj_test_util.cmake  # kj_add_test()
├── third_party/unity/        # vendored Unity 2.6.0
├── examples/kj_crc16/        # 接入示例
├── tests/                    # selftest
├── output/                   # 运行时生成
└── build/                    # 运行时生成
```

## 编码

全链路统一使用 UTF-8，不使用 GBK。CLI 输出与报告使用英文，文档与代码注释使用中文。

## 本期边界

- 只做 PC host 测试，不支持片上执行。
- 待测模块需为纯软件实现；本期不内置 mock/fake 生成能力（未来扩展）。
- 不做代码覆盖率（未来可选接入 gcovr/lcov）。
- 不支持 C++ 实现的待测模块、不支持 MSVC。

## 第三方

`third_party/unity/` 为 [ThrowTheSwitch/Unity](https://github.com/ThrowTheSwitch/Unity)
2.6.0 的 vendored 副本，遵循其 MIT 许可证，详见 `third_party/unity/LICENSE.txt`。
