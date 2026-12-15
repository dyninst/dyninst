# The requirements tests name in dyninst_add_test(... REQUIRES ...). See
# DyninstAddTest.cmake. Each condition is evaluated where the test is added.
#
# DyninstCommonTestRequirements.cmake defines the ones every Dyninst repository can
# use: test_binaries, dynamic, static_exe, codegen:<arch>, host:<arch> and native.
# The ones below are Dyninst's own.

include_guard(GLOBAL)

include(DyninstAddTest)
include(DyninstCommonTestRequirements)

# Every Dyninst library, the arguments static_lib:<lib> accepts
get_property(_dyninst_libraries GLOBAL PROPERTY DYNINST_LIBRARIES)

dyninst_test_requirement(
  capstone
  WHEN DYNINST_ENABLE_CAPSTONE
  REASON "needs Capstone (DYNINST_ENABLE_CAPSTONE=OFF)"
)
dyninst_test_requirement(
  zydis
  WHEN DYNINST_ENABLE_ZYDIS
  REASON "needs Zydis (DYNINST_ENABLE_ZYDIS=OFF)"
)
dyninst_test_requirement(objdump WHEN CMAKE_OBJDUMP REASON "objdump not found")
# symtabAPI/src/emitElfStatic-<arch>.C: only x86 and ppc64 implement linking an
# object into a static executable; the other architectures assert.
dyninst_test_requirement(
  static_link_objects
  WHEN DYNINST_CODEGEN_ARCH_X86_64 OR DYNINST_CODEGEN_ARCH_PPC64LE
  REASON
    "linking objects into a static executable is implemented only for x86_64 and ppc64le"
)
dyninst_test_requirement(
  static_lib:<arg>
  WHEN TARGET <arg>_static
  VALUES ${_dyninst_libraries}
  REASON "needs the static library <arg>_static (ENABLE_STATIC_LIBS=OFF)"
)
dyninst_test_requirement(
  userns
  WHEN DYNINST_ENABLE_USERNS_TESTS
  REASON "needs unprivileged user namespaces (DYNINST_ENABLE_USERNS_TESTS=OFF)"
)
