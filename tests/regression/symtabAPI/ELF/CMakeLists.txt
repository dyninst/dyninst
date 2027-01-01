include_guard(GLOBAL)

dyninst_add_test_executable(
  lsda_encoding_check
  SOURCE_FILES lsda_encoding.cpp
  DEPS symtabAPI
)

foreach(kind IN ITEMS pcrel omit invalid oversized)
  dyninst_add_library(lsda_${kind} SHARED lsda_fixture.S)
  set_target_properties(lsda_${kind} PROPERTIES LINKER_LANGUAGE C)
  target_link_options(lsda_${kind} PRIVATE -nostdlib)
  if(NOT kind STREQUAL "pcrel")
    target_compile_definitions(lsda_${kind} PRIVATE OMIT_LPSTART)
  endif()
  if(kind STREQUAL "invalid")
    target_compile_definitions(lsda_${kind} PRIVATE INVALID_FORMAT)
  endif()
  if(kind STREQUAL "oversized")
    target_compile_definitions(lsda_${kind} PRIVATE OVERSIZED_TABLE)
  endif()

  # Bound the original infinite-loop regression.
  dyninst_add_test(
    symtabAPI_lsda_${kind}
    TYPE regression
    COMMAND lsda_encoding_check $<TARGET_FILE:lsda_${kind}> ${kind}
    PROPERTIES TIMEOUT 5
  )
endforeach()

# An aarch64 library with a TLSDESC relocation in .rela.plt. It is read and
# rewritten, never run, so the test runs on any host.
dyninst_add_test_executable(plt_tlsdesc SOURCE_FILES plt_tlsdesc.cpp DEPS symtabAPI)
dyninst_add_test(
  symtabAPI_plt_tlsdesc_aarch64
  TYPE regression
  COMMAND
    plt_tlsdesc "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/plt_stubs/aarch64/libtlsdesc.so"
    ext_func 0x2a0 ext_tls "${CMAKE_CURRENT_BINARY_DIR}/libtlsdesc.rewritten.so"
  REQUIRES test_binaries native
)

# An x86_64 library whose .strtab is as large as its .dynsym. Rewriting it must
# keep the names of .symtab. It is read and rewritten, never run.
dyninst_add_test_executable(
  nonalloc_section_lookup
  SOURCE_FILES nonalloc_section_lookup.cpp
  DEPS symtabAPI
)
dyninst_add_test(
  symtabAPI_nonalloc_section_lookup
  TYPE regression
  COMMAND
    nonalloc_section_lookup
    "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/nonalloc_section_lookup/x86_64/libstrtab.so"
    "${CMAKE_CURRENT_BINARY_DIR}/libstrtab.rewritten.so"
  REQUIRES test_binaries
)

# Libraries in test_binaries (symtabAPI/dynsym_version) whose relocations name
# one of two versions of a function, foo@V1 and foo@@V2, both dynamic symbols
# named "foo". They are prebuilt, since which relocations a library gets
# depends on the linker, and read, never run, so every architecture's file is
# checked on any host. Each relocation's symbol must be the one it names by
# index.
dyninst_add_test_executable(
  plt_symbol_version_check
  SOURCE_FILES plt_symbol_version.cpp
  DEPS symtabAPI
)
foreach(arch IN ITEMS x86_64 ppc64le)
  dyninst_add_test(
    symtabAPI_plt_symbol_version_${arch}
    TYPE regression
    COMMAND
      plt_symbol_version_check
      "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/dynsym_version/${arch}/libsymver.so"
    REQUIRES test_binaries
  )
endforeach()

# The .rela.dyn relocation for &foo. That table is private
# (ObjectELF::getDynRelocs), so the check includes Object-elf.h, which needs the
# internal ELF and DWARF headers.
dyninst_add_test_executable(
  rela_dyn_symbol_version_check
  SOURCE_FILES rela_dyn_symbol_version.cpp
  DEPS symtabAPI dynElf dynDwarf
)
foreach(arch IN ITEMS x86_64 ppc64le)
  dyninst_add_test(
    symtabAPI_rela_dyn_symbol_version_${arch}
    TYPE regression
    COMMAND
      rela_dyn_symbol_version_check
      "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/dynsym_version/${arch}/libsymver_addr.so"
    REQUIRES test_binaries
  )
endforeach()

# An IRELATIVE relocation in .rela.plt, which names no symbol, beside an unnamed
# dynamic symbol. The IRELATIVE entry's symbol must stay the resolver.
dyninst_add_test_executable(
  plt_irelative_check
  SOURCE_FILES plt_irelative.cpp
  DEPS symtabAPI
)
dyninst_add_test(
  symtabAPI_plt_irelative
  TYPE regression
  COMMAND
    plt_irelative_check
    "${DYNINST_TEST_BINARIES_DIR}/symtabAPI/dynsym_version/x86_64/libirelative.so"
  REQUIRES test_binaries
)
