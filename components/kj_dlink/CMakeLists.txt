# 依赖组件：已存在同名 target 时直接复用，否则从同级目录引入。
# 外部工程只需要 add_subdirectory(components/kj_dlink)，无需手动添加依赖。
foreach(_kj_dep kj_common)
    if(NOT TARGET ${_kj_dep})
        add_subdirectory("../${_kj_dep}"
            "${CMAKE_CURRENT_BINARY_DIR}/deps/${_kj_dep}")
    endif()
endforeach()
unset(_kj_dep)

add_library(kj_dlink INTERFACE)
target_include_directories(kj_dlink INTERFACE include config)
target_link_libraries(kj_dlink INTERFACE kj_common)

if(KJ_TEST_UTIL)
    kj_add_test(test_dlink
        SOURCES test/test_dlink.c
        LIBS    kj_dlink
    )
endif()
