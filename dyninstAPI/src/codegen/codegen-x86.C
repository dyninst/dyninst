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

#include <assert.h>
#include <stdio.h>
#include <map>
#include <string>
#include "common/src/ia32_locations.h"
#include "codegen/codegen.h"
#include "debug.h"
#include "addressSpace.h"
#include "arch-regs-x86.h"
#include "InstructionDecoder.h"
#include "Instruction.h"

#include "emit-x86.h"
#include "inst-x86.h"

#include "StackMod/StackAccess.h"

#include "unaligned_memory_access.h"

using namespace std;
using namespace Dyninst::InstructionAPI;

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
namespace {
  // Loads the address of targetAddr into reg, for a target out of reach of a
  // 32-bit displacement.
  //
  // In a process, code runs at the address it is generated for, so the
  // absolute address is loaded. Code generated for a binary rewrite does not:
  // the rewriter shifts the image when it writes the file, and a shared
  // object or PIE is loaded at a base chosen at run time. Only offsets
  // between the generated code and its targets hold, so the address is
  // formed relative to the instruction: lea d(%rip),%reg, then
  // lea d(%reg),%reg while the rest of the offset does not fit in 32 bits.
  // Both forms leave the flags alone.
  void emitFarAddress(Dyninst::Register reg, Dyninst::Address targetAddr, codeGen &gen) {
    if (gen.addrSpace()->proc()) {
      emitMovImmToReg64(reg, targetAddr, true, gen);
      return;
    }
    constexpr int64_t leaRipSize = 7; // REX.W 8D /r disp32
    int64_t rest = static_cast<int64_t>(targetAddr - (gen.currAddr() + leaRipSize));
    auto nextStep = [&rest]() {
      int64_t const step = rest > INT32_MAX ? INT32_MAX : (rest < INT32_MIN ? INT32_MIN : rest);
      rest -= step;
      return static_cast<int32_t>(step);
    };
    GET_PTR(insn, gen);
    append_memory_as_byte(insn, 0x48 | (reg >= 8 ? 0x04 : 0x00)); // REX.W, REX.R for r8-r15
    append_memory_as_byte(insn, 0x8D);
    append_memory_as_byte(insn, ((reg & 7) << 3) | 0x05); // mod 00, r/m 101: [%rip + disp32]
    append_memory_as(insn, nextStep());
    SET_PTR(insn, gen);
    gen.markRegDefined(reg);
    while (rest != 0)
      emitLEA64(reg, Null_Register, 0, nextStep(), reg, gen);
  }
}
#endif


#define MODRM_MOD(x) ((x) >> 6)
#define MODRM_RM(x) ((x) & 7)
#define MODRM_REG(x) (((x) & (7 << 3)) >> 3)
#define MODRM_SET_MOD(x, y) (x) = static_cast<unsigned char>((x) | ((y) << 6))
#define MODRM_SET_RM(x, y) (x) = static_cast<unsigned char>((x) | (y))
#define MODRM_SET_REG(x, y) (x) = static_cast<unsigned char>((x) | ((y) << 3))

#define REX_ISREX(x) (((x) >> 4) == 4)
#define REX_W(x) ((x) & 0x8)
#define REX_R(x) ((x) & 0x4)
#define REX_X(x) ((x) & 0x2)
#define REX_B(x) ((x) & 0x1)

#define REX_INIT(x) ((x) = 0x40)
#define REX_SET_W(x, v) ((x) = static_cast<unsigned char>((x) | ((v) ? 0x8 : 0)))
#define REX_SET_R(x, v) ((x) = static_cast<unsigned char>((x) | ((v) ? 0x4 : 0)))
#define REX_SET_X(x, v) ((x) = static_cast<unsigned char>((x) | ((v) ? 0x2 : 0)))
#define REX_SET_B(x, v) ((x) = static_cast<unsigned char>((x) | ((v) ? 0x1 : 0)))

