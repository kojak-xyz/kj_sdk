# kjlint

`components/` 下自有组件的 clang-tidy 检查工具。规则定义在仓库根目录的
`.clang-tidy`，本工具只负责选择文件、调用 clang-tidy、过滤和汇总结果。

## 环境要求

- Python 3.11+（使用标准库 `tomllib`）
- clang-tidy，并确保能从 `PATH` 找到，或通过 `--clang-tidy` / `CLANG_TIDY` 指定
- 已由 test_util 生成 `test_util/build/compile_commands.json`
  （运行过 `python test_util/kjtest.py list` 即可）

Windows + MinGW GCC 环境建议安装与 MinGW 目标匹配的 clang-tidy。在 MSYS2 的
MINGW64 终端中：

```sh
pacman -S mingw-w64-x86_64-clang-tools-extra
```

本仓库已验证的版本是 LLVM 18.1.8（`clang_tidy-18.1.8-py2.py3-none-win_amd64.whl`
中的独立 `clang-tidy.exe`，无需安装、不修改系统）。解压后通过 `--clang-tidy`
或 `CLANG_TIDY` 指向该可执行文件：

```sh
python tools/kjlint.py --clang-tidy C:/path/to/clang_tidy/data/bin/clang-tidy.exe
```

```sh
# Git Bash
export CLANG_TIDY=C:/path/to/clang_tidy/data/bin/clang-tidy.exe
# cmd.exe
set CLANG_TIDY=C:\path\to\clang_tidy\data\bin\clang-tidy.exe
```

官方 LLVM Windows 安装包默认面向 MSVC，可能找不到 MinGW 的 C 标准库头文件。
如果使用官方安装包，先用单个源文件确认 clang-tidy 能正常解析。

## 用法

```sh
# 检查全部自有组件（测试代码不参与判定）
python tools/kjlint.py

# 只检查一个组件，可重复 -c
python tools/kjlint.py -c kj_pool -c kj_queue

# 只检查相对 HEAD 有改动的组件（含未跟踪文件）
python tools/kjlint.py --changed

# 与指定基线比较
python tools/kjlint.py --changed --base origin/main

# 自动修复；修复模式串行执行，结束后必须人工复核 diff
python tools/kjlint.py --fix -c kj_pool

# 数据库不存在时自动配置
python tools/kjlint.py --configure

# 输出 JSON 之外的纯文本报告到文件
python tools/kjlint.py --output lint_report.txt
```

退出码：

| 退出码 | 含义 |
| --- | --- |
| 0 | 没有发现 |
| 1 | 存在 lint 发现 |
| 2 | 参数、配置、clang-tidy 或编译分析失败 |

## 检查范围

- 只对 `components/` 下、根目录含 `CMakeLists.txt` 的组件执行。
- `components/kj_third_part` 永远排除；该目录内另有 `.clang-tidy` 关闭全部检查，
  避免 IDE 直接打开第三方文件时产生噪声。
- clang-tidy 的 `--header-filter` 只匹配所选组件的 `include/`、`src/`、`config/`。
  `test/` 默认不参与诊断，也不参与 `--fix`，避免 fake 头文件里的命名诊断顺带
  改写生产代码。需要连测试一起看时显式加 `--include-tests`。
- 有生产 `.c` 的组件只分析生产翻译单元。`kj_common`、`kj_log`、`kj_dlink`
  这类纯头文件组件没有自己的生产 `.c`，才退回到测试翻译单元来分析其头文件。
- 同一个源文件的多套配置（例如 `kj_pool` 的默认/FreeRTOS 变体、`kj_event` 的
  默认/远程/主题名称变体）由 clang-tidy 按编译数据库逐条执行，结果按位置和
  检查名去重。

## 命名约定

`.clang-tidy` 中只固化 CLAUDE.md 明确规定的部分：

- 函数、typedef、struct/union 标签、enum 类型、全局变量、文件静态变量、
  局部变量、参数：`lower_case`
- 全局变量前缀 `g_`，文件静态变量前缀 `m_`
- 一般类型后缀 `_t`，枚举类型后缀 `_e`

CLAUDE.md 把宏和枚举值排除在“全小写”要求之外，因此这里不配置
`MacroCase` / `EnumConstantCase`。`kj_log_*`、`kj_dlink_*` 这类小写函数式宏是
有意的 API 风格，不应被 lint 改写。

实现上有两个 clang-tidy 限制：

- clang-tidy 没有“文件静态变量”类别，文件级 `static` 会被归为 `GlobalVariable`。
  配置用 `GlobalVariableIgnoredRegexp: '^m_[a-z0-9_]*$'` 放行 `m_` 名字，因此
  `m_name` 不会被误判为缺 `g_`；但工具无法确认它确实声明为 `static`。
