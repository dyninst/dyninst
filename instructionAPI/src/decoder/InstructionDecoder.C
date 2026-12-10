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

#include "Instruction.h"
#include "InstructionDecoder.h"
#include "InstructionDecoderImpl.h"
#include "entryIDs.h"

#include <algorithm>
#include <array>

#if defined(DYNINST_ENABLE_ZYDIS)
#include <Zydis/Zydis.h>
#endif

namespace {
  namespace ia = Dyninst::InstructionAPI;
  using ui = ia::InstructionDecoder::unknown_instruction;
#if defined(DYNINST_ENABLE_ZYDIS)
  // Built-in "unknown instruction" callback for x86-64. InstructionAPI calls
  // this when it cannot decode a byte sequence; we use Zydis to recover the
  // instruction's length and mnemonic.
  //
  // An instruction Zydis says transfers control (a branch, call, return,
  // system call or interrupt) stays invalid: stepping over it would invent a
  // fallthrough and lose its targets.  Any other instruction is returned as a
  // valid instruction of the right length with entry ID e_undecoded, so a
  // parse continues past it.  It has no operands.  Instead it reads and
  // writes every register (see Operation::SetUpNonOperandData), and
  // dyninstAPI won't instrument a function that contains one.  The mnemonic
  // is Zydis's, for display.
  bool zydis_transfers_control(ZydisDecodedInstruction const& insn) {
    if(insn.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE) {
      return true;
    }
    switch(insn.meta.category) {
      case ZYDIS_CATEGORY_CALL:
      case ZYDIS_CATEGORY_COND_BR:
      case ZYDIS_CATEGORY_UNCOND_BR:
      case ZYDIS_CATEGORY_RET:
      case ZYDIS_CATEGORY_SYSCALL:
      case ZYDIS_CATEGORY_SYSRET:
      case ZYDIS_CATEGORY_INTERRUPT:
        return true;
      default:
        return false;
    }
  }

  ia::Instruction zydis_unknown_instruction_callback(ia::InstructionDecoder::buffer seqn) {
    using namespace Dyninst;
    auto const buf_len = static_cast<size_t>(seqn.end - seqn.start);

    ZydisDecoder decoder;
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);

    ZydisDecodedInstruction insn;
    ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
    ZyanStatus status =
        ZydisDecoderDecodeFull(&decoder, seqn.start, buf_len, &insn, operands);
    if(!ZYAN_SUCCESS(status) || zydis_transfers_control(insn)) {
      return ia::Instruction{};
    }
    char const* mnemonic = ZydisMnemonicGetString(insn.mnemonic);
    return ia::Instruction{ia::Operation{e_undecoded, mnemonic ? mnemonic : "undecoded", Arch_x86_64},
                           insn.length, seqn.start, Arch_x86_64};
  }
  constexpr ui::callback_t builtin_callback{zydis_unknown_instruction_callback};
  constexpr Dyninst::Architecture builtin_callback_arch{Dyninst::Arch_x86_64};
#else
  constexpr ui::callback_t builtin_callback{nullptr};
  constexpr Dyninst::Architecture builtin_callback_arch{Dyninst::Arch_none};
#endif
  ui::callback_t callback{builtin_callback};

  // The instruction the unknown-instruction callback makes of the bytes at
  // `bytes`, which the decoder for `arch` could not decode, or an invalid
  // instruction if no callback applies.  The callback is shared by every
  // decoder; the built-in one decodes x86-64, so it only stands in for an
  // x86-64 decoder.  Both decode() overloads use this, so that they agree on
  // what an instruction is: code that steps through instructions by their
  // size must not see a zero-length invalid instruction where the parser
  // accepted one.
  ia::Instruction recover_unknown(Dyninst::Architecture arch, ia::InstructionDecoder::buffer bytes) {
    bool const callback_applies{::callback != nullptr &&
                                (::callback != builtin_callback || arch == builtin_callback_arch)};
    if(!callback_applies) {
      return ia::Instruction{};
    }
    auto const buf_len = static_cast<unsigned int>(bytes.end - bytes.start);
    auto const max_len = ia::InstructionDecoder::maxInstructionLength;
    auto const size = (max_len < buf_len) ? max_len : buf_len;

    // Don't let the user modify the real byte stream
    std::array<unsigned char, max_len> buf{};
    std::copy_n(bytes.start, size, buf.data());
    return ::callback(ia::InstructionDecoder::buffer{buf.data(), buf.data() + size});
  }
}

using namespace std;

namespace Dyninst { namespace InstructionAPI {
  DYNINST_EXPORT InstructionDecoder::InstructionDecoder(const unsigned char* buffer_, size_t size,
                                                        Architecture arch)
      : m_buf(buffer_, size) {
    m_Impl = InstructionDecoderImpl::makeDecoderImpl(arch);
  }

  DYNINST_EXPORT InstructionDecoder::InstructionDecoder(const void* buffer_, size_t size,
                                                        Architecture arch)
      : m_buf(reinterpret_cast<const unsigned char*>(buffer_), size) {
    m_Impl = InstructionDecoderImpl::makeDecoderImpl(arch);
  }

  DYNINST_EXPORT Instruction InstructionDecoder::decode() {
    if(m_buf.start >= m_buf.end)
      return Instruction();
    Instruction const& ins = m_Impl->decode(m_buf);
    if(ins.isLegalInsn()) {
      return ins;
    }
    Instruction recovered{recover_unknown(m_Impl->getArch(), m_buf)};
    if(recovered.size() == 0) {
      return ins;
    }
    m_buf.start += recovered.size();
    return recovered;
  }

  DYNINST_EXPORT Instruction InstructionDecoder::decode(const unsigned char* b) {
    buffer tmp(b, b + maxInstructionLength);
    Instruction const& ins = m_Impl->decode(tmp);
    if(ins.isLegalInsn()) {
      return ins;
    }
    Instruction recovered{recover_unknown(m_Impl->getArch(), buffer{b, b + maxInstructionLength})};
    if(recovered.size() == 0) {
      return ins;
    }
    return recovered;
  }

  using cbt = InstructionDecoder::unknown_instruction::callback_t;

  void InstructionDecoder::unknown_instruction::register_callback(cbt cb) { ::callback = cb; }

  cbt InstructionDecoder::unknown_instruction::unregister_callback() {
    auto c = ::callback;
    ::callback = nullptr;
    return c;
  }

  bool InstructionDecoder::unknown_instruction::register_default_callback() {
#if defined(DYNINST_ENABLE_ZYDIS)
    register_callback(zydis_unknown_instruction_callback);
    return true;
#else
    return false;
#endif
  }
}}
