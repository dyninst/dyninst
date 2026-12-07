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

    struct unknown_instruction {
      using callback_t = Instruction (*)(buffer);
      static void register_callback(callback_t);
      static callback_t unregister_callback();

      // Install Dyninst's built-in callback for x86-64 byte sequences that
      // InstructionAPI cannot decode. It is backed by Zydis and only recovers
      // the length and mnemonic of the instruction. It returns an instruction
      // of that length with entry ID e_undecoded, so the decoder and the
      // parser can continue past it. Such an instruction has no operands and
      // counts as reading and writing every register; dyninstAPI won't
      // instrument a function that contains one. An instruction Zydis
      // identifies as a control transfer stays invalid. Only x86-64 decoders
      // use the built-in callback; a callback set with register_callback() is
      // used by decoders of every architecture.
      // Returns true if a callback was installed, or false if Dyninst was built
      // without Zydis support (in which case nothing changes).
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