//Copy all prefixes but the Operand-Size and Dyninst::Address-Size prefixes (0x66 and 0x67)
// Returns the number of bytes copied
unsigned copy_prefixes_nosize_or_segments(const unsigned char *&origInsn, unsigned char *&newInsn, 
                              unsigned insnType) 
{
    unsigned retval = 0;
  unsigned nPrefixes = count_prefixes(insnType);
  if (0 == nPrefixes) {
      return 0;
  }

  // duplicate prefixes are possible and are not identified by count_prefixes
  unsigned nWithDups = 0; 
  while(true) {
     if ((*origInsn) >= 0x64 && (*origInsn) <= 0x67) {
        origInsn++;
     }
     else {
         if (nWithDups >= nPrefixes) {
            break;
         }
         *newInsn++ = *origInsn++;
         retval++;
     }
     nWithDups++;
  }

  return retval;
}

bool convert_to_rel8(const unsigned char*&origInsn, unsigned char *&newInsn) {
  if (*origInsn == 0x0f)
    origInsn++;

  // We think that an opcode in the 0x8? range can be mapped to an equivalent
  // opcode in the 0x7? range...

  if ((*origInsn >= 0x70) &&
      (*origInsn < 0x80)) {
    *newInsn++ = *origInsn++;
    return true;
  }

  if ((*origInsn >= 0x80) &&
      (*origInsn < 0x90)) {
     *newInsn++ = static_cast<unsigned char>(*origInsn++ - 0x10);
     return true;
  }

  if (0xE0 <= *origInsn || *origInsn <= 0xE3) {
    *newInsn++ = *origInsn++;
    return true;
  }

  // Oops...
  fprintf(stderr, "Unhandled jump conversion case: opcode is 0x%x\n", *origInsn);
  assert(0 && "Unhandled jump conversion case!");
  return false;
}

bool convert_to_rel32(const unsigned char*&origInsn, unsigned char *&newInsn) {
  if (*origInsn == 0x0f)
    origInsn++;
  *newInsn++ = 0x0f;

  // We think that an opcode in the 0x7? range can be mapped to an equivalent
  // opcode in the 0x8? range...

  if ((*origInsn >= 0x70) &&
      (*origInsn < 0x80)) {
    *newInsn++ = static_cast<unsigned char>(*origInsn++ + 0x10);
    return true;
  }

  if ((*origInsn >= 0x80) &&
      (*origInsn < 0x90)) {
    *newInsn++ = *origInsn++;
    return true;
  }

  // TODO handle loops

  // Oops...
  fprintf(stderr, "Unhandled jump conversion case: opcode is 0x%x\n", *origInsn);
  assert(0 && "Unhandled jump conversion case!");
  return false;
}


void insnCodeGen::generateIllegal(codeGen &gen) {
    GET_PTR(insn, gen);
    append_memory_as_byte(insn, 0x0f);
    append_memory_as_byte(insn, 0x0b);
    SET_PTR(insn, gen);
}

void insnCodeGen::generateTrap(codeGen &gen) {
    GET_PTR(insn, gen);
    append_memory_as_byte(insn, 0xCC);
    SET_PTR(insn, gen);
}

/*
 * change the insn at addr to be a branch to newAddr.
 *   Used to add multiple tramps to a point.
 */

void insnCodeGen::generateBranch(codeGen &gen,
                                 Dyninst::Address fromAddr, Dyninst::Address toAddr)
{
  GET_PTR(insn, gen);
  long disp;

  disp = toAddr - (fromAddr + 2);
  if (is_disp8(disp)) {
     append_memory_as_byte(insn, 0xEB);
     *(reinterpret_cast<signed char*>(insn)) = (signed char) disp;
     insn += sizeof(signed char);
     SET_PTR(insn, gen);
     return;
  }

  disp = toAddr - fromAddr;
  if (is_disp32(disp) || gen.addrSpace()->getAddressWidth() == 4) {
     generateBranch(gen, disp);
     return;
  }
  
  if(gen.addrSpace()->getAddressWidth() == 8)
  {
      generateBranch64(gen, toAddr);
  }
  else
  {
      generateBranch32(gen, toAddr);
  }
  return;
}

void insnCodeGen::generateBranch(codeGen &gen,
                                 int disp32)
{
   // Branches have sizes...
   if (disp32 >= 0)
      assert ((unsigned)disp32 < (unsigned(1)<<31));
   else
      assert ((unsigned)(-disp32) < (unsigned(1)<<31));

   GET_PTR(insn, gen);
   append_memory_as_byte(insn, 0xE9);

   // 5 for a 5-byte branch.
   append_memory_as(insn, int32_t{disp32 - 5});
  
   SET_PTR(insn, gen);
   return;
}