- `StaticVariable` 在 clang-tidy 中指函数内 `static`，属于局部变量，因此只要求
  `lower_case`，不配置 `m_` 前缀。

命名检查只能表达“必须有某前缀”，无法表达“局部变量不得带 `g_`/`m_` 前缀”，
也无法验证 `m_` 变量的 `static` 链接属性。这两点仍需人工 review。

## 检查和修复原则

- 第一优先级是缺陷类检查：`clang-analyzer-*`、`bugprone-*`、`cert-*`。
- `misc-*`、`performance-*`、`portability-*` 用于发现可移植性和资源问题。
- 只启用少量 `readability-*` 检查；不启用 `readability-magic-numbers` 等对
  嵌入式代码噪声过大的规则。
- 已显式关闭的整类检查及原因：
  - `bugprone-casting-through-void`：池/协程组件用 `uint8_t` 存储区承载
    对齐节点，先转 `void *` 再转具体类型是有意为之，对齐条件在初始化时已校验。
  - `bugprone-multi-level-implicit-pointer-conversion`：通用队列 API 以
    `void *` 收发任意元素，调用点传入 `&ptr`（即 `T **`）是接口设计的一部分。
  - `bugprone-easily-swappable-parameters`：嵌入式 API 中大量同类型参数
    （地址/长度/数量）按约定顺序排列。
  - `bugprone-narrowing-conversions`：与项目的显式窄化转换风格冲突。
  - `cert-err33-c`：嵌入式代码有意忽略部分返回值。
  - `misc-include-cleaner`：对以头文件方式组织的组件噪声过大。
- 单点的有意写法用带原因的 `NOLINT`，不要关闭整类检查：

  ```c
  /* NOLINTNEXTLINE(performance-no-int-to-ptr): user_ctx 按约定保存地址值。 */
  entry->user_ctx = (void *)(uintptr_t)remote_addr;
  ```

  当前 `kj_event.c` 和 `kj_pt.c` 各有一处这样的单点抑制。

- `--fix` 默认只写入所选组件的 `include/`、`src/`、`config/`，不会改 `test/`
  （显式 `--include-tests` 时除外）。但它仍可能重命名公共 API，结束后必须
  人工复核 diff 并跑一遍测试。
  特别是 `clang-analyzer-*` 和涉及 API 契约的发现，应手工处理。

## 与编辑器、提交钩子的关系

- `.clang-tidy` 同时会被 clangd 使用，打开组件的 `include/`、`src/`、`config/`
  文件时即可看到大部分检查结果。
- clangd 直接打开 `test/*.c` 时，主文件诊断不受 `header-filter` 限制，仍可能
  显示；测试代码是否合格以 `kjlint` 的结论为准。
- `.vscode/tasks.json` 提供 `kjlint: check all`、`kjlint: check changed` 和
  `kjlint: fix` 三个本地任务。任务从 `PATH` 或 `CLANG_TIDY` 查找 clang-tidy，
  未配置时请先在终端或用户环境变量中设置。
- 本工具不安装 Git 钩子。需要提交前检查时，可自行把
  `python tools/kjlint.py --changed` 加入本地钩子；建议在基线清零后再启用。

## 实现说明

1. 从 `test_util/kj_test.toml` 读取 `build.build_dir`，找到编译数据库。
2. 从编译数据库取出组件翻译单元，按 `-c` / `--changed` 过滤。
3. 选择翻译单元时优先生产 `.c`；只有纯头文件组件才使用测试翻译单元。
4. 对每个翻译单元调用 clang-tidy：
   - `-p <build_dir>` 复用测试工程的真实编译参数；同一文件的多条编译命令
     会被逐条执行；
   - `--header-filter` 只匹配所选组件的 `include/`、`src/`、`config/`；
   - `--extra-arg=-Wno-error` 避免测试工程的 `-Werror` 把 lint 发现变成编译错误；
   - `--extra-arg=-fdiagnostics-absolute-paths` 便于过滤和去重。
5. 丢弃 `test/` 下的诊断，按 `文件:行:列:检查名` 去重，汇总后输出。

## 验证记录

- clang-tidy：LLVM 18.1.8（PyPI wheel 中的独立 `clang-tidy.exe`）。
- 全量结果：7 个组件、13 个翻译单元、0 条诊断，耗时约 8 秒。
- `python test_util/kjtest.py`：全部通过。
- 验证过 `--changed`、`--fix`、`--output`、`--build-dir`、未知组件报错和
  退出码 0/1/2。
- `--fix` 曾把 `test/fake` 里的 FreeRTOS 名字改到生产代码；现已通过限制
  `--header-filter` 到生产子树修复，并回归确认 `--fix` 不再改动测试文件。
