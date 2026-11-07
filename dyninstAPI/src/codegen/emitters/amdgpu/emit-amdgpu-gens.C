/*
 * See the dyninst/COPYRIGHT file for copyright information.
 *
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other form of support to you.
 *
 * By your use of Paradyn, you understand and agree that we (or any
 * other person or entity with proprietary rights in Paradyn) are
 * under no obligation to provide either maintenance services,
 * update services, notices of latent defects, or correction of
 * defects for Paradyn.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/*
 * emit-amdgpu-gens.C - the concrete emitter of each gfx9 generation.
 *
 * Every generation packs the same instructions the same way; only its
 * generated tables differ: the format table and the opcode values in
 * amdgpu-<gen>-encoding.h. The numbering of the formats and fields also
 * differs between generations, so the packers are one class template over a
 * generation's tables rather than one class over runtime arrays. Adding a
 * generation is its encoding header, one DYNINST_AMDGPU_GEN_TABLES line and
 * one case in amdgpuEmitter.
 */

#include "codegen/emitters/amdgpu/emit-amdgpu.h"
#include "codegen/emitters/amdgpu/amdgpu-encode.hpp"
#include "codegen/emitters/amdgpu/gfx908/amdgpu-gfx908-encoding.h"
#include "codegen/emitters/amdgpu/gfx90a/amdgpu-gfx90a-encoding.h"
#include "codegen/emitters/amdgpu/gfx940/amdgpu-gfx940-encoding.h"
#include "codegen/emitters/amdgpu/gfx950/amdgpu-gfx950-encoding.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>

// The tables of generation NS that the emitter uses, under the generation's
// own names. A generation whose generated header lacks one of the formats,
// fields or opcodes fails to compile here.
#define DYNINST_AMDGPU_GEN_OP(fmt, name) op::fmt::name,
#define DYNINST_AMDGPU_GEN_TABLES(NS)                                            \
  namespace Dyninst {                                                            \
  namespace NS {                                                                 \
  struct Tables {                                                                \
    using Format = detail::Format;                                               \
    using Field = detail::Field;                                                 \
    static const detail::FormatSpec *formats() { return detail::formats; }       \
    static constexpr Field noField() { return detail::NO_FIELD; }                \
    static constexpr Format sop1() { return detail::ENC_SOP1; }                  \
    static constexpr Format sop2() { return detail::ENC_SOP2; }                  \
    static constexpr Format sopk() { return detail::ENC_SOPK; }                  \
    static constexpr Format sopc() { return detail::ENC_SOPC; }                  \
    static constexpr Format sopp() { return detail::ENC_SOPP; }                  \
    static constexpr Format smem() { return detail::ENC_SMEM; }                  \
    static constexpr Format vop1() { return detail::ENC_VOP1; }                  \
    static constexpr Format vop2() { return detail::ENC_VOP2; }                  \
    static constexpr Format vop3() { return detail::ENC_VOP3; }                  \
    static constexpr Format flat_glbl() { return detail::ENC_FLAT_GLBL; }        \
    static constexpr Format flat_scratch() { return detail::ENC_FLAT_SCRATCH; }  \
    static constexpr Field sdst() { return detail::SDST; }                       \
    static constexpr Field ssrc0() { return detail::SSRC0; }                     \
    static constexpr Field ssrc1() { return detail::SSRC1; }                     \
    static constexpr Field simm16() { return detail::SIMM16; }                   \
    static constexpr Field sdata() { return detail::SDATA; }                     \
    static constexpr Field sbase() { return detail::SBASE; }                     \
    static constexpr Field offset() { return detail::OFFSET; }                   \
    static constexpr Field imm() { return detail::IMM; }                         \
    static constexpr Field vdst() { return detail::VDST; }                       \
    static constexpr Field src0() { return detail::SRC0; }                       \
    static constexpr Field vsrc1() { return detail::VSRC1; }                     \
    static constexpr Field src1() { return detail::SRC1; }                       \
    static constexpr Field src2() { return detail::SRC2; }                       \
    static constexpr Field glc() { return detail::GLC; }                         \
    static constexpr Field addr() { return detail::ADDR; }                       \
    static constexpr Field data() { return detail::DATA; }                       \
    static constexpr Field saddr() { return detail::SADDR; }                     \
    static uint16_t op(AmdgpuOp o) {                                             \
      static const uint16_t ops[] = {DYNINST_AMDGPU_OPS(DYNINST_AMDGPU_GEN_OP)}; \
      return ops[static_cast<std::size_t>(o)];                                   \
    }                                                                            \
  };                                                                             \
  }                                                                              \
  }