// Unified the 64-bit push between branch and call
void insnCodeGen::generatePush64(codeGen &gen, Dyninst::Address val)
{
  GET_PTR(insn, gen);
  // 13 bytes; CALL_ABS64_SZ is this plus a generateBranch64.
  unsigned int high = static_cast<unsigned int>(val >> 32);
  unsigned int low = static_cast<unsigned int>(val);

  // push the low 4
  append_memory_as_byte(insn, 0x68);
  append_memory_as(insn, uint32_t{low});

  // move the high 4 to rsp+4
  append_memory_as_byte(insn, 0xC7);
  append_memory_as_byte(insn, 0x44);
  append_memory_as_byte(insn, 0x24);
  append_memory_as_byte(insn, 0x04);
  append_memory_as(insn, uint32_t{high});

  SET_PTR(insn, gen);
}

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
void insnCodeGen::generateFarAddress(codeGen &gen, Dyninst::Register reg, Dyninst::Address target)
{
  emitFarAddress(reg, target, gen);
}
#endif

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
namespace {
  // generateBranch64 in a binary rewrite.
  void emitBranch64PCRelative(codeGen &gen, Dyninst::Address to)
  {
    // A binary rewrite needs the target relative to the code (see
    // emitFarAddress), and a branch may be taken with every register live and
    // the flags live. Form it in %rax, saved below the red zone, swap it with
    // the saved value, and return to it, popping the red zone with the return:
    //   lea -128(%rsp),%rsp; push %rax; lea ...,%rax; xchg %rax,(%rsp); ret $128
    // JUMP_PCREL64_SZ bytes for a target within 4 GiB.
    emitLEA64(REGNUM_RSP, Null_Register, 0, -AMD64_RED_ZONE, REGNUM_RSP, gen);
    emitPushReg64(REGNUM_RAX, gen);
    emitFarAddress(REGNUM_RAX, to, gen);
    GET_PTR(insn, gen);
    append_memory_as_byte(insn, 0x48); // xchg %rax,(%rsp)
    append_memory_as_byte(insn, 0x87);
    append_memory_as_byte(insn, 0x04);
    append_memory_as_byte(insn, 0x24);
    append_memory_as_byte(insn, 0xC2); // ret $AMD64_RED_ZONE
    append_memory_as(insn, uint16_t{AMD64_RED_ZONE});
    SET_PTR(insn, gen);
  }
}
#endif

void insnCodeGen::generateBranch64(codeGen &gen, Dyninst::Address to)
{
#if defined(DYNINST_CODEGEN_ARCH_X86_64)
  if (!gen.addrSpace()->proc()) {
    emitBranch64PCRelative(gen, to);
    return;
  }
#endif
  // jmp *0(%rip) with the 64-bit target right after it: reaches any
  // address without touching the stack, which may hold a leaf's red zone.
  // JUMP_ABS64_SZ bytes.
  GET_PTR(insn, gen);
  append_memory_as_byte(insn, 0xFF);
  append_memory_as_byte(insn, 0x25);
  append_memory_as(insn, int32_t{0});
  append_memory_as(insn, uint64_t{to});
  SET_PTR(insn, gen);
}

void insnCodeGen::generateBranch32(codeGen &gen, Dyninst::Address to)
{
   // "long jump" - generates sequence to jump to any 32-bit address
   emitPushImm(to, gen);
   
   GET_PTR(insn, gen);
   append_memory_as_byte(insn, 0xC3); // RET
   SET_PTR(insn, gen);
}

