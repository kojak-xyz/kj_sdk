add_library(kj_crc16 STATIC src/kj_crc16.c)
target_include_directories(kj_crc16 PUBLIC include config)

if(KJ_TEST_UTIL)
    kj_add_test(test_crc16
        SOURCES test/test_crc16.c
        LIBS    kj_crc16
    )
endif()
