# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
# 外部工程只需要 add_subdirectory(components/kj_pt)，无需手动添加依赖。
foreach(_kj_dep kj_common kj_dlink kj_queue kj_pool)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_pt STATIC src/kj_pt.c)
target_include_directories(kj_pt PUBLIC include config)
target_link_libraries(kj_pt PUBLIC kj_common kj_dlink kj_queue kj_pool)

if(KJ_TEST_UTIL)
    # 裸机版：调度、等待宏、嵌套 add/remove、tickless
    kj_add_test(test_pt
        SOURCES test/test_pt.c
        LIBS    kj_pt
    )

    # 裸机版：等待时间语义
    kj_add_test(test_pt_time
        SOURCES test/test_pt_time.c
        LIBS    kj_pt
    )

    # 裸机版：锁注入和低功耗空闲钩子，直接包含实现以替换配置宏
    kj_add_test(test_pt_lock
        SOURCES     test/test_pt_lock.c
        LIBS        kj_dlink kj_queue kj_pool
        INCLUDE_DIRS include config
    )

    # FreeRTOS 版：在同一测试库内统一编译 kj_pt/kj_queue/kj_pool 和 host 桩
    add_library(kj_pt_freertos STATIC
        src/kj_pt.c
        ../kj_queue/src/kj_queue.c
        ../kj_pool/src/kj_pool.c
        test/fake/fake_freertos.c
    )
    target_include_directories(kj_pt_freertos PUBLIC
        include config
        ../kj_common/include ../kj_common/config
        ../kj_dlink/include ../kj_dlink/config
        ../kj_queue/include ../kj_queue/config
        ../kj_pool/include ../kj_pool/config
        test/fake
    )
    target_link_libraries(kj_pt_freertos PUBLIC kj_common)
    target_compile_definitions(kj_pt_freertos PUBLIC
        KJ_PT_CONFIG_USE_FREERTOS=1
        KJ_QUEUE_CONFIG_USE_FREERTOS=1
        KJ_POOL_CONFIG_USE_FREERTOS=1
    )

    kj_add_test(test_pt_freertos
        SOURCES test/test_pt_freertos.c
        LIBS    kj_pt_freertos
    )
endif()