void insnCodeGen::generateCall(codeGen &gen,
                               Dyninst::Address from,
                               Dyninst::Address target)
{
  //assert(target);
  long disp = target - (from + CALL_REL32_SZ);
  
  if (is_disp32(disp)) {
    GET_PTR(insn, gen);
    append_memory_as_byte(insn, 0xE8);
    append_memory_as(insn, static_cast<int32_t>(disp));
    SET_PTR(insn, gen);
  }
  else {
    // Wheee....
    // We use a technique similar to our 64-bit
    // branch; push the return addr onto the stack (from),
    // then push to, then return. 
    
    // This looks like
    // A: push D
    // B: push <...>
    // C: return
    // D:

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
    if(gen.addrSpace()->getAddressWidth() == 8 && !gen.addrSpace()->proc())
    {
        // A binary rewrite needs the target relative to the code (see
        // emitFarAddress), and the call must change no register: a caller
        // may keep a value in %r11 across a call to a callee in its own
        // object that does not write it (GCC's -fipa-ra). Call a local stub
        // that jumps to the target; the call pushes the right return address:
        //   call 1f; jmp 2f; 1: <generateBranch64>; 2:
        // CALL_PCREL64_SZ bytes for a target within 4 GiB.
        GET_PTR(insn, gen);
        append_memory_as_byte(insn, 0xE8); // call 1f, past the jmp
        append_memory_as(insn, int32_t{JUMP_SZ});
        SET_PTR(insn, gen);
        codeBufIndex_t const jmp = gen.getIndex();
        generateBranch(gen, JUMP_SZ); // jmp 2f; the displacement is set below
        emitBranch64PCRelative(gen, target);
        codeBufIndex_t const end = gen.getIndex();
        gen.setIndex(jmp);
        generateBranch(gen, static_cast<int>(codeGen::getDisplacement(jmp, end)));
        gen.setIndex(end);
    }
    else if(gen.addrSpace()->getAddressWidth() == 8)
    {
        // So we need to know where D is off of "from"
        generatePush64(gen, from+CALL_ABS64_SZ);
        generateBranch64(gen, target);
    }
    else
    {
        emitPushImm(from+CALL_ABS32_SZ, gen);
        generateBranch32( gen, target);
    }
#else
    emitPushImm(from+CALL_ABS32_SZ, gen);
    generateBranch32( gen, target);
#endif
  }
}

void insnCodeGen::generateNOOP(codeGen &gen, unsigned size) {
    // Be more efficient here...
    while (size) {
        GET_PTR(insn, gen);
        append_memory_as_byte(insn, NOP);
        SET_PTR(insn, gen);
        size -= sizeof(unsigned char);
    }
}

void insnCodeGen::generate(codeGen &gen,instruction & insn) {
    assert(insn.ptr());
    assert(insn.size());
    memcpy(gen.cur_ptr(), insn.ptr(), insn.size());
    gen.moveIndex(insn.size());
}

bool insnCodeGen::modifyJump(Dyninst::Address targetAddr, NS_x86::instruction &insn, codeGen &gen) {
   Dyninst::Address from = gen.currAddr();

   const unsigned char *origInsn = insn.ptr();
   unsigned insnType = insn.type();
  
   GET_PTR(newInsn, gen);

   from += copy_prefixes(origInsn, newInsn, insnType);
   // Otherwise we will fail to account for them and
   // generate a branch that is +(# prefix bytes)

   SET_PTR(newInsn, gen);
    
   insnCodeGen::generateBranch(gen, from, targetAddr);
   return true;
}

bool insnCodeGen::modifyJcc(Dyninst::Address targetAddr, NS_x86::instruction &insn, codeGen &gen) {
   const unsigned char *origInsn = insn.ptr();
   unsigned insnType = insn.type();
   Dyninst::Address from = gen.currAddr();

   Dyninst::Address potential;
   signed long disp;
   codeBufIndex_t start = gen.getIndex();
   GET_PTR(newInsn, gen);

   from += copy_prefixes_nosize_or_segments(origInsn, newInsn, insnType); 
   

   //8-bit jump
   potential = from + 2;
   disp = targetAddr - potential;
   if (is_disp8(disp)) {
      convert_to_rel8(origInsn, newInsn);
      append_memory_as_byte(newInsn, disp);
      SET_PTR(newInsn, gen);
      return true;
   }

   //Can't convert short E0-E3 loops/jumps to 32-bit equivalents
   if (*origInsn < 0xE0 || *origInsn > 0xE3) {
      //32-bit jump
      potential = from + 6;
      disp = targetAddr - potential;
      if (is_disp32(disp)) {
         convert_to_rel32(origInsn, newInsn);
         append_memory_as(newInsn, static_cast<int32_t>(disp));
         SET_PTR(newInsn, gen);
         return true;
      }
   }
   
   // We use a three-step branch system that looks like so:
   //   jump conditional <A> 
   // becomes
   //   jump conditional <B>
   //   jump <C>
   //   B: jump <A>
   //   C: ... next insn

   // Moves as appropriate...
   convert_to_rel8(origInsn, newInsn);
   // We now want a 2-byte branch past the branch at B
   append_memory_as_byte(newInsn, 2);
   
   // Now for the branch to C - <jumpSize> unconditional branch
   append_memory_as_byte(newInsn, 0xEB);
   SET_PTR(newInsn, gen);
    // We now want to 1) move forward a byte (the offset we haven't filled
   // in yet) and track that we want to fill it in once we're done.
   codeBufIndex_t jump_to_c_offset_index = gen.getIndex();
   gen.moveIndex(1);
   codeBufIndex_t jump_from_index = gen.getIndex();

   // Original address is a little skewed... 
   // We've moved past the original address (to the tune of nPrefixes + 2 (JCC) + 2 (J))
   Dyninst::Address currAddr = from + (unsigned) gen.getIndex() - start;
   insnCodeGen::generateBranch(gen, currAddr, targetAddr);
   codeBufIndex_t done = gen.getIndex();

   // Go back and generate the branch _around_ the offset we just calculated
   gen.setIndex(jump_to_c_offset_index);
   REGET_PTR(newInsn, gen);

   //Go back and fill in the size of the jump at B into the 'jump <C>'
   // The -1 is because 
   append_memory_as_byte(newInsn, gen.getDisplacement(jump_from_index, done));
   SET_PTR(newInsn, gen);
   gen.setIndex(done);
   return true;
}

