# kj_common

基础公共信息组件（纯头文件，C99 或更新标准）。提供统一的无符号错误码和一组
与编译器无关的通用宏，作为其他组件和上层代码的基础依赖。

## 用途

- 统一错误码：所有返回状态使用 `kj_ret_t`，0 表示成功，非 0 表示错误。
- 统一编译器差异：属性、段、packed/aligned、静态断言等写法只在这里维护。
- 提供少量通用宏：预处理拼接、字符串化、求极值、数组元素个数、容器指针换算。
- 只依赖 C 标准库，不依赖 FreeRTOS、日志库、SystemView 或芯片 SDK。
- 纯头文件，不产生库文件，不定义任何全局或文件级变量。

## 接口

```text
include/kj_common.h                 伞形头：包含下面三个头
include/kj_error.h                  错误码、kj_ret_t、KJ_RETURN_ON_FAIL
include/kj_aux.h                    预处理、计算、指针、通用宏
include/kj_compiler.h               编译器识别、属性、段、静态断言
config/kj_common_config.h           组件自带默认配置，参与构建与测试
config/kj_common_config_template.h  模板：复制成自己的 kj_common_config.h
```

一般只需要包含伞形头：

```c
#include "kj_common.h"

static kj_ret_t do_work(void)
{
    KJ_RETURN_ON_FAIL(step1());
    KJ_RETURN_ON_FAIL(step2());
    return KJ_OK;
}
```

如果只需要错误码，可以只包含 `kj_error.h`。

## 错误码

底层类型为无符号 32 位整数：

```c
typedef uint32_t kj_ret_t;
```

| 值 | 名称 | 含义 |
| --- | --- | --- |
| `0x00` | `KJ_OK` | 成功 |
| `0x01` | `KJ_ERR_INTERNAL` | 内部错误 |
| `0x02` | `KJ_ERR_NO_MEM` | 内存不足 |
| `0x03` | `KJ_ERR_NOT_FOUND` | 未找到 |
| `0x04` | `KJ_ERR_NOT_SUPPORTED` | 不支持该操作 |
| `0x05` | `KJ_ERR_INVALID_PARAM` | 参数非法 |
| `0x06` | `KJ_ERR_INVALID_STATE` | 状态非法，当前状态不允许该操作 |
| `0x07` | `KJ_ERR_INVALID_LENGTH` | 长度非法 |
| `0x08` | `KJ_ERR_INVALID_FLAGS` | 标志位非法 |
| `0x09` | `KJ_ERR_INVALID_DATA` | 数据非法 |
| `0x0A` | `KJ_ERR_DATA_SIZE` | 数据长度超出限制 |
| `0x0B` | `KJ_ERR_TIMEOUT` | 操作超时 |
| `0x0C` | `KJ_ERR_NULL` | 空指针 |
| `0x0D` | `KJ_ERR_FORBIDDEN` | 操作被禁止 |
| `0x0E` | `KJ_ERR_INVALID_ADDR` | 地址非法 |
| `0x0F` | `KJ_ERR_BUSY` | 忙 |
| `0x10` | `KJ_ERR_ALREADY_EXISTS` | 对象已存在 |

本组件只定义 basic 段。其他组件不要向这个枚举追加自己的错误码；如有需要，
请使用其它数值空间，并在组件文档中说明。

`KJ_RETURN_ON_FAIL(ret)` 在 `ret != KJ_OK` 时从当前函数返回该错误码，只能
用在返回 `kj_ret_t` 的函数中。参数只求值一次。

## 辅助宏

### 1. 预处理

| 宏 | 说明 |
| --- | --- |
| `KJ_CONCAT_2(p1, p2)` | 连接 2 个 token，参数会先展开 |
| `KJ_CONCAT_3(p1, p2, p3)` | 连接 3 个 token，参数会先展开 |
| `KJ_STRINGIFY(val)` | 字符串化，参数中的宏会先展开 |

### 2. 编译器语义

| 宏 | 说明 |
| --- | --- |
| `KJ_ATTR(x)` | 统一属性入口，默认展开为 `__attribute__((x))` |
| `KJ_ATTR_UNUSED` | 标记函数或变量允许未使用 |
| `KJ_PACKED` | struct/union 紧凑布局 |
| `KJ_ALIGNED(n)` | 按 `n` 字节对齐声明 |
| `KJ_SECTION(name)` | 把变量放到指定段 |
| `KJ_RETENTION` | 把变量放到低功耗 retention 段 |
| `KJ_STATIC_ASSERT(cond)` | C99 静态断言，`cond` 为假时编译失败 |

