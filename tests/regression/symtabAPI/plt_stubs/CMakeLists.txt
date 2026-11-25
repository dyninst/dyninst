include_guard(GLOBAL)

# None of these is built for the host: SymtabAPI reads any architecture, and
# the bugs they cover were all invisible to a runner of a single one.
dyninst_add_test_executable(
  plt_stubs
  SOURCE_FILES plt_stubs.cpp
  DEPS symtabAPI plt_expectations
)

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
  ppc64le/dyn
  riscv64/dyn
  riscv64/dyn.zicfilp
)

set(_dir "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/plt_stubs")
foreach(_b ${_binaries})
  string(REPLACE "/" "_" _name "${_b}")
  dyninst_add_test(
    symtabAPI_plt_stubs_${_name}
    TYPE regression
    COMMAND plt_stubs "${_dir}/${_b}" "${_dir}/${_b}.expected"
    REQUIRES test_binaries
  )
endforeach()
