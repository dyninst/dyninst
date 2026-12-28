include_guard(GLOBAL)

# The test program reads its own symbol table.
dyninst_add_test(
  symtab_elf_other
  TYPE regression
  SOURCE_FILES check_elf_other.cpp
  DEPS symtabAPI
)
