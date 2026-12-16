# add_module(<name> [DEPENDS <targets>...])
#
# Defines a module library from the conventional layout:
#   <module>/include/<Area>/X.hpp   public headers, included as <Area/X.hpp>
#   <module>/src/<Area>/X.cpp       sources (private headers may live here too)
#   <module>/tests/CMakeLists.txt   optional, added when tests are enabled
#
# Sources are globbed; CONFIGURE_DEPENDS makes the build notice new files.
# A module with no sources yet becomes a header-only INTERFACE library.
function(add_module NAME)
    cmake_parse_arguments(ARG "" "" "DEPENDS" ${ARGN})

    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

    if(sources)
        add_library(${NAME} STATIC ${sources})
        target_include_directories(${NAME}
            PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
            PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_link_libraries(${NAME} PUBLIC ${ARG_DEPENDS})
        set_warnings(${NAME})
    else()
        add_library(${NAME} INTERFACE)
        target_include_directories(${NAME} INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
        target_link_libraries(${NAME} INTERFACE ${ARG_DEPENDS})
    endif()

    if(LSM_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endfunction()
