#=========================================================================
# LanguageStandards.cmake
#
# Configure C++ and C Language API and ABI standards for Dyninst
#
#=========================================================================

#
# C/C++ language standard cmake options.
#

# The standards Dyninst can build with: those this CMake knows, without
# the ones before C11 and C++11, so a newer CMake adds its new standards
# here and to the menus in ccmake and cmake-gui.  The two-digit years
# wrap, so the old ones are removed by name.
foreach(_lang CXX C)
  string(TOLOWER ${_lang} _l)
  get_property(_known GLOBAL PROPERTY CMAKE_${_lang}_KNOWN_FEATURES)
  list(FILTER _known INCLUDE REGEX "^${_l}_std_")
  list(TRANSFORM _known REPLACE "^${_l}_std_" "")
  list(REMOVE_ITEM _known 90 98 99)
  list(SORT _known)
  set(_dyninst_${_l}_standards ${_known})
endforeach()

set(DYNINST_CXX_LANGUAGE_STANDARD "11" CACHE STRING "C++ language standard version.")
set_property(
  CACHE DYNINST_CXX_LANGUAGE_STANDARD
  PROPERTY STRINGS ${_dyninst_cxx_standards}
)
set(DYNINST_C_LANGUAGE_STANDARD "11" CACHE STRING "C language standard version.")
set_property(CACHE DYNINST_C_LANGUAGE_STANDARD PROPERTY STRINGS ${_dyninst_c_standards})

# Stop on a standard Dyninst can't use or this CMake doesn't know
foreach(_lang CXX C)
  string(TOLOWER ${_lang} _l)
  set(_std "${DYNINST_${_lang}_LANGUAGE_STANDARD}")
  set(_list ${_dyninst_${_l}_standards})
  if(NOT "${_std}" IN_LIST _list)
    string(REPLACE ";" ", " _list "${_list}")
    message(
      FATAL_ERROR
      "DYNINST_${_lang}_LANGUAGE_STANDARD is '${_std}'.  With CMake ${CMAKE_VERSION} it can be ${_list}.  A newer CMake may know more."
    )
  endif()
endforeach()
unset(_lang)
unset(_l)
unset(_known)
unset(_std)
unset(_list)

#
# --------  C++ language features ----------------
#

# Disable compiler-specific C++ language extensions (e.g., gnu++11)
set(CMAKE_CXX_EXTENSIONS OFF)

# Require C++11 support
set(CMAKE_CXX_STANDARD ${DYNINST_CXX_LANGUAGE_STANDARD})
message(STATUS "C++ language standard:  ${DYNINST_CXX_LANGUAGE_STANDARD}")
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Require the standards-compliant C++11 ABI for gcc
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "6.0")
    message(FATAL_ERROR "Dyninst requires gcc >= 6.0")
  endif()
endif()

#
# --------  C language features ----------------
#

# Disable compiler-specific C language extensions (e.g., gnu99)
set(CMAKE_C_EXTENSIONS OFF)

# Require C11 support
set(CMAKE_C_STANDARD ${DYNINST_C_LANGUAGE_STANDARD})
message(STATUS "C language standard:  ${DYNINST_C_LANGUAGE_STANDARD}")
set(CMAKE_C_STANDARD_REQUIRED ON)
