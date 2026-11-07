if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "This native-library example verifies Windows MinGW and Linux GCC. Verify a platform export/loader recipe before extending it.")
endif()

target_sources(cppe_ledger_core
  PUBLIC FILE_SET CXX_MODULES FILES src/abi_guard.cppm
  PRIVATE src/abi_guard.cpp)
add_library(cppe_ledger_native SHARED src/ledger_abi.cpp)
target_link_libraries(cppe_ledger_native PRIVATE cppe_ledger_core)
if(WIN32)
  set_target_properties(cppe_ledger_native PROPERTIES PREFIX "")
  target_sources(cppe_ledger_native PRIVATE src/ledger.def)
  # Stage development runtime dependencies in this owned build directory. The
  # binding adds that directory to its DLL search; no global PATH changes.
  get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
  foreach(runtime libstdc++-6.dll libgcc_s_seh-1.dll libgcc_s_dw2-1.dll libgcc_s_sjlj-1.dll libwinpthread-1.dll)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" "-print-file-name=${runtime}"
      OUTPUT_VARIABLE runtime_path OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT EXISTS "${runtime_path}")
      set(runtime_path "${compiler_bin}/${runtime}")
    endif()
    if(EXISTS "${runtime_path}")
      add_custom_command(TARGET cppe_ledger_native POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${runtime_path}" "$<TARGET_FILE_DIR:cppe_ledger_native>"
        VERBATIM)
    endif()
  endforeach()
else()
  target_link_options(cppe_ledger_native PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/exports.map")
  set_property(TARGET cppe_ledger_native APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/exports.map")
endif()

add_executable(cppe_ledger_c_consumer tests/c_consumer.c)
target_link_libraries(cppe_ledger_c_consumer PRIVATE cppe_ledger_native)
set_target_properties(cppe_ledger_c_consumer PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
add_test(NAME native_c_consumer COMMAND cppe_ledger_c_consumer)

add_executable(cppe_ledger_cpp_consumer src/cpp_consumer.cpp)
target_link_libraries(cppe_ledger_cpp_consumer PRIVATE cppe_ledger_native cppe_ledger_core)
add_test(NAME native_cpp_consumer COMMAND cppe_ledger_cpp_consumer)

add_executable(cppe_ledger_abi_guard_tests tests/abi_guard_test.cpp)
target_link_libraries(cppe_ledger_abi_guard_tests PRIVATE cppe_ledger_core)
add_test(NAME native_exception_barrier COMMAND cppe_ledger_abi_guard_tests)
add_executable(cppe_ledger_function_ref tests/features/function_ref.cpp)
target_link_libraries(cppe_ledger_function_ref PRIVATE cppe_ledger_core)
add_test(NAME native_function_ref COMMAND cppe_ledger_function_ref)

find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
add_test(NAME native_python_binding
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_binding_test.py"
    --library "$<TARGET_FILE:cppe_ledger_native>" --corpus "${CMAKE_CURRENT_SOURCE_DIR}/port.json"
    --output "${CMAKE_CURRENT_BINARY_DIR}/native-binding.json")
if(CPPE_SANITIZE)
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libasan.so
    OUTPUT_VARIABLE asan_runtime OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT EXISTS "${asan_runtime}")
    message(FATAL_ERROR "Python must preload this compiler's ASan runtime; libasan.so was not found.")
  endif()
  # Instrumented native calls need ASan loaded before Python's native modules.
  # Disable leak checking only for the host Python process; C/C++ tests retain it.
  set_tests_properties(native_python_binding PROPERTIES
    ENVIRONMENT "LD_PRELOAD=${asan_runtime};ASAN_OPTIONS=detect_leaks=0")
endif()
