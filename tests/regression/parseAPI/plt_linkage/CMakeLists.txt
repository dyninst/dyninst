include_guard(GLOBAL)

dyninst_add_test_executable(
  plt_linkage
  SOURCE_FILES plt_linkage.cpp
  DEPS parseAPI plt_expectations
)

# ppc64le has no .linkage file: its call stubs carry no @plt label for the
# expectation to be read from.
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
  i686/dyn.pie.cet.gotorder
  aarch64/dyn
  aarch64/dyn.bti-pac
  riscv64/dyn
  riscv64/dyn.zicfilp
)

set(_dir "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/plt_stubs")
foreach(_b ${_binaries})
  string(REPLACE "/" "_" _name "${_b}")
  dyninst_add_test(
    parseAPI_plt_linkage_${_name}
    TYPE regression
    COMMAND plt_linkage "${_dir}/${_b}" "${_dir}/${_b}.linkage"
    REQUIRES test_binaries
  )
endforeach()
