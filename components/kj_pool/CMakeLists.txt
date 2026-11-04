# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
# 外部工程只需要 add_subdirectory(components/kj_pool)，无需手动添加依赖。
foreach(_kj_dep kj_common)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_pool STATIC src/kj_pool.c)
target_include_directories(kj_pool PUBLIC include config)
target_link_libraries(kj_pool PUBLIC kj_common)

if(KJ_TEST_UTIL)
    # 裸机版
    kj_add_test(test_pool
        SOURCES test/test_pool.c
        LIBS    kj_pool
    )

    # FreeRTOS 版：用 test/fake 下的最小 FreeRTOS 互斥量桩做 host 测试
    add_library(kj_pool_freertos STATIC
        src/kj_pool.c
        test/fake/fake_freertos.c
    )
    target_include_directories(kj_pool_freertos PUBLIC include config test/fake)
    target_link_libraries(kj_pool_freertos PUBLIC kj_common)
    target_compile_definitions(kj_pool_freertos PUBLIC KJ_POOL_CONFIG_USE_FREERTOS=1)

    kj_add_test(test_pool_freertos
        SOURCES test/test_pool_freertos.c
        LIBS    kj_pool_freertos
    )

    # 锁注入测试：在测试源文件中直接包含实现，以便替换 LOCK/UNLOCK 宏
    kj_add_test(test_pool_lock
        SOURCES     test/test_pool_lock.c
        LIBS        kj_common
        INCLUDE_DIRS include config
    )

    # 断言注入测试：在测试源文件中直接包含实现，以便替换 ASSERT 宏
    kj_add_test(test_pool_assert
        SOURCES     test/test_pool_assert.c
        LIBS        kj_common
        INCLUDE_DIRS include config
    )

    # 归还检查开关测试：同一份测试源码用不同的配置编译多次
    kj_add_test(test_pool_check_default
        SOURCES     test/test_pool_config.c
        LIBS        kj_common
        INCLUDE_DIRS include config
    )

    kj_add_test(test_pool_check_no_owner
        SOURCES     test/test_pool_config.c
        LIBS        kj_common
        INCLUDE_DIRS include config
        DEFINES     KJ_POOL_CONFIG_CHECK_OWNERSHIP=0
    )

    kj_add_test(test_pool_check_no_double
        SOURCES     test/test_pool_config.c
        LIBS        kj_common
        INCLUDE_DIRS include config
        DEFINES     KJ_POOL_CONFIG_CHECK_DOUBLE_PUT=0
    )

    kj_add_test(test_pool_check_none
        SOURCES     test/test_pool_config.c
        LIBS        kj_common
        INCLUDE_DIRS include config
        DEFINES     KJ_POOL_CONFIG_CHECK_OWNERSHIP=0
                    KJ_POOL_CONFIG_CHECK_DOUBLE_PUT=0
    )
endif()
