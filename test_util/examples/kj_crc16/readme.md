# kj_crc16

CRC16-CCITT 计算组件（poly 0x1021，init 0xFFFF，输入/输出均不反转，无最终异或）。

> 本目录是 test_util 自带的接入示例，位于 `test_util/examples/` 下，可参考它的
> `CMakeLists.txt` 了解待测模块如何接入测试。

## 用途

- 计算整段缓冲区的 CRC16-CCITT 校验值。
- 支持分段/流式继续计算：调用方保存上一次的 CRC，后续数据继续传入。
- 纯软件实现，无硬件依赖，可在 host 测试与目标板上使用。

## 接口

契约头：`include/kj_crc16.h`

```c
uint16_t kj_crc16_ccitt(const void *data, size_t len);
uint16_t kj_crc16_ccitt_update(uint16_t crc, const void *data, size_t len);
```

- `kj_crc16_ccitt()`：从标准初值 `0xFFFF` 开始计算。
- `kj_crc16_ccitt_update()`：从给定的 `crc` 继续计算。
- `data == NULL` 时视为没有新数据，直接返回传入的 `crc`（配合 `len == 0` 使用）。

## 配置

配置头与契约头分离：

- `include/kj_crc16.h`：契约，只声明接口。
- `config/kj_crc16_config.h`：组件自带的真实配置，参与构建与测试。
- `config/kj_crc16_config_template.h`：模板，供使用者复制后按需修改。

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `KJ_CRC16_USE_TABLE` | `0` | `0` = 逐位计算；`1` = 256 项查表 |

## 限制

- 只实现 CRC16-CCITT 一种参数组合，不支持任意多项式/初值/反转配置。
- `len` 必须与 `data` 指向的缓冲区一致，组件不做长度校验。
- 逐位实现按字节处理，不针对特定指令集（如 CRC 硬件外设）做优化。

## 资源占用

- 静态 RAM：0 字节（无静态可变状态，无全局缓冲区）。
- ROM（取决于工具链优化，以下为估算）：
  - `KJ_CRC16_USE_TABLE = 0`：约 100–200 字节代码。
  - `KJ_CRC16_USE_TABLE = 1`：在代码之外增加约 512 字节常量表。
- 栈占用：逐位实现约 8 字节，查表实现约 4 字节。

## 测试

```sh
python test_util/kjtest.py run -c kj_crc16
```

测试覆盖：标准向量 `"123456789"`、空输入、`NULL` 输入、分段更新与一次性结果一致。

## 原理说明

CRC16-CCITT 采用多项式 `x^16 + x^12 + x^5 + 1`（0x1021），初始值 0xFFFF。
逐位实现每次移入 1 bit；查表实现预先把一个字节的 8 次移位结果固化为 256 项表。

## 版本更新历史

| 版本 | 日期 | 说明 |
| --- | --- | --- |
| 0.1.0 | 2026-11-02 | 初始版本：CRC16-CCITT，支持逐位与查表两种实现 |
