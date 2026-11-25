include_guard(GLOBAL)

dyninst_add_test_executable(
  plt_stubs_image
  SOURCE_FILES plt_stubs_image.cpp
  DEPS dyninstAPI plt_expectations
)

# Unlike the symtabAPI and parseAPI tests over these binaries, this one goes
# through BPatch, which opens only an object Dyninst generates code for.  An
# x86-64 build generates code for i686 as well, which is what codegen:i386
# asks for.
set(
  _binaries
  x86_64/dyn
  x86_64/dyn.cet
  x86_64/dyn.cet.nobnd
  x86_64/dyn.pie
  i686/dyn
  i686/dyn.cet
  i686/dyn.pie
  i686/dyn.pie.cet
  i686/dyn.pie.cet.lazy
  i686/dyn.pie.cet.stripped
  aarch64/dyn
  aarch64/dyn.bti-pac
  riscv64/dyn
  riscv64/dyn.zicfilp
)

set(_dir "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/plt_stubs")
foreach(_b ${_binaries})
  string(REPLACE "/" "_" _name "${_b}")
  get_filename_component(_arch "${_b}" DIRECTORY)
  if(_arch STREQUAL "i686")
    set(_arch "i386")
  endif()
  # Nothing here instruments, so the runtime library is never loaded, but
  # BPatch's constructor reports it missing and a SERIOUS line in a CI log
  # reads like a broken test.  For an i686 binary it still reports the 32-bit
  # library missing, which an x86-64 build doesn't make.
  dyninst_add_test(
    dyninstAPI_plt_stubs_${_name}
    TYPE regression
    COMMAND plt_stubs_image "${_dir}/${_b}" "${_dir}/${_b}.linkage"
    REQUIRES test_binaries codegen:${_arch}
    PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
  )
endforeach()
