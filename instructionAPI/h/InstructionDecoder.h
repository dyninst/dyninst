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

#if !defined(INSTRUCTION_DECODER_H)
#define INSTRUCTION_DECODER_H

#include "Instruction.h"

#include <stddef.h>

namespace Dyninst { namespace InstructionAPI {
  class InstructionDecoderImpl;

  class DYNINST_EXPORT InstructionDecoder {
    friend class Instruction;

  public:
    static constexpr auto maxInstructionLength = Instruction::maxInstructionLength;

    InstructionDecoder(const unsigned char* buffer, size_t size, Architecture arch);
    InstructionDecoder(const void* buffer, size_t size, Architecture arch);

    DYNINST_EXPORT ~InstructionDecoder() = default;
    DYNINST_EXPORT InstructionDecoder(const InstructionDecoder& o) = default;
    DYNINST_EXPORT InstructionDecoder& operator=(const InstructionDecoder& o) = default;

    Instruction decode();
    Instruction decode(const unsigned char* buffer);

    struct DYNINST_EXPORT buffer {
      const unsigned char* start;
      const unsigned char* end;

      buffer(const unsigned char* b, unsigned int len) : start(b), end(b + len) {}

      buffer(const void* b, unsigned int len)
          : start(reinterpret_cast<const unsigned char*>(b)), end(start + len) {}

      buffer(const unsigned char* b, const unsigned char* e) : start(b), end(e) {}
    };

    // A callback the decoder calls when it cannot decode the bytes at the
    // current position.  It gets a copy of up to maxInstructionLength bytes
    // and returns one of:
    //  - Instruction{} (size 0) if it can't decode them either;
    //  - an instruction with entry ID e_undecoded (on any architecture) and
    //    the right size if it knows the size but not the operands.  It
    //    counts as reading and writing every register but the PC, and
    //    dyninstAPI won't instrument a function that contains one;
    //  - a fully decoded instruction, with its operands;
    //  - an invalid instruction of the right size for a control transfer
    //    whose targets it can't give; the parser ends the block there.
    // Don't return e_nop for an instruction that only looks like a no-op.
    // There is one callback for the process; both decode() overloads use it.
    struct unknown_instruction {
      using callback_t = Instruction (*)(buffer);
      static void register_callback(callback_t);
      static callback_t unregister_callback();

      // Install Dyninst's built-in callback, which uses Zydis to find the
      // length and mnemonic of an x86-64 instruction and returns e_undecoded
      // (or Instruction{} for a control transfer, so the decoder's own invalid
      // instruction is used and the parser ends the block there).  Only x86-64
      // decoders use it; a callback set with register_callback() is used by
      // decoders of every architecture.  A build with Zydis installs it by
      // default.  Returns false, and changes nothing, if Dyninst was built
      // without Zydis.
      static bool register_default_callback();

      unknown_instruction() = delete;
      ~unknown_instruction() = delete;
    };

  private:
    buffer m_buf;
    boost::shared_ptr<InstructionDecoderImpl> m_Impl;
  };

}}

#endif
