# The compiler warning flags: the flags of the warning levels up to the one chosen, see
# DyninstWarningLevels.cmake, and any the project adds.  The ones the C and C++
# compilers accept become SUPPORTED_C_WARNING_FLAGS and SUPPORTED_CXX_WARNING_FLAGS.
# With DYNINST_WARNINGS_AS_ERRORS, the linker flag that makes its warnings errors
# becomes SUPPORTED_LINKER_WARNING_FLAGS.  The functions at the end add them to a
# target.
#
# A project can set, before including this module:
#
#   REQUESTED_WARNING_LEVEL  its default level, 0 to the highest or max (the default)
#   REQUESTED_MAX_FRAME_SIZE its stack frame limit in bytes, 0 for none (20480, the
#                            default, is Dyninst's); MAX_FRAME_SIZE is the one in use
#   REQUESTED_WARNING_FLAGS  flags of its own; they follow the levels' flags, so that
#                            one such as Wno-unknown-pragmas wins

option(
  DYNINST_DISABLE_DIAGNOSTIC_SUPPRESSIONS
  "Disable all warning suppressions and frame size overrides."
  OFF
)

set(
  DYNINST_EXTRA_WARNINGS
  ""
  CACHE STRING
  "Additional warning options to enable if available.  ;-separated without leading '-' (Wopt1[;Wopt2]...)."
)
mark_as_advanced(DYNINST_EXTRA_WARNINGS)

option(DYNINST_WARNINGS_AS_ERRORS "Treat compilation warnings as errors" OFF)

set(
  DYNINST_WARNING_LEVEL
  ""
  CACHE STRING
  "Warning level: 0 for none up to the highest, or max.  Empty for the project's default."
)
mark_as_advanced(DYNINST_WARNING_LEVEL)

set(_project_warning_flags ${REQUESTED_WARNING_FLAGS})

if(DYNINST_DISABLE_DIAGNOSTIC_SUPPRESSIONS)
  message(
    STATUS
    "DYNINST_DISABLE_DIAGNOSTIC_SUPPRESSIONS set: disabling all dyninst warning suppressions and frame size overrides"
  )
  # The macros of Dyninst's compiler_diagnostics.h then expand to nothing, so
  # the warnings they suppress appear, in every target from here on
  add_compile_definitions(DYNINST_DIAGNOSTIC_NO_SUPPRESSIONS)
endif()

# The stack frame size limit, -Wframe-larger-than, for every build type; 0 for none.
# A project can raise it for particular files with larger frames.
set(
  DYNINST_MAX_FRAME_SIZE
  ""
  CACHE STRING
  "Warn about stack frames larger than this many bytes; 0 for no limit.  Empty for the project's default."
)
mark_as_advanced(DYNINST_MAX_FRAME_SIZE)

# MAX_FRAME_SIZE, the limit in use: DYNINST_MAX_FRAME_SIZE when the user sets it,
# else the repository's REQUESTED_MAX_FRAME_SIZE, else Dyninst's 20480
if(NOT "${DYNINST_MAX_FRAME_SIZE}" STREQUAL "")
  set(MAX_FRAME_SIZE "${DYNINST_MAX_FRAME_SIZE}")
elseif(DEFINED REQUESTED_MAX_FRAME_SIZE)
  set(MAX_FRAME_SIZE "${REQUESTED_MAX_FRAME_SIZE}")
else()
  set(MAX_FRAME_SIZE 20480)
endif()
if(NOT "${MAX_FRAME_SIZE}" MATCHES "^[0-9]+$")
  message(
    FATAL_ERROR
    "Frame size limit '${MAX_FRAME_SIZE}' is not a number of bytes, or 0"
  )
endif()
message(STATUS "Stack frame size limit: ${MAX_FRAME_SIZE}")
set(_frame_size_flag "")
if(MAX_FRAME_SIZE GREATER 0)
  set(_frame_size_flag "Wframe-larger-than=${MAX_FRAME_SIZE}")
endif()

# The warning levels, in their own file.  The highest is the last one defined there.
include("${CMAKE_CURRENT_LIST_DIR}/DyninstWarningLevels.cmake")
set(_max_level 1)
while(DEFINED _dyninst_warning_level_${_max_level})
  math(EXPR _max_level "${_max_level} + 1")
