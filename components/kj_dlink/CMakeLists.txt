add_library(kj_dlink INTERFACE)
target_include_directories(kj_dlink INTERFACE include config)

if(KJ_TEST_UTIL)
    kj_add_test(test_dlink
        SOURCES test/test_dlink.c
        LIBS    kj_dlink
    )
endif()
