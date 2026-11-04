# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
# 外部工程只需要 add_subdirectory(components/kj_event)，无需手动添加依赖。
foreach(_kj_dep kj_common kj_queue)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_event STATIC src/kj_event.c)
target_include_directories(kj_event PUBLIC include config)
target_link_libraries(kj_event PUBLIC kj_common kj_queue)

if(KJ_TEST_UTIL)
    # 默认配置：跨板关闭，主题名称表关闭
    kj_add_test(test_event
        SOURCES test/test_event.c
        LIBS    kj_event
    )

    # 跨板能力开启：用同一份源码编译出独立配置的库
    add_library(kj_event_remote STATIC src/kj_event.c)
    target_include_directories(kj_event_remote PUBLIC include config)
    target_link_libraries(kj_event_remote PUBLIC kj_common kj_queue)
    target_compile_definitions(kj_event_remote PUBLIC
        KJ_EVENT_CONFIG_SUPPORT_REMOTE=1
    )

    kj_add_test(test_event_remote
        SOURCES test/test_event_remote.c
        LIBS    kj_event_remote
    )

    # 主题名称表开启
    add_library(kj_event_names STATIC src/kj_event.c)
    target_include_directories(kj_event_names PUBLIC include config)
    target_link_libraries(kj_event_names PUBLIC kj_common kj_queue)
    target_compile_definitions(kj_event_names PUBLIC
        KJ_EVENT_CONFIG_ENABLE_TOPIC_NAME=1
    )

    kj_add_test(test_event_names
        SOURCES test/test_event_names.c
        LIBS    kj_event_names
    )

    # 锁注入测试：在测试源文件中直接包含实现，以便替换 LOCK/UNLOCK 宏
    kj_add_test(test_event_lock
        SOURCES     test/test_event_lock.c
        LIBS        kj_common kj_queue
        INCLUDE_DIRS include config
    )
endif()
