add_library(kj_queue STATIC src/kj_queue.c)
target_include_directories(kj_queue PUBLIC include config)

if(KJ_TEST_UTIL)
    # 裸机实现
    kj_add_test(test_queue
        SOURCES test/test_queue.c
        LIBS    kj_queue
    )

    # FreeRTOS 实现：用 test/fake 下的最小 FreeRTOS 队列桩做 host 测试
    add_library(kj_queue_freertos STATIC
        src/kj_queue.c
        test/fake/fake_freertos.c
    )
    target_include_directories(kj_queue_freertos PUBLIC include config test/fake)
    target_compile_definitions(kj_queue_freertos PUBLIC KJ_QUEUE_CONFIG_USE_FREERTOS=1)

    kj_add_test(test_queue_freertos
        SOURCES test/test_queue_freertos.c
        LIBS    kj_queue_freertos
    )

    # 锁注入测试：在测试源文件中直接包含实现，以便替换 LOCK/UNLOCK 宏
    kj_add_test(test_queue_lock
        SOURCES     test/test_queue_lock.c
        INCLUDE_DIRS include config
    )
endif()
