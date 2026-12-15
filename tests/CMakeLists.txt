include_guard(GLOBAL)

list(
  INSERT CMAKE_MODULE_PATH
  0
  "${PROJECT_SOURCE_DIR}/tests/cmake"
  "${PROJECT_SOURCE_DIR}/cmake/common/ctest"
)

# The test types, which DYNINST_ENABLE_TESTS selects: each test names its type in
# dyninst_add_test's TYPE, which becomes its label
set(DYNINST_TEST_TYPES unit integration regression)

string(TOUPPER ${DYNINST_ENABLE_TESTS} _test_flag)

# If a TRUE "truthy" value was given, enable unit tests only
if("${_test_flag}")
  set(_test_flag "UNIT")
endif()

# ALL is REGRESSION with the test_binaries repository, cloned into the build tree
# unless DYNINST_TEST_BINARIES_DIR names a checkout
if(_test_flag STREQUAL "ALL")
  set(DYNINST_TEST_BINARIES_CLONE_REQUESTED TRUE)
endif()

include(DyninstTestRequirements)

if(_test_flag STREQUAL "ALL")
  # Implicitly enable regression tests
  set(_test_flag "REGRESSION")
endif()

if(_test_flag STREQUAL "REGRESSION")
  add_subdirectory(regression)

  # Implicitly enable integration tests
  set(_test_flag "INTEGRATION")
endif()

if(_test_flag STREQUAL "INTEGRATION")
  add_subdirectory(integration)

  # Implicitly enable unit tests
  set(_test_flag "UNIT")
endif()

if(_test_flag STREQUAL "UNIT")
  add_subdirectory(unit)
else()
  message(
    FATAL_ERROR
    "Unknown test type '${DYNINST_ENABLE_TESTS}'. Must be one of ${_dyninst_test_types_text}, or ON (UNIT)"
  )
endif()

unset(_test_flag)

add_library(cft_tests OBJECT cft_tests.cpp cft_tests.h)
target_compile_options(cft_tests PRIVATE ${SUPPORTED_CXX_WARNING_FLAGS})
target_link_libraries(cft_tests PRIVATE instructionAPI)
target_include_directories(cft_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(memory_tests OBJECT memory_tests.cpp memory_tests.h)
target_compile_options(memory_tests PRIVATE ${SUPPORTED_CXX_WARNING_FLAGS})
target_link_libraries(memory_tests PRIVATE instructionAPI)
target_include_directories(memory_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(register_tests OBJECT register_tests.cpp register_tests.h)
target_compile_options(register_tests PRIVATE ${SUPPORTED_CXX_WARNING_FLAGS})
target_link_libraries(register_tests PRIVATE instructionAPI)
target_include_directories(register_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(opcode_tests OBJECT opcode_tests.cpp opcode_tests.h)
target_compile_options(opcode_tests PRIVATE ${SUPPORTED_CXX_WARNING_FLAGS})
target_link_libraries(opcode_tests PRIVATE instructionAPI)
target_include_directories(opcode_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Reads the .expected and .linkage files beside the PLT stub binaries
add_library(plt_expectations OBJECT plt_expectations.cpp plt_expectations.h)
target_compile_options(plt_expectations PRIVATE ${SUPPORTED_CXX_WARNING_FLAGS})
target_link_libraries(plt_expectations PRIVATE common)
target_include_directories(plt_expectations PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
