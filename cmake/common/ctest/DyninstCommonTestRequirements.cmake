# The test requirements every Dyninst repository can name in dyninst_add_test(...
# REQUIRES ...). A repository includes this file in its own requirements file, which
# defines the requirements only it uses. README.md, in the directory above this one,
# lists what a repository sets before including it.

include_guard(GLOBAL)

include(DyninstAddTest)
include(DyninstCheckStaticExeSupported)

# Dyninst's DyninstPlatform.cmake, or find_package(Dyninst) elsewhere, sets these
foreach(
  _v
  DYNINST_HOST_ARCH
  DYNINST_CODEGEN_ARCH
  DYNINST_HOST_ARCHES
  DYNINST_CODEGEN_ARCHES
)
  if(NOT DEFINED ${_v})
    message(
      FATAL_ERROR
      "DyninstCommonTestRequirements: ${_v} is not set; include it after find_package(Dyninst)"
    )
  endif()
endforeach()
if(NOT DEFINED DYNINST_ENABLE_DYNAMIC_TESTS)
  message(
    FATAL_ERROR
    "DyninstCommonTestRequirements: define the option DYNINST_ENABLE_DYNAMIC_TESTS first"
  )
endif()

# DyninstPlatform.cmake also sets DYNINST_<kind>_ARCH_<ARCH>, which the families below
# test; Dyninst's package exports only the names, so set them here too.
foreach(_kind HOST CODEGEN)
  string(TOUPPER "${DYNINST_${_kind}_ARCH}" _arch)
  set(DYNINST_${_kind}_ARCH_${_arch} TRUE)
endforeach()

dyninst_check_static_exe_supported(LANGUAGES CXX)

# The test_binaries repository (https://github.com/dyninst/test_binaries): a checkout
# named by DYNINST_TEST_BINARIES_DIR, or one cloned when asked for. A repository whose
# own settings ask for it, such as Dyninst's DYNINST_ENABLE_TESTS=ALL, sets
# DYNINST_TEST_BINARIES_CLONE_REQUESTED before including this file.
set(
  DYNINST_TEST_BINARIES_DIR
  ""
  CACHE PATH
  "A checkout of test_binaries; empty uses <build>/tests/test_binaries when cloning"
)
option(
  DYNINST_TEST_BINARIES_CLONE
  "Clone test_binaries into DYNINST_TEST_BINARIES_DIR if it is missing"
  OFF
)
mark_as_advanced(DYNINST_TEST_BINARIES_CLONE)

set(_clone FALSE)
if(DYNINST_TEST_BINARIES_CLONE OR DYNINST_TEST_BINARIES_CLONE_REQUESTED)
  set(_clone TRUE)
endif()
if("${DYNINST_TEST_BINARIES_DIR}" STREQUAL "" AND _clone)
  set(DYNINST_TEST_BINARIES_DIR "${CMAKE_BINARY_DIR}/tests/test_binaries")
endif()

if(_clone AND NOT IS_DIRECTORY "${DYNINST_TEST_BINARIES_DIR}")
  find_package(Git)
  if(NOT Git_FOUND)
    message(FATAL_ERROR "Cloning test_binaries needs git, which was not found")
  endif()
  message(STATUS "Cloning test_binaries into ${DYNINST_TEST_BINARIES_DIR}")
  execute_process(
    COMMAND
      ${GIT_EXECUTABLE} clone --depth=1 https://github.com/dyninst/test_binaries.git
      "${DYNINST_TEST_BINARIES_DIR}"
    RESULT_VARIABLE _result
  )
  if(NOT _result EQUAL 0)
    message(
      FATAL_ERROR
      "Cloning test_binaries into ${DYNINST_TEST_BINARIES_DIR} failed; set DYNINST_TEST_BINARIES_DIR to an existing checkout instead"
    )
  endif()
endif()

set(DYNINST_TEST_BINARIES_FOUND FALSE)
set(
  _reason
  "needs the test_binaries repository (set DYNINST_TEST_BINARIES_DIR to a checkout, or DYNINST_TEST_BINARIES_CLONE=ON)"
)
if(IS_DIRECTORY "${DYNINST_TEST_BINARIES_DIR}")
  set(DYNINST_TEST_BINARIES_FOUND TRUE)
  # Which binaries a run used: a reused checkout is never updated here
  find_package(Git QUIET)
  set(_commit "")
  if(Git_FOUND)
    execute_process(
      COMMAND ${GIT_EXECUTABLE} -C "${DYNINST_TEST_BINARIES_DIR}" log -1 --format=%h
      OUTPUT_VARIABLE _commit
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
    )
  endif()
  if("${_commit}" STREQUAL "")
    set(_commit "not a git checkout")
  endif()
  message(STATUS "test_binaries: ${DYNINST_TEST_BINARIES_DIR} (${_commit})")
elseif(NOT "${DYNINST_TEST_BINARIES_DIR}" STREQUAL "")
  set(
    _reason
    "needs the test_binaries repository (DYNINST_TEST_BINARIES_DIR=${DYNINST_TEST_BINARIES_DIR} does not exist)"
  )
endif()
if(NOT DYNINST_TEST_BINARIES_FOUND)
  message(STATUS "test_binaries: not used; tests that need it are skipped")
endif()

dyninst_test_requirement(
  test_binaries
  WHEN DYNINST_TEST_BINARIES_FOUND
  REASON "${_reason}"
)
dyninst_test_requirement(
  dynamic
  WHEN DYNINST_ENABLE_DYNAMIC_TESTS
  REASON "needs a live process (DYNINST_ENABLE_DYNAMIC_TESTS=OFF)"
)
dyninst_test_requirement(
  static_exe
  WHEN DYNINST_CXX_STATIC_EXE_SUPPORTED
  REASON "the toolchain cannot link a static executable"
)
# The IA-32 emitter is built for both 32- and 64-bit x86; this takes precedence over
# the family below.
dyninst_test_requirement(
  codegen:i386
  WHEN DYNINST_CODEGEN_ARCH_I386 OR DYNINST_CODEGEN_ARCH_X86_64
  REASON "needs code generation for i386 or x86_64"
)
dyninst_test_requirement(
  codegen:<arg>
  WHEN DYNINST_CODEGEN_ARCH_<ARG>
  VALUES ${DYNINST_CODEGEN_ARCHES}
  REASON "needs code generation for <arg>"
)
dyninst_test_requirement(
  host:<arg>
  WHEN DYNINST_HOST_ARCH_<ARG>
  VALUES ${DYNINST_HOST_ARCHES}
  REASON "needs the host to be <arg>"
)
# A program Dyninst instruments or rewrites runs on the host only when Dyninst
# generates code for the host's architecture.
dyninst_test_requirement(
  native
  WHEN DYNINST_CODEGEN_NATIVE
  REASON
    "needs code generation for the host (DYNINST_CODEGEN_ARCH=${DYNINST_CODEGEN_ARCH})"
)

unset(_arch)
unset(_clone)
unset(_commit)
unset(_reason)
unset(_result)