`KJ_PACKED` 放在 `struct`/`union` 关键字之后、类型名之前：

```c
struct KJ_PACKED wire_header
{
    uint8_t  type;
    uint32_t value;
};
```

`KJ_ALIGNED`、`KJ_SECTION`、`KJ_RETENTION` 放在声明之前：

```c
KJ_ALIGNED(16) static uint8_t dma_buffer[64];
KJ_RETENTION static uint32_t low_power_state;
```

`KJ_STATIC_ASSERT` 使用 C99 兼容的数组声明技巧，不依赖 C11 的
`_Static_assert`。同一作用域内不要在同一行写两个静态断言。

### 3. 计算与指针

| 宏 | 说明 |
| --- | --- |
| `KJ_MAX(a, b)` | 取较大值；两个参数都会求值两次 |
| `KJ_MIN(a, b)` | 取较小值；两个参数都会求值两次 |
| `KJ_ARRAY_SIZE(arr)` | 数组元素个数；只适用于真正的数组 |
| `KJ_CONTAINER_OF(ptr, type, member)` | 由成员地址得到外层结构体地址 |

### 4. 通用

| 宏 | 说明 |
| --- | --- |
| `KJ_UNUSED(x)` | 显式丢弃表达式结果；参数会被求值 |

`KJ_UNUSED` 用于消除“返回值未使用”等告警。若只是想让一个未使用的变量或
函数不产生告警，请使用 `KJ_ATTR_UNUSED`。

## 配置

契约头与配置头分离：

```text
include/*.h                        契约：类型、宏
config/kj_common_config.h          组件自带默认配置，参与构建与测试
config/kj_common_config_template.h 模板：复制成你自己的 kj_common_config.h
```

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_COMMON_CONFIG_RETENTION_SECTION` | `".retention_data"` | `KJ_RETENTION` 使用的段名，必须和链接脚本一致 |
| `KJ_COMMON_CONFIG_ATTR(x)` | `__attribute__((x))` | 统一属性入口，由 `kj_compiler.h` 按编译器选择 |
| `KJ_COMMON_CONFIG_PACKED` | `KJ_ATTR(packed)` | packed 语义 |
| `KJ_COMMON_CONFIG_ALIGNED(n)` | `KJ_ATTR(aligned(n))` | aligned 语义 |

实际使用时，把 `kj_common_config_template.h` 复制为 `kj_common_config.h`，
放到自己的工程中，并保证该目录在 include 路径中优先于组件自带的 `config/`。

**同一次构建中，所有包含 `kj_common.h` 的文件必须看到同一份配置。**

## 线程安全

- 组件只包含类型、枚举和宏，没有共享状态。
- 所有宏都是纯展开，不加锁、不访问全局数据。
- `KJ_RETURN_ON_FAIL` 只在当前函数内定义一个局部变量，不跨线程共享。
- 因此本组件的所有内容都可以在任意线程、中断上下文中使用。

## 低功耗与 retention

- 组件本身不定义任何全局或文件级静态变量，因此没有 retention 配置开关。
- `KJ_RETENTION` 只是提供给其他组件的段属性原语。
- 其他组件推荐在自己的配置头中提供类似
  `KJ_XXX_CONFIG_RETENTION` 的开关，并把内部静态变量定义为
  `KJ_RETENTION` 或空。哪些组件的状态需要跨低功耗保持，由用户按组件配置。

## 限制

- `KJ_MAX` / `KJ_MIN` 会对参数求值两次，不能传入带副作用的表达式。
- `KJ_ARRAY_SIZE` 只适用于数组；传入指针时结果没有意义。
- `KJ_CONTAINER_OF` 不做任何校验，`ptr` 必须确实指向 `type` 对象中的
  `member` 成员。
- `KJ_STATIC_ASSERT` 是 C99 兼容实现；同一行写两个会生成同名声明，导致
  编译失败。需要时请分行书写。
- `KJ_PACKED` 会取消成员之间的填充。在不支持非对齐访问的处理器上，直接
  访问 packed 结构体的多字节成员可能触发异常或降低性能；必要时请用
  `memcpy` 或逐字节访问。
- `KJ_ALIGNED(n)` 的 `n` 应当是 2 的幂，并且不小于类型自身的自然对齐。
- `KJ_SECTION` 指定的段必须存在于链接脚本中，否则链接结果取决于工具链。
- 默认只支持 ARMCC 5、armclang（ARM Compiler 6）、GCC、Clang；其他编译器
  会在 `kj_compiler.h` 中触发 `#error`，需要先补充编译器支持或覆盖属性宏。
