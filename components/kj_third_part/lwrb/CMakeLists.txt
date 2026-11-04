# lwrb v3.2.0（Tilen MAJERLE），实现未做修改。
#
# 上游源文件使用 #include "lwrb/lwrb.h"，因此把上一级目录加入 include 路径；
# 同时导出本目录和 config/，方便使用 #include "lwrb.h" 和覆盖 lwrb_config.h。
add_library(lwrb STATIC
    lwrb.c
    lwrb_ex.c
)

target_include_directories(lwrb PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

target_compile_features(lwrb PUBLIC c_std_99)

# 扩展函数（lwrb_overwrite / lwrb_move）默认不编译，由 LWRB_CONFIG_DEV 控制。
# 提供打开扩展的变体，方便测试和需要这些函数的使用方直接链接。
add_library(lwrb_dev STATIC
    lwrb.c
    lwrb_ex.c
)

target_include_directories(lwrb_dev PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

target_compile_definitions(lwrb_dev PUBLIC LWRB_CONFIG_DEV=1)
target_compile_features(lwrb_dev PUBLIC c_std_99)

if(KJ_TEST_UTIL)
    kj_add_test(test_lwrb
        SOURCES test/test_lwrb.c
        LIBS    lwrb
    )

    # LWRB_CONFIG_DEV=1：验证 lwrb_ex.c 中的扩展函数
    kj_add_test(test_lwrb_ex
        SOURCES test/test_lwrb_ex.c
        LIBS    lwrb_dev
    )
endif()
