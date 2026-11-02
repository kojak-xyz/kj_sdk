# kj_add_test(<test_name>
#     SOURCES         <source>...
#     [LIBS           <target>...]
#     [INCLUDE_DIRS   <dir>...]
#     [DEFINES        <define>...]
#     [COMPILE_OPTIONS <option>...])
#
# Builds one test executable per test source file and registers it with CTest.
# The component name is derived from the directory holding this CMakeLists.txt,
# i.e. the component directory name. The CTest test name is "<component>/<test_name>"
# and the component name is also attached as a CTest label, so the CLI can filter
# by component without knowing individual test names.
function(kj_add_test test_name)
    cmake_parse_arguments(ARG "" ""
        "SOURCES;LIBS;INCLUDE_DIRS;DEFINES;COMPILE_OPTIONS" ${ARGN})

    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "kj_add_test(${test_name}): SOURCES is required")
    endif()

    get_filename_component(_kj_component "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
    set(_kj_target "kjtest_${_kj_component}_${test_name}")

    if(TARGET ${_kj_target})
        message(FATAL_ERROR
            "kj_add_test(${test_name}): target '${_kj_target}' already exists")
    endif()

    add_executable(${_kj_target} ${ARG_SOURCES})
    target_link_libraries(${_kj_target} PRIVATE ${ARG_LIBS} unity)

    if(ARG_INCLUDE_DIRS)
        target_include_directories(${_kj_target} PRIVATE ${ARG_INCLUDE_DIRS})
    endif()
    if(ARG_DEFINES)
        target_compile_definitions(${_kj_target} PRIVATE ${ARG_DEFINES})
    endif()
    if(ARG_COMPILE_OPTIONS)
        target_compile_options(${_kj_target} PRIVATE ${ARG_COMPILE_OPTIONS})
    endif()

    add_test(NAME "${_kj_component}/${test_name}" COMMAND ${_kj_target})
    set_tests_properties("${_kj_component}/${test_name}" PROPERTIES
        LABELS "${_kj_component}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
endfunction()