bool insnCodeGen::modifyCall(Dyninst::Address targetAddr, NS_x86::instruction &insn, codeGen &gen) {
   // If we're within a 32-bit displacement, we reuse the original call. 
   // Otherwise we say "welp, sucks to be us", strip any prefixes, 
   // and do a 64-bit long thang

   const unsigned char *origInsn = insn.ptr();
   unsigned insnType = insn.type();
   codeBufIndex_t cur = gen.getIndex();

   // Let's try copying prefixes

   GET_PTR(newInsn, gen);
   copy_prefixes_nosize(origInsn, newInsn, insnType);
   SET_PTR(newInsn, gen);

   // If we're within 32-bits, then okay; otherwise rewind and use
   // 64-bit
   long disp = (targetAddr - (gen.currAddr() + CALL_REL32_SZ));
   if (is_disp32(disp)) {
      insnCodeGen::generateCall(gen, gen.currAddr(), targetAddr);
      return true;
   }

   // Otherwise suck monkey
   gen.setIndex(cur);
   insnCodeGen::generateCall(gen, gen.currAddr(), targetAddr);
   
   return true;
}

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
namespace {
  // A register to address a far target through, for an instruction with this
  // ModRM byte and these prefixes: one that the instruction does not use,
  // explicitly or implicitly. cmpxchg, mul, div, xsave and others use %rax,
  // %rdx, %rcx or %rbx without naming them, but no instruction with a ModRM
  // memory operand uses %rsi or %rdi that way (the string instructions have
  // no ModRM form), so one of those is free unless the ModRM reg field and
  // VEX.vvvv name both. That takes a VEX instruction, and
  // only cmpxchg8b and cmpxchg16b, which have no VEX form, use %rbx implicitly.
  Dyninst::Register farAccessScratch(unsigned char mod_rm, ia32_prefixes const &pref)
  {
    // The register numbers without REX.R or VEX's high bit: a match on the
    // low three bits only skips a candidate that was free.
    int const reg = MODRM_REG(mod_rm);
    int const vvvv = pref.vex_present ? (pref.vex_vvvv_reg & 7) : -1;
    for (Dyninst::Register const r : {REGNUM_RSI, REGNUM_RDI}) {
      if (static_cast<int>(r) != reg && static_cast<int>(r) != vvvv)
        return r;
    }
    return REGNUM_RBX;
  }
}
#endif

