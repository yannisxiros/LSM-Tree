add_executable(lsm-bench Bench.cpp)
target_link_libraries(lsm-bench PRIVATE engine)
set_warnings(lsm-bench)
