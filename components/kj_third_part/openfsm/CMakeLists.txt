# openfsm（schips），单头文件实现，没有可配置项。
#
# 对外同时支持 #include "openfsm.h" 和 #include "openfsm/openfsm.h"。
add_library(openfsm INTERFACE)

target_include_directories(openfsm INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(openfsm INTERFACE c_std_99)

if(KJ_TEST_UTIL)
    # openfsm 是单头文件实现，指针与整数互转的写法在 64 位 host 上会触发
    # -Wpointer-to-int-cast / -Wint-to-pointer-cast。实现不改，测试里只关掉
    # 这两类告警。
    kj_add_test(test_openfsm
        SOURCES         test/test_openfsm.c
        LIBS            openfsm
        COMPILE_OPTIONS -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
    )
endif()
