include_guard(GLOBAL)

# The index of each jump table is calculated in a register narrower than 64 bits
# and wraps at that width (#2766): an add past the top of a byte, a subtraction
# below 0 after a check of the upper bound only, an add past the top after a check
# of the lower bound only, a 16-bit index, a sign extension, a high-byte register,
# and a byte of a value checked in 64 bits.
#
# byte_add_wraps has three jumps whose tables follow each other; the others have
# one jump each.
dyninst_add_test_executable(
  JumpTableIndexWidth
  SOURCE_FILES jtIndexWidth.cpp
  DEPS parseAPI
  REQUIRES test_binaries
)
set(_fpath "${DYNINST_TEST_BINARIES_DIR}/parseAPI/JumpTableCases/x86_64")

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_byte_add_wraps
  TYPE regression
  COMMAND
    JumpTableIndexWidth "${_fpath}/byte_add_wraps.so" byte_add_sign_bit=256
    byte_add_wraps=4 byte_index=256
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_sub_one_32bit
  TYPE regression
  COMMAND JumpTableIndexWidth "${_fpath}/sub_one_32bit.so" sub_one_32bit=9
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_sub_after_upper_check
  TYPE regression
  COMMAND
    JumpTableIndexWidth "${_fpath}/sub_after_upper_check.so" sub_after_upper_check=13
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_lea_after_lower_check
  TYPE regression
  COMMAND
    JumpTableIndexWidth "${_fpath}/lea_after_lower_check.so" lea_after_lower_check=102
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_word_index
  TYPE regression
  COMMAND JumpTableIndexWidth "${_fpath}/word_index.so" word_index=6
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_sign_extended_byte
  TYPE regression
  COMMAND JumpTableIndexWidth "${_fpath}/sign_extended_byte.so" sign_extended_byte=256
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_sign_extended_byte_checked
  TYPE regression
  COMMAND
    JumpTableIndexWidth "${_fpath}/sign_extended_byte_checked.so"
    sign_extended_byte_checked=6
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_high_byte
  TYPE regression
  COMMAND JumpTableIndexWidth "${_fpath}/high_byte.so" high_byte=4
  REQUIRES test_binaries host:x86_64
)

dyninst_add_test(
  parseAPI_JumpTableIndexWidth_wide_check_narrow_use
  TYPE regression
  COMMAND
    JumpTableIndexWidth "${_fpath}/wide_check_narrow_use.so" wide_check_narrow_use=16
  REQUIRES test_binaries host:x86_64
)