DYNINST_AMDGPU_GEN_TABLES(amdgpu_gfx908)
DYNINST_AMDGPU_GEN_TABLES(amdgpu_gfx90a)
DYNINST_AMDGPU_GEN_TABLES(amdgpu_gfx940)
DYNINST_AMDGPU_GEN_TABLES(amdgpu_gfx950)

#undef DYNINST_AMDGPU_GEN_TABLES
#undef DYNINST_AMDGPU_GEN_OP

namespace {

using Dyninst::Register;

// Source operand code that selects a 32-bit literal following the instruction.
constexpr uint32_t LITERAL_OPERAND = 255;

template <class T>
class EmitterAmdgpuGen final : public EmitterAmdgpu {
  using FieldValues = std::initializer_list<std::pair<typename T::Field, uint32_t>>;

  static uint64_t pack(typename T::Format fmt, unsigned opcode, FieldValues fields) {
    return Dyninst::amdgpu_enc::packWordU64(T::formats(), fmt, T::noField(), opcode, fields);
  }

  static void put32(uint32_t word, codeGen &gen) { gen.copy(&word, sizeof word); }

public:
  void rawSop1(unsigned opcode, Register dest, Register src0, bool hasLiteral, uint32_t literal,
               codeGen &gen) override {
    uint64_t const word = pack(T::sop1(), opcode, {{T::sdst(), dest}, {T::ssrc0(), src0}});
    put32(static_cast<uint32_t>(word), gen);
    if (hasLiteral)
      put32(literal, gen);
  }

  void rawSop2(unsigned opcode, Register dest, Register ssrc0, Register ssrc1, codeGen &gen) override {
    // Only one source can be the literal.
    assert(!(ssrc0 == LITERAL_OPERAND && ssrc1 == LITERAL_OPERAND));
    uint64_t const word =
        pack(T::sop2(), opcode, {{T::sdst(), dest}, {T::ssrc0(), ssrc0}, {T::ssrc1(), ssrc1}});
    put32(static_cast<uint32_t>(word), gen);
  }

  void rawSop2WithSrc1Literal(unsigned opcode, Register dest, Register ssrc0, uint32_t literal,
                              codeGen &gen) override {
    rawSop2(opcode, dest, ssrc0, LITERAL_OPERAND, gen);
    put32(literal, gen);
  }

  void rawSopK(unsigned opcode, Register dest, int16_t simm16, codeGen &gen) override {
    uint64_t const word =
        pack(T::sopk(), opcode, {{T::sdst(), dest}, {T::simm16(), static_cast<uint16_t>(simm16)}});
    put32(static_cast<uint32_t>(word), gen);
  }

  void rawSopC(unsigned opcode, Register ssrc0, Register ssrc1, codeGen &gen) override {
    uint64_t const word = pack(T::sopc(), opcode, {{T::ssrc0(), ssrc0}, {T::ssrc1(), ssrc1}});
    put32(static_cast<uint32_t>(word), gen);
  }

  void rawSopP(unsigned opcode, int16_t simm16, codeGen &gen) override {
    uint64_t const word = pack(T::sopp(), opcode, {{T::simm16(), static_cast<uint16_t>(simm16)}});
    put32(static_cast<uint32_t>(word), gen);
  }

