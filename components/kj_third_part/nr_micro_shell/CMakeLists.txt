# nr_micro_shell（Ji Youzhou），实现未做修改。
#
# 上游源码无条件包含 "sihoo_auxiliary.h" 并使用 RETENTION_DEF，compat/ 下
# 提供最小兼容头。配置项集中到 config/nr_micro_shell_config.h。
set(NR_MICRO_SHELL_SOURCES
    src/nr_micro_shell.c
    src/ansi.c
    src/ansi_port.c
)

add_library(nr_micro_shell STATIC ${NR_MICRO_SHELL_SOURCES})

target_include_directories(nr_micro_shell PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/inc
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

# 兼容头只供本库源文件使用，不污染使用方的 include 路径。
target_include_directories(nr_micro_shell PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/compat
)

target_compile_features(nr_micro_shell PUBLIC c_std_99)

# 上游代码没有按 -Wall -Wextra 维护，又要求不改实现：单独关闭本目标的告警，
# 不影响使用方和测试代码的告警策略（与 vendored Unity 的处理一致）。
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(nr_micro_shell PRIVATE -w)
endif()

# 命令表使用调用方提供的 static_cmd[]，不依赖链接器按 section 名称排序。
# 供 host 测试和没有 section 排序保证的工具链使用。
add_library(nr_micro_shell_static STATIC ${NR_MICRO_SHELL_SOURCES})

target_include_directories(nr_micro_shell_static PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/inc
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

target_include_directories(nr_micro_shell_static PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/compat
)

target_compile_definitions(nr_micro_shell_static PUBLIC
    NR_SHELL_CONFIG_USING_EXPORT_CMD=0
)

target_compile_features(nr_micro_shell_static PUBLIC c_std_99)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(nr_micro_shell_static PRIVATE -w)
endif()

if(KJ_TEST_UTIL)
    # 命令历史、缓冲区等不依赖命令导出方式的部分
    kj_add_test(test_nr_micro_shell
        SOURCES test/test_nr_micro_shell.c
        LIBS    nr_micro_shell
    )

    # 解析器测试使用 static_cmd[] 模式，避免依赖链接器对 section 的排序
    kj_add_test(test_nr_micro_shell_parser
        SOURCES test/test_nr_micro_shell_parser.c
        LIBS    nr_micro_shell_static
    )
endif()