bool insnCodeGen::modifyData(Dyninst::Address targetAddr, instruction &insn, codeGen &gen)
{
    // The relocated copy of a RIP-relative access may be out of reach of a
    // 32-bit displacement. The options are:
    // a) 32-bit relative (AKA "original").
    // b) 32-bit absolute (32-bit code generation only).
    // c) x86_64: the target address is formed in a scratch register
    //    (emitFarAddress), and the access goes through that register.
    const unsigned char *origInsn = insn.ptr();
    const unsigned char* origInsnStart = origInsn;
    // unsigned insnType = insn.type();
    unsigned insnSz = insn.size();
    Dyninst::Address from = gen.currAddr();

    bool via_pointer_reg = false;
    signed long newDisp = targetAddr - from;
    GET_PTR(newInsn, gen);

    Dyninst::Register pointer_reg = (Dyninst::Register)-1;

    /******************************************* prefix/opcode ****************/

    ia32_locations loc;
    ia32_instruction instruct(NULL, NULL, &loc);

    /**
     * This information is generated during ia32_decode. To make this faster
     * We are only going to do the prefix and opcode decodings
     */
    if(!ia32_decode_prefixes(origInsn, instruct, gen.width() == 8))
        assert(!"Couldn't decode prefix of already known instruction!\n");

    /* get the prefix count */
    size_t pref_count = instruct.getSize();
    origInsn += pref_count;

    /* Decode the opcode */
    if(ia32_decode_opcode(0, origInsn, instruct, NULL, (gen.width() == 8)) < 0)
        assert(!"Couldn't decode opcode of already known instruction!\n");

    /* Calculate the amount of opcode bytes */
    size_t opcode_len = instruct.getLocationInfo().opcode_size;
    origInsn += opcode_len;

    /* Get the value of the Mod/RM byte */
    unsigned char mod_rm = *origInsn++;

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
    if (!is_disp32(newDisp+insnSz))
    {
        // Case C: address the target through pointer_reg.
        // This preamble must come before any writes to newInsn!
        // The code around us may be a leaf function that keeps data in the
        // red zone, so step past it before saving pointer_reg on the stack.
        via_pointer_reg = true;
        pointer_reg = farAccessScratch(mod_rm, *instruct.getPrefix());
        SET_PTR(newInsn, gen);
        emitLEA64(REGNUM_RSP, Null_Register, 0, -AMD64_RED_ZONE, REGNUM_RSP, gen);
        emitPushReg64(pointer_reg, gen);
        emitFarAddress(pointer_reg, targetAddr, gen);
        REGET_PTR(newInsn, gen);
    }
#endif

    /* copy the prefix and opcode bytes */
    memcpy(newInsn, origInsnStart, pref_count + opcode_len);
    newInsn += pref_count + opcode_len;

    if (via_pointer_reg)
    {
        // change ModRM byte to use [pointer_reg]: requires
        // us to change last three bits (the r/m field)
        // to the value of pointer_reg

        mod_rm = (mod_rm & 0xf8) | pointer_reg;
        /* Set the new ModR/M byte of the new instruction */
        append_memory_as_byte(newInsn, mod_rm);
    } else if (is_disp32(newDisp + insnSz)) 
    {
        /* Instruction can remain a 32 bit instruction */

        /* Copy the ModR/M byte */
        append_memory_as_byte(newInsn, mod_rm);
        /* Use the new relative displacement */
        append_memory_as(newInsn, static_cast<int32_t>(newDisp - insnSz));
    } else if (is_addr32(targetAddr)) 
    {
        // change ModRM byte to use SIB addressing (r/m == 4)
        mod_rm = (mod_rm & 0xf8) + 4;
        append_memory_as_byte(newInsn, mod_rm);

        // SIB == 0x25 specifies [disp32] addressing when mod == 0
        append_memory_as_byte(newInsn, 0x25);

        // now throw in the displacement (the absolute 32-bit address)
        append_memory_as(newInsn, static_cast<int32_t>(targetAddr));
    } else {
        /* Impossible case */
        assert(0);
    }

    // there may be an immediate after the displacement for RIP-relative
    // so we copy over the rest of the instruction here
    origInsn += 4;
    while (origInsn - origInsnStart < (int)insnSz)
        append_memory_as_byte(newInsn, *origInsn++);

    SET_PTR(newInsn, gen);

#if defined(DYNINST_CODEGEN_ARCH_X86_64)
    if (via_pointer_reg) {
        // Cleanup on aisle pointer_reg...
        assert(pointer_reg != (Dyninst::Register)-1);
        emitPopReg64(pointer_reg, gen);
        emitLEA64(REGNUM_RSP, Null_Register, 0, AMD64_RED_ZONE, REGNUM_RSP, gen);
    }
#endif

    return true;
}

