# add_tests(<name> [DEPENDS <targets>...])
#
# Builds one test binary from every *Test.cpp below the calling directory
# and registers each test case with CTest.
function(add_tests NAME)
    cmake_parse_arguments(ARG "" "" "DEPENDS" ${ARGN})

    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*Test.cpp")
    if(NOT sources)
        message(WARNING "add_tests(${NAME}): no *Test.cpp files in ${CMAKE_CURRENT_SOURCE_DIR}")
        return()
    endif()

    add_executable(${NAME} ${sources})
    target_link_libraries(${NAME} PRIVATE ${ARG_DEPENDS} GTest::gtest_main GTest::gmock)
    set_warnings(${NAME})
    gtest_discover_tests(${NAME} DISCOVERY_MODE PRE_TEST)
endfunction()
