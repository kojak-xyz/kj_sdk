# kj_third_part

第三方嵌入式组件的存放目录。这里的**每个子目录都是一个独立组件**，拥有自己的
`CMakeLists.txt`、配置头、测试和测试报告，可以单独引入、单独运行测试。

| 组件 | 上游 | 版本 | 许可 | 说明 |
| --- | --- | --- | --- | --- |
| [lwrb](lwrb/Readme.md) | Tilen MAJERLE | v3.2.0 | MIT | 轻量环形缓冲区 |
| [openfsm](openfsm/Readme.md) | schips | 2019-05-27 | MIT | 单头文件状态机 |
| [nr_micro_shell](nr_micro_shell/Readme.md) | Ji Youzhou | V0.1 | MIT | 微型命令行 shell |

这些组件都保持上游实现不变，只增加 CMake 构建封装和配置头。

## 构建与测试

单独引入某个组件：

```cmake
add_subdirectory(components/kj_third_part/lwrb)
target_link_libraries(app PRIVATE lwrb)
```

运行测试：

```sh
python test_util/kjtest.py run -c lwrb -c openfsm -c nr_micro_shell --report-dir component
```

组件目录通过 `test_util/kj_test.toml` 的 `[components].roots` 注册为扫描根。