bool insnCodeGen::modifyIndirectBranchThroughMemory(Dyninst::Address targetAddr,
                                                     instruction &insn, codeGen &gen)
{
#if defined(DYNINST_CODEGEN_ARCH_X86_64)
    signed long const newDisp = targetAddr - gen.currAddr();
    if (!is_disp32(newDisp + insn.size())) {
        // modifyData would save a scratch register around the branch, which
        // moves %rsp for the callee of a call and is never restored after a
        // jump. Branch through %r11 instead: the ABI passes no arguments in it
        // and does not preserve it across calls.
        const unsigned char *origInsn = insn.ptr();
        ia32_locations loc;
        ia32_instruction instruct(NULL, NULL, &loc);
        if (!ia32_decode_prefixes(origInsn, instruct, true))
            assert(!"Couldn't decode prefix of already known instruction!\n");
        size_t const pref_count = instruct.getSize();
        assert(origInsn[pref_count] == 0xff);
        unsigned char const mod_rm = origInsn[pref_count + 1];

        emitFarAddress(REGNUM_R11, targetAddr, gen);
        GET_PTR(newInsn, gen);
        // Keep the original prefixes (notrack, for one), with REX.B added.
        unsigned char rex = 0x40;
        for (size_t i = 0; i < pref_count; ++i) {
            if ((origInsn[i] & 0xf0) == 0x40)
                rex = origInsn[i];
            else
                append_memory_as_byte(newInsn, origInsn[i]);
        }
        // REX.B with r/m 011 and mod 00 addresses [%r11].
        append_memory_as_byte(newInsn, rex | 0x01);
        append_memory_as_byte(newInsn, 0xff);
        append_memory_as_byte(newInsn, (mod_rm & 0x38) | 0x03);
        SET_PTR(newInsn, gen);
        return true;
    }
#endif
    return modifyData(targetAddr, insn, gen);
}