- 组件不提供日志、断言、RTOS 互斥量等包装；这些属于上层或独立适配组件的
  职责。

## 资源占用

- 静态 RAM：0 字节（组件本身不定义变量）。
- 代码：0 字节（全部是宏；`KJ_RETURN_ON_FAIL` 展开为一次比较和条件返回）。
- 堆：不使用。
- 栈：不额外占用；宏展开后只使用调用点本来就需要的位置。
- packed/aligned/段属性只在编译期生效，不产生运行时代码。

## 编译器支持

要求 C99 或更新标准。

- GCC / Clang：直接支持。
- armclang（ARM Compiler 6）：直接支持。
- ARM Compiler 5（armcc）：使用 `--c99`；非 GNU 模式同样使用
  `__attribute__` 语法。若某个版本的 armcc 不接受默认属性写法，可在
  `kj_common_config.h` 中覆盖 `KJ_COMMON_CONFIG_ATTR`、
  `KJ_COMMON_CONFIG_PACKED`、`KJ_COMMON_CONFIG_ALIGNED`。
- 本组件不使用 `__typeof__`、语句表达式等 GNU 扩展，因此 AC5 非 GNU 模式
  不需要 `--gnu`。

## 测试

```sh
python test_util/kjtest.py run -c kj_common --report-dir component
```

- 测试报告：`test_report.md`、`test_report.xml`（随组件提交）。
- `test/test_common.c`：15 个 Unity 用例，覆盖错误码数值、拼接/字符串化、
  求极值、数组元素个数、容器指针换算、`KJ_UNUSED`、文件作用域和块作用域的
  静态断言、packed 布局、aligned 地址、section/retention 属性、以及
  `KJ_RETURN_ON_FAIL` 的成功/失败路径。
- 测试在 host（GCC/Clang）上运行，验证的是宏展开和布局结果；AC5/AC6 的
  编译兼容性需要在目标工具链上验证。

## 与旧宏的对应关系

从 `unfiled/` 下的旧头文件迁移时的名称变化：

| 旧名称 | 新名称 |
| --- | --- |
| `CONCAT_2` / `CONCAT_3` | `KJ_CONCAT_2` / `KJ_CONCAT_3` |
| `TO_STRING` | `KJ_STRINGIFY` |
| `MAX` / `MIN` | `KJ_MAX` / `KJ_MIN` |
| `COUNT_ARRAY_ELEMENTS` | `KJ_ARRAY_SIZE` |
| 旧 `STATIC_ASSERT` | `KJ_STATIC_ASSERT` |
| `__containerof` | `KJ_CONTAINER_OF` |
| `UNUSED_VARIABLE` / `UNUSED_PARAMETER` / `UNUSED_RETURN_VALUE` | `KJ_UNUSED` |
| `UNUSED_FUNC_DEF` / `UNUSED_VAR_DEF` | `KJ_ATTR_UNUSED` |
| `RETENTION_DEF` | `KJ_RETENTION` |
| `ret_code_t` | `kj_ret_t` |
| `SUCCESS_E` | `KJ_OK` |
| `ERROR_*_E` | `KJ_ERR_*` |
| `RETURN_ON_FAIL` | `KJ_RETURN_ON_FAIL` |

以下内容已移出 `kj_common`：

- FreeRTOS/SystemView 包装宏：见 `unfiled/kj_pending_wrappers.h`，等待归入
  独立的适配组件。
- `DYNAMIC_ARRAY`：见 `unfiled/kj_pending_container.h`，等待归入容器组件或
  删除。
- `offsetof` 重定义已删除，统一使用 `<stddef.h>`。
- `CHECK_SUCCESS` 已删除，避免组件依赖外部日志库。

## 版本历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| v1.0.0 | 2026-11-04 | 初始版本。由 `unfiled/` 下的旧头文件整理而来；统一错误码为无符号 32 位，只保留 basic 段；新增编译器属性头（packed/aligned）、伞形头和配置模板。 |
