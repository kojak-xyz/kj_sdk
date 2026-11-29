# kj_log 由宏接口和一个小型输出端口源文件组成，导出 include/config 头文件路径。
add_library(kj_log STATIC src/kj_log_port.c)
target_include_directories(kj_log PUBLIC include config)
target_compile_features(kj_log PUBLIC c_std_99)

if(KJ_TEST_UTIL)
    # 默认配置：端口转发，全部等级打开；未注册后端时静默丢弃
    kj_add_test(test_log
        SOURCES test/test_log.c
        LIBS    kj_log
    )

    # 文件级等级控制：测试源文件在包含 kj_log.h 前定义 KJ_LOG_LVL
    kj_add_test(test_log_file_level
        SOURCES test/test_log_file_level.c test/log_capture.c
        LIBS    kj_log
    )

    # 全局等级控制：文件请求 VERBOSE，全局上限被限制为 INFO
    kj_add_test(test_log_global_level
        SOURCES test/test_log_global_level.c test/log_capture.c
        LIBS    kj_log
        DEFINES KJ_LOG_CONFIG_OUTPUT_LVL=KJ_LOG_LVL_INFO
    )

    # 输出后端契约：记录 level/tag/file/func/line 和格式参数
    kj_add_test(test_log_backend
        SOURCES test/test_log_backend.c test/log_capture.c
        LIBS    kj_log
    )

    # 输出端口：注册、转发、注销和空后端丢弃
    kj_add_test(test_log_port
        SOURCES test/test_log_port.c
        LIBS    kj_log
    )

    # 总开关关闭：所有日志宏展开为空
    kj_add_test(test_log_disabled
        SOURCES test/test_log_disabled.c
        LIBS    kj_log
        DEFINES KJ_LOG_CONFIG_OUTPUT_ENABLE=0
    )

    # 断言关闭：KJ_ASSERT 展开为空
    kj_add_test(test_log_assert_off
        SOURCES test/test_log_assert_off.c
        LIBS    kj_log
        DEFINES KJ_LOG_CONFIG_ASSERT_ENABLE=0
    )
endif()