endwhile()
math(EXPR _max_level "${_max_level} - 1")

# The choices for DYNINST_WARNING_LEVEL; empty is the project's default
set(_levels "")
foreach(_l RANGE 0 ${_max_level})
  list(APPEND _levels ${_l})
endforeach()
set_property(CACHE DYNINST_WARNING_LEVEL PROPERTY STRINGS "" ${_levels} max)
unset(_levels)

# The level: DYNINST_WARNING_LEVEL when the user sets it, else the repository's
# REQUESTED_WARNING_LEVEL, else the highest
if(NOT "${DYNINST_WARNING_LEVEL}" STREQUAL "")
  set(_level "${DYNINST_WARNING_LEVEL}")
elseif(DEFINED REQUESTED_WARNING_LEVEL)
  set(_level "${REQUESTED_WARNING_LEVEL}")
else()
  set(_level max)
endif()
if("${_level}" STREQUAL "max")
  set(_level ${_max_level})
elseif(NOT "${_level}" MATCHES "^[0-9]+$" OR _level GREATER _max_level)
  message(FATAL_ERROR "Warning level '${_level}' is not 0 to ${_max_level}, or max")
endif()
message(STATUS "Warning level ${_level} of ${_max_level}")

set(REQUESTED_WARNING_FLAGS "")
if(_level GREATER 0)
  foreach(_l RANGE 1 ${_level})
    list(APPEND REQUESTED_WARNING_FLAGS ${_dyninst_warning_level_${_l}})
  endforeach()
endif()

list(APPEND REQUESTED_WARNING_FLAGS ${_project_warning_flags})

if(DYNINST_EXTRA_WARNINGS)
  list(APPEND REQUESTED_WARNING_FLAGS ${DYNINST_EXTRA_WARNINGS})
  message(
    STATUS
    "DYNINST_EXTRA_WARNINGS set, adding extra warnings:  ${DYNINST_EXTRA_WARNINGS}"
  )
endif()

# -Werror does not reach the assembler, so its warnings need its own option
if(DYNINST_WARNINGS_AS_ERRORS)
  list(APPEND REQUESTED_WARNING_FLAGS "Werror" "Wa,--fatal-warnings")
  message(STATUS "DYNINST_WARNINGS_AS_ERRORS set: treating warnings as errors")
endif()

if(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
  include(CheckCCompilerFlag)
  foreach(f IN LISTS REQUESTED_WARNING_FLAGS)
    string(REGEX REPLACE "[^a-zA-Z0-9]" "_" v "HAS_C_FLAG_${f}")
    set(CMAKE_REQUIRED_FLAGS "-${f}")
    check_c_source_compiles(
      "int main(){return 0;}"
      "${v}"
      FAIL_REGEX "warning: *command[- ]line option|-Wunknown-warning-option"
    )
    # Previous two lines are equivalent to below, but also catches a 0 exit status
    # with a warning message output: check_c_compiler_flag("-${f}" "${v}")
    if(${v})
      list(APPEND SUPPORTED_C_WARNING_FLAGS "-${f}")
      if(f MATCHES "^(.*)=[0-9]+$")
        # set generic variable if warning is parameterized with a number
        string(REGEX REPLACE "[^a-zA-Z0-9]" "_" v "HAS_C_FLAG_${CMAKE_MATCH_1}")
        set("${v}" 1)
      endif()
    endif()
  endforeach()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
  include(CheckCXXCompilerFlag)
  foreach(f IN LISTS REQUESTED_WARNING_FLAGS)
    string(REGEX REPLACE "[^a-zA-Z0-9]" "_" v "HAS_CPP_FLAG_${f}")
    set(CMAKE_REQUIRED_FLAGS "-${f}")
    check_cxx_source_compiles(
      "int main(){return 0;}"
      "${v}"
      FAIL_REGEX "warning: *command[- ]line option|-Wunknown-warning-option"
    )
    if(${v})
      list(APPEND SUPPORTED_CXX_WARNING_FLAGS "-${f}")
      if(f MATCHES "^(.*)=[0-9]+$")
        string(REGEX REPLACE "[^a-zA-Z0-9]" "_" v "HAS_CPP_FLAG_${CMAKE_MATCH_1}")
        set("${v}" 1)
      endif()
    endif()
  endforeach()
endif()

unset(CMAKE_REQUIRED_FLAGS)

# -Werror does not reach the linker either.  The flag goes in
# CMAKE_REQUIRED_LIBRARIES, which reaches the link line in every CMake version.
# The Intel compilers link with the GNU linker too.
set(SUPPORTED_LINKER_WARNING_FLAGS "")
if(
  DYNINST_WARNINGS_AS_ERRORS
  AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|Intel|IntelLLVM)$"
  AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|Intel|IntelLLVM)$"
)
  include(CheckCSourceCompiles)
  include(CheckCXXSourceCompiles)
  set(CMAKE_REQUIRED_LIBRARIES "-Wl,--fatal-warnings")
  check_c_source_compiles(
    "int main(){return 0;}"
    HAS_C_LINKER_FATAL_WARNINGS
    FAIL_REGEX "unrecognized|unknown|unused"
  )
  check_cxx_source_compiles(
    "int main(){return 0;}"
    HAS_CXX_LINKER_FATAL_WARNINGS
    FAIL_REGEX "unrecognized|unknown|unused"
  )
  unset(CMAKE_REQUIRED_LIBRARIES)
  if(HAS_C_LINKER_FATAL_WARNINGS AND HAS_CXX_LINKER_FATAL_WARNINGS)
    set(SUPPORTED_LINKER_WARNING_FLAGS "-Wl,--fatal-warnings")
  endif()
