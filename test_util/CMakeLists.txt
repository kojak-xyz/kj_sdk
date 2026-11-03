cmake_minimum_required(VERSION 3.23)
project(kj_test_util C)

enable_testing()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# 导出 compile_commands.json，供 clangd 做代码跳转/补全
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    message(FATAL_ERROR
        "kj_test_util does not support MSVC. Use GCC or Clang (MinGW on Windows).")
endif()

# ---------------------------------------------------------------------------
# Unity (vendored, no network access)
# ---------------------------------------------------------------------------
add_library(unity STATIC third_party/unity/src/unity.c)
target_include_directories(unity PUBLIC third_party/unity/src)

# Vendored code is not ours to fix: keep it out of the warning gate.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(unity PRIVATE -w)
endif()

include(cmake/kj_test_util.cmake)

# ---------------------------------------------------------------------------
# Warning policy for components and tests
# ---------------------------------------------------------------------------
option(KJ_WERROR "Treat warnings as errors" ON)
add_compile_options(-Wall -Wextra)
if(KJ_WERROR)
    add_compile_options(-Werror)
endif()

# ---------------------------------------------------------------------------
# Component registration
# ---------------------------------------------------------------------------
if(NOT DEFINED KJ_COMPONENT_DIRS)
    message(FATAL_ERROR
        "KJ_COMPONENT_DIRS is not set. Run tests through kjtest "
        "(python test_util/kjtest.py) instead of invoking CMake directly.")
endif()

set(KJ_TEST_UTIL ON)

set(_kj_seen_names "")
foreach(_kj_dir IN LISTS KJ_COMPONENT_DIRS)
    if(NOT IS_ABSOLUTE "${_kj_dir}")
        get_filename_component(_kj_dir "${_kj_dir}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
    endif()
    if(NOT EXISTS "${_kj_dir}/CMakeLists.txt")
        message(FATAL_ERROR
            "Component directory '${_kj_dir}' does not contain a CMakeLists.txt")
    endif()

    get_filename_component(_kj_name "${_kj_dir}" NAME)
    if(_kj_name IN_LIST _kj_seen_names)
        message(FATAL_ERROR
            "Duplicate component name '${_kj_name}' in KJ_COMPONENT_DIRS")
    endif()
    list(APPEND _kj_seen_names "${_kj_name}")

    # 组件可能已经通过自身的 CMakeLists.txt 引入了依赖组件（target 与组件
    # 同名）。依赖的源文件和测试都已注册，这里不要重复 add_subdirectory。
    if(TARGET ${_kj_name})
        message(STATUS
            "kj_test_util: '${_kj_name}' already added as a dependency")
        continue()
    endif()

    message(STATUS "kj_test_util: adding component '${_kj_name}' (${_kj_dir})")
    add_subdirectory("${_kj_dir}" "${CMAKE_BINARY_DIR}/components/${_kj_name}")
endforeach()
