# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
# 外部工程只需要 add_subdirectory(components/kj_timestamp)，无需手动添加依赖。
foreach(_kj_dep kj_common)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_timestamp STATIC src/kj_timestamp.c)
target_include_directories(kj_timestamp PUBLIC include config)
target_link_libraries(kj_timestamp PUBLIC kj_common)

if(KJ_TEST_UTIL)
    # 端口注册、时间读取和耗时测量
    kj_add_test(test_timestamp
        SOURCES test/test_timestamp.c
        LIBS    kj_timestamp
    )

    # 软延时：忙等逻辑、回绕和未初始化行为
    kj_add_test(test_timestamp_delay
        SOURCES test/test_timestamp_delay.c
        LIBS    kj_timestamp
    )

    # UTC 与日历时间互转、闰年、时区和边界
    kj_add_test(test_timestamp_convert
        SOURCES test/test_timestamp_convert.c
        LIBS    kj_timestamp
    )

    # retention 配置变体：端口静态变量放到 retention 段，接口行为不变
    add_library(kj_timestamp_retention STATIC src/kj_timestamp.c)
    target_include_directories(kj_timestamp_retention PUBLIC include config)
    target_link_libraries(kj_timestamp_retention PUBLIC kj_common)
    target_compile_definitions(kj_timestamp_retention PUBLIC
        KJ_TIMESTAMP_CONFIG_RETENTION=KJ_RETENTION
    )

    kj_add_test(test_timestamp_retention
        SOURCES test/test_timestamp.c
        LIBS    kj_timestamp_retention
    )
endif()