  // `sbase` is the index of the base SGPR pair (its first SGPR halved). The
  // SBASE field stores an SGPR number with its low bit implied, so it is given
  // sbase << 1. The address is sgpr[sbase] + the signed byte offset (IMM = 1),
  // except for S_DCACHE_WB, which has no address (IMM = 0).
  void rawSmem(unsigned opcode, uint64_t sdata, uint64_t sbase, uint64_t offset, codeGen &gen) override {
    uint32_t const imm = (opcode == toOpCode(AmdgpuOp::S_DCACHE_WB)) ? 0 : 1;
    uint64_t const word =
        pack(T::smem(), opcode,
             {{T::sdata(), static_cast<uint32_t>(sdata)}, {T::sbase(), static_cast<uint32_t>(sbase << 1)},
              {T::offset(), static_cast<uint32_t>(offset)}, {T::imm(), imm}});
    gen.copy(&word, sizeof word);
  }

  void rawVop1Reg(unsigned opcode, uint32_t vdst, uint32_t src0, codeGen &gen) override {
    uint64_t const word = pack(T::vop1(), opcode, {{T::vdst(), vdst}, {T::src0(), src0}});
    put32(static_cast<uint32_t>(word), gen);
  }

  void rawVop1Imm(unsigned opcode, uint32_t vdst, uint32_t literal, codeGen &gen) override {
    uint64_t const word = pack(T::vop1(), opcode, {{T::vdst(), vdst}, {T::src0(), LITERAL_OPERAND}});
    put32(static_cast<uint32_t>(word), gen);
    put32(literal, gen);
  }

  void rawVop2(unsigned opcode, uint32_t vdst, uint32_t vsrc1, uint32_t src0, codeGen &gen) override {
    uint64_t const word = pack(T::vop2(), opcode, {{T::vdst(), vdst}, {T::vsrc1(), vsrc1}, {T::src0(), src0}});
    put32(static_cast<uint32_t>(word), gen);
  }

  // VOP3a is a 64-bit encoding with three 9-bit source operand codes.
  void rawVop3a(unsigned opcode, uint32_t vdst, uint32_t src0, uint32_t src1, uint32_t src2,
                codeGen &gen) override {
    uint64_t const word = pack(T::vop3(), opcode,
                               {{T::vdst(), vdst}, {T::src0(), src0}, {T::src1(), src1}, {T::src2(), src2}});
    gen.copy(&word, sizeof word);
  }

  // `seg` selects global (2) or scratch (1) addressing. `offset` is the 13-bit signed field.
  void rawFlatGlobal(unsigned opcode, uint32_t vdst, uint32_t addr, uint32_t data, uint32_t saddr,
                     int32_t offset, codeGen &gen, bool glc, uint32_t seg) override {
    typename T::Format const fmt = (seg == 1) ? T::flat_scratch() : T::flat_glbl();
    uint64_t const word =
        pack(fmt, opcode,
             {{T::offset(), static_cast<uint32_t>(offset) & 0x1fffu}, {T::glc(), glc ? 1u : 0u},
              {T::addr(), addr}, {T::data(), data}, {T::saddr(), saddr}, {T::vdst(), vdst}});
    gen.copy(&word, sizeof word);
  }

  uint16_t toOpCode(AmdgpuOp op) const override { return T::op(op); }
};

} // namespace

EmitterAmdgpu *amdgpuEmitter(Dyninst::Architecture arch) {
  static EmitterAmdgpuGen<Dyninst::amdgpu_gfx908::Tables> gfx908;
  static EmitterAmdgpuGen<Dyninst::amdgpu_gfx90a::Tables> gfx90a;
  static EmitterAmdgpuGen<Dyninst::amdgpu_gfx940::Tables> gfx940;
  static EmitterAmdgpuGen<Dyninst::amdgpu_gfx950::Tables> gfx950;
  switch (Dyninst::toAmdgpuArch(arch)) {
    case Dyninst::AmdgpuArch::gfx908: return &gfx908;
    case Dyninst::AmdgpuArch::gfx90a: return &gfx90a;
    case Dyninst::AmdgpuArch::gfx940: return &gfx940;
    case Dyninst::AmdgpuArch::gfx950: return &gfx950;
    case Dyninst::AmdgpuArch::unsupported: return nullptr;
  }
  return nullptr;
}