endif()

if(MSVC)
  message(STATUS "TODO: Set up custom warning flags for MSVC")
endif()

message(STATUS "Using C warning flags: ${SUPPORTED_C_WARNING_FLAGS}")
message(STATUS "Using CXX warning flags: ${SUPPORTED_CXX_WARNING_FLAGS}")
message(STATUS "Using linker warning flags: ${SUPPORTED_LINKER_WARNING_FLAGS}")

# dyninst_target_warning_flags(<target>)
#   Add the warning flags to a target: SUPPORTED_C_WARNING_FLAGS to its C
#   and assembly (ASM, such as .S) sources and SUPPORTED_CXX_WARNING_FLAGS to
#   its C++ sources, as PRIVATE options, so they do not pass to the targets
#   that link with it.  An assembly source gets the C flags because the C
#   compiler preprocesses it.  An executable, shared library or module also
#   gets SUPPORTED_LINKER_WARNING_FLAGS when it is linked.
#
# dyninst_add_executable(<name> <add_executable arguments>...)
# dyninst_add_library(<name> <add_library arguments>...)
#   add_executable or add_library, then dyninst_target_warning_flags.  An
#   IMPORTED, ALIAS or INTERFACE library compiles nothing, so it gets none.
function(dyninst_target_warning_flags _target)
  target_compile_options(
    ${_target}
    PRIVATE
      "$<$<COMPILE_LANGUAGE:C>:${SUPPORTED_C_WARNING_FLAGS}>"
      "$<$<COMPILE_LANGUAGE:ASM>:${SUPPORTED_C_WARNING_FLAGS}>"
      "$<$<COMPILE_LANGUAGE:CXX>:${SUPPORTED_CXX_WARNING_FLAGS}>"
  )
  get_target_property(_type ${_target} TYPE)
  if(_type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
    target_link_options(${_target} PRIVATE ${SUPPORTED_LINKER_WARNING_FLAGS})
  endif()
endfunction()

# Whether a target compiles sources of its own
function(_dyninst_compiles_sources _target _result)
  get_target_property(_imported ${_target} IMPORTED)
  get_target_property(_aliased ${_target} ALIASED_TARGET)
  get_target_property(_type ${_target} TYPE)
  if(_imported OR _aliased OR _type STREQUAL "INTERFACE_LIBRARY")
    set(${_result} FALSE PARENT_SCOPE)
  else()
    set(${_result} TRUE PARENT_SCOPE)
  endif()
endfunction()

function(dyninst_add_executable _target)
  add_executable(${_target} ${ARGN})
  _dyninst_compiles_sources(${_target} _compiles)
  if(_compiles)
    dyninst_target_warning_flags(${_target})
  endif()
endfunction()

function(dyninst_add_library _target)
  add_library(${_target} ${ARGN})
  _dyninst_compiles_sources(${_target} _compiles)
  if(_compiles)
    dyninst_target_warning_flags(${_target})
  endif()
endfunction()
