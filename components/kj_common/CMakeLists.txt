add_library(kj_common INTERFACE)
target_include_directories(kj_common INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

if(KJ_TEST_UTIL)
    kj_add_test(test_common
        SOURCES test/test_common.c
        LIBS    kj_common
    )
endif()