bool insnCodeGen::modifyDisp(signed long newDisp, instruction &insn, codeGen &gen, Dyninst::Architecture arch, Dyninst::Address addr) {

    relocation_cerr << "\t\tmodifyDisp "
        << std::hex << addr
        << std::dec << ", newDisp = " << newDisp << endl;

    const unsigned char* origInsn = insn.ptr();
    unsigned insnSz = insn.size();

    InstructionAPI::InstructionDecoder d2(origInsn, insnSz, arch);
    InstructionAPI::Instruction origInsnPtr = d2.decode();

    bool modifyDefinition = false;
    if (!origInsnPtr.readsMemory() && !origInsnPtr.writesMemory()) {
        // This instruction should be a definition
        modifyDefinition = true;
    }

    StackAccess* origAccess;
    signed long origDisp;
    if (!getMemoryOffset(NULL, NULL, origInsnPtr, addr, MachRegister(),
        StackAnalysis::Height(0), StackAnalysis::Definition(),  origAccess,
        arch, modifyDefinition)) {
        assert(0);
    } else {
        origDisp = origAccess->disp();
        relocation_cerr << "\t\tOld displacement: " << std::hex << 
            origDisp << " New: " << newDisp << std::dec << std::endl;
    }

    GET_PTR(newInsn, gen);

    const unsigned char* newInsnStart = newInsn;
    const unsigned char* origInsnStart = origInsn;

    /******************************************* prefix/opcode ****************/
   
    ia32_instruction instruct; 
    /**
     * This information is generated during ia32_decode. To make this faster
     * We are only going to do the prefix and opcode decodings
     */
    if(!ia32_decode_prefixes(origInsn, instruct, false))
        assert(!"Couldn't decode prefix of already known instruction!\n");

    /* get the prefix count */
    size_t pref_count = instruct.getSize();

    /* copy the prefix */
    memcpy(newInsn, origInsn, pref_count);
    newInsn += pref_count;
    origInsn += pref_count;

    /* Decode the opcode */
    if(ia32_decode_opcode(0, origInsn, instruct, NULL, (gen.width() == 8)) < 0)
        assert(!"Couldn't decode opcode of already known instruction!\n");

    /* Calculate the amount of opcode bytes */
    size_t opcode_len = instruct.getSize() - pref_count;

    /* Copy the opcode bytes */
    memcpy(newInsn, origInsn, opcode_len);
    newInsn += opcode_len;
    origInsn += opcode_len;

    /******************************************* modRM *************************/
    // Update displacement size (mod bits in ModRM), if necessary
    int expectedDifference = 0;
    unsigned char modrm = *origInsn++;
    unsigned char modrm_mod = MODRM_MOD(modrm);
    unsigned char modrm_rm = MODRM_RM(modrm);

    relocation_cerr << "\t\tModRM: " << std:: hex <<
        (unsigned int)modrm << " mod: " << (unsigned int)modrm_mod << 
        " rm: " << (unsigned int)modrm_rm
        << std::endl;

    int origDispSize = -1;

    if (origDisp != newDisp) {
        if (modrm_mod == 0) {
            if (modrm_rm == 5) {
                origDispSize = 32;
            } else {
                origDispSize = -1;
            }
        } else if (modrm_mod == 1) {
            origDispSize = 8;
        } else if (modrm_mod == 2) {
            origDispSize = 32;
        } else {
            origDispSize = -1;
        }

        // Switch modrm_mod if necessary
        if (origDispSize == -1) {
            // If we didn't have a displacement before, and we do now, need to handle it!
            if (is_disp8(newDisp)) {
                modrm = modrm + 0x40;
                expectedDifference = 1;
            } else if (is_disp32(newDisp)) {
                modrm = modrm + 0x80;
                expectedDifference = 4;
            }

        } else if (origDispSize == 8) {
            if (is_disp8(newDisp)) {
            } else if (is_disp32(newDisp)) {
                modrm = modrm + 0x40;
                expectedDifference = 3;
            }
        } else if (origDispSize == 32) {
            if (is_disp8(newDisp)) {
                modrm = modrm - 0x40;
                expectedDifference = -3;
            } else if (is_disp32(newDisp)) {
            }
        }
    }

    /******************************************* SIB ***************************/

    // Copy the SIB byte when necessary
    if (modrm_rm == 4) {

        unsigned char sib = *origInsn++;
        unsigned char sib_base = MODRM_RM(sib);

        // Check for displacement in the SIB
        if (sib_base == 5 && modrm_mod == 0) {
            origDispSize = 32;
        }

        // Copy MODRM byte
        append_memory_as_byte(newInsn, modrm);

        // Copy SIB byte
        append_memory_as_byte(newInsn, sib);
    } else {
        // Copy MODRM byte
        append_memory_as_byte(newInsn, modrm);

        // Skip SIB byte
    }

    /********************************* displacement ***************************/

    // Put the displacement back in
    if (origDisp != newDisp) {
        // Replace displacement
        if (is_disp8(newDisp)) {
            append_memory_as_byte(newInsn, newDisp);
        } else if (is_disp32(newDisp)) {
            append_memory_as(newInsn, static_cast<int32_t>(newDisp));
        } else {
            // Should never be reached...
            assert(0);
        }
    }

    if (origDispSize == -1) {
        // Do nothing
    } else if (origDispSize == 8) {
        origInsn += sizeof(uint8_t);
    } else if (origDispSize == 32) {
        origInsn += sizeof(uint32_t);
    } else {
        // Should never be reached
        assert(0);
    }

    /********************************* immedidate *****************************/

    // there may be an immediate after the displacement
    // so we copy over the rest of the instruction here
    while (origInsn - origInsnStart < (int)insnSz) {
        auto nextByte = Dyninst::read_memory_as<uint8_t>(origInsn);
        append_memory_as_byte(newInsn, nextByte);
    }

    /******************************** done ************************************/

    auto newInsnSz = newInsn - newInsnStart;
    InstructionAPI::InstructionDecoder d(newInsnStart, newInsnSz, arch);
    InstructionAPI::Instruction i = d.decode();

    if ((insnSz + expectedDifference) != newInsnSz) {
        relocation_cerr << "\t\tERROR: Old Size: " << std::dec << insnSz << " New size: " << newInsnSz << " Expected size: " << (insnSz + expectedDifference) << std::endl;
        return false;
    }

    // Validate
    StackAccess* newAccess = NULL;
    getMemoryOffset(NULL, NULL, i, addr, MachRegister(),
        StackAnalysis::Height(0), StackAnalysis::Definition(),  newAccess,
        arch, modifyDefinition);
    if (!newAccess) {
        if (newDisp != 0) {
            return false;
        }
    } else {
        if (newAccess->disp() != newDisp){
            return false;
        }
    }

    SET_PTR(newInsn, gen);

    relocation_cerr << "\t\tModify Disp success.\n";
    return true;
}
