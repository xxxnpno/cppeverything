# Preserve separately callable kernels and get per-source vectorizer diagnostics.
add_executable(cppe_bench src/measure.cpp src/baseline.cpp)
target_sources(cppe_bench PRIVATE FILE_SET CXX_MODULES FILES src/workload.cppm)
target_link_libraries(cppe_bench PRIVATE hotpath_core)
foreach(target IN ITEMS hotpath_core cppe_bench)
  target_compile_options(${target} PRIVATE -fno-lto)
endforeach()
foreach(unit IN ITEMS baseline total)
  set_property(SOURCE src/${unit}.cpp APPEND PROPERTY COMPILE_OPTIONS
    "$<$<CONFIG:Release>:-fopt-info-vec-optimized-missed=${unit}.vec.txt>")
endforeach()
add_test(NAME kernel_contract COMMAND cppe_bench)
set_tests_properties(kernel_contract PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
