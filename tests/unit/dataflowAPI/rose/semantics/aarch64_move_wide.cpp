// Move wide immediates: MOVZ, MOVN and MOVK.
#include "aarch64_semantics.h"

#include <cstdlib>

int main() {
  using rose_semantics_aarch64::exact_case;
  using rose_semantics_aarch64::reg;
  namespace a64 = Dyninst::aarch64;

  // Each row gives the whole value SymEval computes for the destination, as AST::format()
  // prints it. V([r]:1000) is the value of r before the instruction, which the test places
  // at address 0x1000. The 16-bit immediate goes to bits [pos+15:pos], pos = hw * 16: MOVZ
  // and MOVN start from zero, MOVK keeps the other bits of the destination, and MOVN
  // inverts the result. The immediate prints already shifted into place (<shl>(imm, pos)), as
  // the decoder gives it; the immediate and the shift amount both print with a size of
  // 2^64-1, the width SymEval reads a shifted operand with. On a W register the value is
  // 32 bits wide.

  // clang-format off
  exact_case const cases[] = {
    // MOVZ: zero with the field cleared (0xffffffff0000ffff), or 0x1234 << 16.
    {"movz  x0, #0x1234, lsl #16", 0xD2A24680, reg(a64::x0),
     "<or>(<and>(<0:64>,<18446744069414649855:64>,),<shl>(<4660:18446744073709551615>,<16:18446744073709551615>,),)"},
    // MOVK at lsl #0 keeps x0 except bits 15:0 (0xffffffffffff0000).
    {"movk  x0, #0x5678", 0xF28ACF00, reg(a64::x0),
     "<or>(<and>(<V([x0]:1000)>,<18446744073709486080:64>,),<shl>(<22136:18446744073709551615>,<0:18446744073709551615>,),)"},
    // MOVK at lsl #48 keeps bits 47:0 (0x0000ffffffffffff).
    {"movk  x0, #0xbeef, lsl #48", 0xF2F7DDE0, reg(a64::x0),
     "<or>(<and>(<V([x0]:1000)>,<281474976710655:64>,),<shl>(<48879:18446744073709551615>,<48:18446744073709551615>,),)"},
    // MOVN inverts: ~1.
    {"movn  x0, #0x1", 0x92800020, reg(a64::x0),
     "<invert>(<or>(<and>(<0:64>,<18446744073709486080:64>,),<shl>(<1:18446744073709551615>,<0:18446744073709551615>,),),)"},
    // MOVZ on a W register: 32-bit zero with the field cleared (0x0000ffff), or 0x1234 << 16.
    {"movz  w0, #0x1234, lsl #16", 0x52A24680, reg(a64::x0),
     "<or>(<and>(<0:32>,<65535:32>,),<shl>(<4660:18446744073709551615>,<16:18446744073709551615>,),)"},
    // MOVN on a W register inverts a 32-bit value: 0xfffffffe, not 0xfffffffffffffffe.
    {"movn  w0, #0x1", 0x12800020, reg(a64::x0),
     "<invert>(<or>(<and>(<0:32>,<4294901760:32>,),<shl>(<1:18446744073709551615>,<0:18446744073709551615>,),),)"},
    // MOVK on a W register keeps bits 15:0 of the 32-bit value.
    {"movk  w0, #0x1, lsl #16", 0x72A00020, reg(a64::x0),
     "<or>(<and>(<V([x0]:1000)>,<65535:32>,),<shl>(<1:18446744073709551615>,<16:18446744073709551615>,),)"},
  };
  // clang-format on

  return rose_semantics_aarch64::check_exact(cases) ? EXIT_SUCCESS : EXIT_FAILURE;
}
