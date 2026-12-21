# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
foreach(_kj_dep kj_common)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_things_model STATIC
    src/kj_tm_frame.c
    src/kj_tm.c
)
target_include_directories(kj_things_model PUBLIC include config)
target_link_libraries(kj_things_model PUBLIC kj_common)

if(KJ_TEST_UTIL)
    kj_add_test(test_frame
        SOURCES test/test_frame.c
        LIBS    kj_things_model
    )
    kj_add_test(test_prop
        SOURCES test/test_prop.c
        LIBS    kj_things_model
    )
    kj_add_test(test_channel
        SOURCES test/test_channel.c
        LIBS    kj_things_model
    )
    kj_add_test(test_async_replay
        SOURCES test/test_async_replay.c
        LIBS    kj_things_model
    )
endif()
