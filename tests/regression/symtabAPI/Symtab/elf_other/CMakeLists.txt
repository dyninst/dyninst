include_guard(GLOBAL)

# The test program reads its own symbol table. With 'write' it also writes
# itself, which needs code generation for the host.
dyninst_add_test_executable(
  symtab_elf_other
  SOURCE_FILES check_elf_other.cpp
  DEPS symtabAPI
)

dyninst_add_test(symtab_elf_other TYPE regression COMMAND symtab_elf_other)

dyninst_add_test(
  symtab_elf_other_write
  TYPE regression
  COMMAND symtab_elf_other write
  REQUIRES native
)
