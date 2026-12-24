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

// $Id: liveness.C,v 1.12 2008/09/04 21:06:20 bill Exp $

#include "debug_dataflow.h"
#include "parseAPI/h/CFG.h"
#include "parseAPI/h/Location.h"
#include "instructionAPI/h/InstructionDecoder.h"
#include "instructionAPI/h/Register.h"
#include "instructionAPI/h/Instruction.h"
#include "registers/x86_regs.h"
#include "registers/x86_64_regs.h"
#include "dataflowAPI/h/liveness.h"
#include "registers/abi.h"
#include <boost/bind/bind.hpp>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include "instructionAPI/h/syscalls.h"
#include "instructionAPI/h/interrupts.h"


using namespace std;
using namespace Dyninst;
using namespace Dyninst::ParseAPI;
using namespace Dyninst::InstructionAPI;

namespace {
  // An AMDGPU lane-partitioned vector data register (VGPR / accumulator VGPR). On a SIMT GPU a vector write
  // only updates the EXEC-active lanes, so it preserves the inactive lanes -> a PARTIAL (read-modify-write)
  // definition, not a full kill, which liveness must model. Computed from the general MachRegister predicates
  // (no AMDGPU-specific method on MachRegister): an AMDGPU vector register that is NOT a scalar status/mask
  // register (vcc/exec/scc), i.e. isVector() && !isControlStatus() == the VGPR/ACC_VGPR data registers.
  inline bool isAmdgpuLaneVector(MachRegister reg) {
    return isArchitectureAMDGPU(reg.getArchitecture()) && reg.isVector() && !reg.isControlStatus();
  }
}

// Code for register liveness detection

// The architecture analyzed when only an address width is given: the one
// Dyninst generates code for.
static Architecture codegenArch(int width) {
#if defined(DYNINST_CODEGEN_ARCH_AMDGPU_GFX9_CODEGEN)
    (void)width;
    return Arch_amdgpu_gfx908;
#elif defined(DYNINST_CODEGEN_ARCH_I386)
    // The IA-32 emitters cannot generate 64-bit code, so a width of 8 is a
    // caller error; analyze the code as 32-bit.
    if(width != 4) {
        static bool warned = false;
        if(!warned) {
            warned = true;
            std::fprintf(stderr, "LivenessAnalyzer: address width %d on an IA-32 build; "
                                 "analyzing as 32-bit x86\n", width);
        }
    }
    return Arch_x86;
#elif defined(DYNINST_CODEGEN_ARCH_X86_64)
    return (width == 4) ? Arch_x86 : Arch_x86_64;
#elif defined(DYNINST_CODEGEN_ARCH_POWER)
    (void)width;
    return Arch_ppc64;
#elif defined(DYNINST_CODEGEN_ARCH_AARCH64)
    (void)width;
    return Arch_aarch64;
#elif defined(DYNINST_CODEGEN_ARCH_RISCV64)
    (void)width;
    return Arch_riscv64;
#else
    (void)width;
    return Arch_none;
#endif
}

LivenessAnalyzer::LivenessAnalyzer(int width) {
    abi = &ABI::get(codegenArch(width));
}

LivenessAnalyzer::LivenessAnalyzer(Architecture arch, int) {
    abi = &ABI::get(arch);
}

int LivenessAnalyzer::getIndex(MachRegister machReg){
   return abi->getIndex(machReg);
}

// The liveness data of `block` as part of `func`; analyze(func) must have
// summarized it.
livenessData& LivenessAnalyzer::blockData(Function *func, Block *block) {
    auto const f = blockLiveInfo.find(func);
    assert(f != blockLiveInfo.end());
    auto const b = f->second.find(block);
    assert(b != f->second.end());
    return b->second;
}

const LivenessSet& LivenessAnalyzer::getLivenessIn(Function *func, Block *block) {
    // Calculate if it hasn't been done already
    liveness_cerr << endl << "LivenessAnalyzer::getLivenessIn()" << endl;
    liveness_cerr << "Getting liveness for block " << hex << block->start() << dec << endl;
    livenessData& data = blockData(func, block);
    assert(data.in.getABI());
    return data.in;
}

void LivenessAnalyzer::processEdgeLiveness(Edge* e, Function* func, livenessData& data, Block* block,
					   const LivenessSet& allRegsDefined)
{
  // covered by Intraproc predicate
  //if ((*eit)->isCall()) continue;
  // Is this correct?
  if (e->isCatch()) return;
  if (e->sinkEdge()) {
    liveness_cerr << "Sink edge from " << hex << block->start() << dec << endl;
    data.out |= allRegsDefined;
    return;
  }
  
  // TODO: multiple entry functions and you?
  data.out |= getLivenessIn(func, e->trg());
  liveness_cerr << "Accumulating from block " << hex << (e->trg())->start() << dec << endl;
  liveness_cerr << data.out << endl;
}


const LivenessSet& LivenessAnalyzer::getLivenessOut(Function *func, Block *block, LivenessSet &allRegsDefined) {
       
	livenessData &data = blockData(func, block);
	data.out = abi->makeEmpty();
	// ignore call, return edges
	Intraproc epred;
	

    // OUT(X) = UNION(IN(Y)) for all successors Y of X
    boost::lock_guard<Block> g(*block);
    const Block::edgelist & target_edges = block -> targets();

    liveness_cerr << "getLivenessOut for block [" << hex << block->start() << "," << block->end() << "]" << dec << endl;
    
    std::for_each(boost::make_filter_iterator(epred, target_edges.begin(), target_edges.end()),
		  boost::make_filter_iterator(epred, target_edges.end(), target_edges.end()),
		  boost::bind(&LivenessAnalyzer::processEdgeLiveness, 
			      this, 
				  boost::placeholders::_1,
			      func,
			      boost::ref(data), 
			      block,
			      boost::ref(allRegsDefined)));
    
    liveness_cerr << " Returning liveness for out " << endl;
    liveness_cerr << "  " << data.out << endl;


    return data.out;
}

void LivenessAnalyzer::summarizeBlockLivenessInfo(Function* func, Block *block, LivenessSet &allRegsDefined) 
{
   auto &funcBlocks = blockLiveInfo[func];
   if (funcBlocks.find(block) != funcBlocks.end()){
   	return;
   }
   liveness_printf("\tsummarize block info at block %lx\n", block->start());
 
   livenessData &data = funcBlocks[block];
   data.use = data.def = data.in = abi->makeEmpty();

   using namespace Dyninst::InstructionAPI;
   Address current = block->start();
   InstructionDecoder decoder(
                       reinterpret_cast<const unsigned char*>(getPtrToInstruction(block, block->start())),		     
                       block->size(),
                       block->obj()->cs()->getArch());
   Instruction curInsn = decoder.decode();
   while(curInsn.isValid()) {
     ReadWriteInfo curInsnRW;
     liveness_printf("%s[%d] After instruction %s at address 0x%lx:\n",
                     FILE__, __LINE__, curInsn.format().c_str(), current);
     if(!cachedLivenessInfo.getLivenessInfo(current, func, curInsnRW))
     {
       curInsnRW = calcRWSets(curInsn, block, current);
       cachedLivenessInfo.insertInstructionInfo(current, curInsnRW, func);
     }

     data.use |= (curInsnRW.read - data.def);
     // And if written, then was defined
     data.def |= curInsnRW.written;
      
     liveness_printf("%s[%d] After instruction at address 0x%lx:\n",
                     FILE__, __LINE__, current);
     liveness_cerr << "Read    " << curInsnRW.read << endl;
     liveness_cerr << "Written " << curInsnRW.written << endl;
     liveness_cerr << "Used    " << data.use << endl;
     liveness_cerr << "Defined " << data.def << endl;

      current += curInsn.size();
      curInsn = decoder.decode();
   }

   liveness_printf("%s[%d] Liveness summary for block:\n", FILE__, __LINE__);
   liveness_cerr << "Used " << data.in << endl;
   liveness_cerr << "Def  " << data.def << endl;
   liveness_cerr << "Use  " << data.use << endl;
   liveness_printf("%s[%d] --------------------\n---------------------\n", FILE__, __LINE__);

   allRegsDefined |= data.def;

   return;
}

/* This is used to do fixed point iteration until 
   the in and out don't change anymore */
bool LivenessAnalyzer::updateBlockLivenessInfo(Function* func, Block* block, LivenessSet &allRegsDefined) 
{
  bool change = false;
  livenessData &data = blockData(func, block);

  // old_IN = IN(X)
  LivenessSet oldIn = data.in;
  // tmp is an accumulator
  getLivenessOut(func, block, allRegsDefined);
  
  // Liveness is a reverse dataflow algorithm
 
  // OUT(X) = UNION(IN(Y)) for all successors Y of X

  // IN(X) = USE(X) + (OUT(X) - DEF(X))
  liveness_cerr << "Updating block info for block " << hex << block->start() << dec << endl;
  liveness_cerr << "Out: " << data.out << endl;
  liveness_cerr << "Def: " << data.def << endl;
  liveness_cerr << "Use: " << data.use << endl;
  data.in = data.use | (data.out - data.def);
  liveness_cerr << "In:  " << data.in << endl;
  
  // if (old_IN != IN(X)) then change = true
  if (data.in != oldIn)
      change = true;
      
  return change;
}

// Calculate basic block summaries of liveness information

void LivenessAnalyzer::analyze(Function *func) {
    if (liveFuncCalculated.find(func) != liveFuncCalculated.end()) return;
    liveness_printf("Caculate basic block level liveness information for function %s (%lx)\n", func->name().c_str(), func->addr());

    // Step 0: initialize the "registers this function has defined" bitarray
    assert(funcRegsDefined.find(func) == funcRegsDefined.end());
    // Let's assume the regs that are normally live at the entry to a function
    // are the regs a call can read.
    funcRegsDefined[func] = abi->getCallReadRegisters();
    LivenessSet &regsDefined = funcRegsDefined[func];

    // blocks() takes a recursive_mutex per call, so evaluate it once
    Function::blocklist blocks = func->blocks();

    // Step 1: gather the block summaries
    for (Block *block : blocks) {
       summarizeBlockLivenessInfo(func, block, regsDefined);
    }

    // Step 2: propagate the block summaries to a fixpoint. Liveness is a
    // backward analysis, so a change to IN(b) requires revisiting only b's
    // predecessors. Pending blocks are visited highest address first, which
    // visits most successors first because fall-through edges always ascend.
    //
    // This function's blocks by start address. A predecessor not found here
    // belongs to another function and is not updated.
    std::map<Address, Block*> blocksByAddr;
    std::set<Address, std::greater<Address>> worklist;
    for (Block *block : blocks) {
        blocksByAddr.emplace(block->start(), block);
        worklist.insert(block->start());
    }

    Intraproc epred;
    while (!worklist.empty()) {
        Block *block = blocksByAddr.at(*worklist.begin());
        worklist.erase(worklist.begin());
        if (!updateBlockLivenessInfo(func, block, regsDefined)) continue;

        Block::edgelist sources;
        block->copy_sources(sources);
        for (Edge *e : sources) {
            // Skip edges that getLivenessOut does not read IN(block) through:
            // those rejected by Intraproc, and CATCH edges, which
            // processEdgeLiveness ignores. This filter must never be stricter
            // than getLivenessOut's, or a predecessor would miss the change.
            if (!epred(e) || e->isCatch()) continue;
            // Skip a predecessor outside this function: it may have no summary
            // from step 1. Comparing the block, not only its address, also
            // rejects a block of another code region at the same address.
            auto it = blocksByAddr.find(e->src()->start());
            if (it == blocksByAddr.end() || it->second != e->src()) continue;
            // No-op when the predecessor is already pending
            worklist.insert(it->first);
        }
    }

    liveFuncCalculated[func] = true;
}


// This function does two things.
// First, it does a backwards iteration over instructions in its
// block to calculate its liveness.
// At the same time, we cache liveness (which was calculated) in
// any instPoints we cover. Since an iP only exists if the user
// asked for it, we take its existence to indicate that they'll
// also be instrumenting. 
LivenessSet LivenessAnalyzer::query(Location loc, Type type) {
//TODO: consider the trustness of the location 

   if (!loc.isValid()){
	return {};
   }

   // First, ensure that the block liveness is done.
   analyze(loc.func);

   Address addr = 0;
   // For "pre"-instruction we subtract one from the address. This is done
   // because liveness is calculated backwards; therefore, accumulating
   // up to <addr> is actually the liveness _after_ that instruction, not
   // before. Since we compare using > below, -1 means it will trigger. 

   switch(loc.type) {
      // First, don't be dumb if we're looking at (effectively) an initial
      // instruction of a CFG element.
      case Location::function_:
      	 if (type == Before){
	 	return getLivenessIn(loc.func, loc.func->entry());
	 }
	 assert(0);
      case Location::block_:

      case Location::blockInstance_:
         
	 if (type == Before) {
	 	return getLivenessIn(loc.func, loc.block);
	 }
	 addr = loc.block->lastInsnAddr()-1;
	 break;

      case Location::instruction_:

      case Location::instructionInstance_:

         if (type == Before) {
	 	if (loc.offset == loc.block->start()) {
			return getLivenessIn(loc.func, loc.block);
		}
		addr = loc.offset - 1;
	 }
	 if (type == After) {
	 	if (loc.offset == loc.block->lastInsnAddr()) {
                   return blockData(loc.func, loc.block).out;
		}
	 	addr = loc.offset;
	}
	 break;

      case Location::edge_:
         return getLivenessIn(loc.func, loc.edge->trg());
      case Location::entry_:
      	 if (type == Before) {
	 	return getLivenessIn(loc.func, loc.block);
	 }
	 assert(0);
      case Location::call_:
	 if (type == Before) addr = loc.block->lastInsnAddr()-1;
	 if (type == After) {
            return blockData(loc.func, loc.block).out;
	 }
	 break;
      case Location::exit_:
      	 if (type == After){
	 	addr = loc.block->lastInsnAddr()-1;
		break;
	 }
	 assert(0);

      default:
         assert(0);
	 
  }
	
   // We know: 
   //    liveness _out_ at the block level:
   LivenessSet working = blockData(loc.func, loc.block).out;
   assert(working.getABI());

   // We now want to do liveness analysis for straight-line code. 
        
   using namespace Dyninst::InstructionAPI;
    
   Address blockBegin = loc.block->start();
   Address blockEnd = loc.block->end();
   std::vector<Address> blockAddrs;
   
   const unsigned char* insnBuffer = 
      reinterpret_cast<const unsigned char*>(getPtrToInstruction(loc.block, blockBegin));
   assert(insnBuffer);

   InstructionDecoder decoder(insnBuffer,loc.block->size(),
        loc.func->isrc()->getArch());
   Address curInsnAddr = blockBegin;
   do
   {
     ReadWriteInfo rw;
     if(!cachedLivenessInfo.getLivenessInfo(curInsnAddr, loc.func, rw))
     {
        Instruction tmp = decoder.decode(insnBuffer);
        rw = calcRWSets(tmp, loc.block, curInsnAddr);
        cachedLivenessInfo.insertInstructionInfo(curInsnAddr, rw, loc.func);
     }
     blockAddrs.push_back(curInsnAddr);
     curInsnAddr += rw.insnSize;
     insnBuffer += rw.insnSize;
   } while(curInsnAddr < blockEnd);
    
    
   // We iterate backwards over instructions in the block, as liveness is 
   // a backwards flow process.

   std::vector<Address>::reverse_iterator current = blockAddrs.rbegin();

   liveness_printf("%s[%d] instPoint calcLiveness: %d, 0x%lx, 0x%lx\n", 
                   FILE__, __LINE__, current != blockAddrs.rend(), *current, addr);
   
   while(current != blockAddrs.rend() && *current > addr)
   {
      ReadWriteInfo rwAtCurrent;
      if(!cachedLivenessInfo.getLivenessInfo(*current, loc.func, rwAtCurrent))
         assert(0);

      liveness_printf("%s[%d] Calculating liveness for iP 0x%lx, insn at 0x%lx\n",
                      FILE__, __LINE__, addr, *current);
      liveness_cerr << "Pre:    " << working << endl;
      working -= rwAtCurrent.written;
      working |= rwAtCurrent.read;
      liveness_cerr << "Post:   " << working << endl;
      liveness_cerr << "Current read:  " << rwAtCurrent.read << endl;
      liveness_cerr << "Current Write: " << rwAtCurrent.written << endl;
      
      ++current;
   }
   return working;
}

bool LivenessAnalyzer::query(Location loc, Type type, bitArray &bitarray) {
	LivenessSet const liveRegs = query(loc, type);
	if (!liveRegs.isValid()) return false;
	bitarray = liveRegs.bits();
	return true;
}

bool LivenessAnalyzer::query(Location loc, Type type, const MachRegister& machReg, bool &live){
	LivenessSet const liveRegs = query(loc, type);
	if (!liveRegs.isValid()) return false;
	assert(getIndex(machReg) >= 0);
	live = liveRegs.contains(machReg);
	return true;
}


// The vector of Linux's 32-bit x86 system call interface, `int 0x80`.
static constexpr uint8_t linux_i386_syscall_vector = 0x80;

static bool isInt80(Instruction const& insn) {
  if (insn.getOperation().getID() != e_int) return false;
  Result const vector = insn.getOperand(0).getValue()->eval();
  return vector.defined && vector.convert<uint8_t>() == linux_i386_syscall_vector;
}

// The ABI's syscall sets describe one instruction per architecture: `syscall`
// on x86_64, `int 0x80` on i386, `svc` on aarch64 (Linux ignores its
// immediate), `sc` on ppc64 and `ecall` on riscv64. Every other trap
// (`int N`, int3, int1, into, ebreak, and `int 0x80` in 64-bit code, which
// passes its arguments in ebx, ecx, edx, esi, edi and ebp) follows no such
// convention. It passes control to a handler (a signal handler or a tracer)
// that gets every register, so it reads every register and kills none.
static bool usesSyscallConvention(Instruction const& insn, Architecture arch) {
  switch (arch) {
    case Arch_x86_64:
      return insn.getOperation().getID() == e_syscall;
    case Arch_x86:
      return isInt80(insn);
    case Arch_aarch64:
      return insn.getOperation().getID() == aarch64_op_svc;
    case Arch_ppc64:
      // The decoder names sc power_op_svcs; it never produces power_op_sc.
      return insn.getOperation().getID() == power_op_svcs;
    case Arch_riscv64:
      return insn.getOperation().getID() == riscv64_op_ecall;
    default:
      return false;
  }
}

// Traps the decoders do not categorize as interrupts. Conditional ones (all
// but `trap` on ppc64) are included: the comparison is not known statically,
// so the trap may be taken. The x86 and riscv64 traps are interrupts.
static bool isUncategorizedTrap(Instruction const& insn, Architecture arch) {
  auto const id = insn.getOperation().getID();
  switch (arch) {
    case Arch_aarch64:
      return id == aarch64_op_brk;
    case Arch_ppc64:
      return id == power_op_tw || id == power_op_twi || id == power_op_td || id == power_op_tdi;
    default:
      return false;
  }
}

static bool isMMX(MachRegister reg) {
  auto const arch = reg.getArchitecture();
  if (arch == Arch_x86) return reg.regClass() == x86::MMX;
  if (arch == Arch_x86_64) return reg.regClass() == x86_64::MMX;
  return false;
}

ReadWriteInfo LivenessAnalyzer::calcRWSets(Instruction curInsn, Block *blk, Address a)
{

  liveness_cerr << "calcRWSets for " << curInsn.format() << " @ " << hex << a << dec << endl;
  ReadWriteInfo ret;
  ret.read = abi->makeEmpty();
  ret.written = abi->makeEmpty();
  ret.insnSize = curInsn.size();
  std::set<RegisterAST::Ptr> cur_read, cur_written;
  curInsn.getReadSet(cur_read);
  curInsn.getWriteSet(cur_written);
    liveness_printf("Read registers: \n");
  
  for (std::set<RegisterAST::Ptr>::const_iterator i = cur_read.begin(); 
       i != cur_read.end(); i++) 
  {
    MachRegister cur = (*i)->getID();
    liveness_printf("\t%s \n", cur.name().c_str());
    ret.read.insert(cur);
  }
  liveness_printf("Write Registers: \n"); 
  for (std::set<RegisterAST::Ptr>::const_iterator i = cur_written.begin(); 
       i != cur_written.end(); i++) {  
    MachRegister cur = (*i)->getID();
    liveness_printf("\t%s \n", cur.name().c_str());
    // insert() maps cur to its bit itself. Taking getBaseRegister() first
    // would be wrong on ppc64, where the decoder's ppc64::fpr<N> has base
    // vsr<32+N>, which has no bit in the ppc32 layout.
    ret.written.insert(cur);
    MachRegister const base = abi->canonicalize(cur);
    // A partial write keeps the rest of the register, so it is also a read:
    // a write of under 4 bytes, or of an MMX register, which is 64 of the 80
    // bits of its x87 register. The flags are tracked as a whole, so writing
    // one flag is not. AMDGPU VGPR/AGPR writes are EXEC-masked
    // (isAmdgpuLaneVector), so they keep the inactive lanes.
    bool const isFlags = (base == x86::flags || base == x86_64::flags);
    if ((!isFlags && cur != base && (cur.size() < 4 || isMMX(cur))) || isAmdgpuLaneVector(base))
        ret.read.insert(base);
  }
  if(curInsn.isCall()) {
      // Call instructions not at the end of a block are thunks, which are not ABI-compliant.
      // So make conservative assumptions about what they may read (ABI) but don't assume they write anything.
      LivenessSet callee;
      if(calleeReads(blk, callee)) {
        // The callee runs after the call instruction, so what the call writes
        // (the return address) is not read from the caller.
        ret.read |= (callee - ret.written);
      } else {
        ret.read |= (abi->getCallReadRegisters());
      }
      if(blk->lastInsnAddr() == a)
      {
          ret.written |= (abi->getCallWrittenRegisters());
      }
  }
  else if(curInsn.isReturn()) {
    // A summary collects what a function reads, not what its caller uses
    // after the return.
    if(!summaryMode_) {
      ret.read |= (abi->getReturnReadRegisters());
    }
    // Nothing written implicitly by a return
  }
  else if(curInsn.isBranch()) {
    if(curInsn.allowsFallThrough() && blk->lastInsnAddr() == a && hasReturnEdge(blk))
    {
      // A ppc conditional return (beqlr, bdnzlr): a branch to InstructionAPI,
      // but it returns when taken.
      ret.read |= (abi->getReturnReadRegisters());
    }
    else if(!curInsn.allowsFallThrough() && isExitBlock(blk))
    {
      //Tail call, union of call and return
      ret.read |= ((abi->getCallReadRegisters()) | (abi->getReturnReadRegisters()));
      ret.written |= (abi->getCallWrittenRegisters());
    }
  }
  else {
    // Checked before the categories: the aarch64 and ppc decoders give `svc`
    // and `sc` none.
    if (usesSyscallConvention(curInsn, abi->getArchitecture())) {
      ret.read |= (abi->getSyscallReadRegisters());
      ret.written |= (abi->getSyscallWrittenRegisters());
    } else if (curInsn.isInterrupt() || curInsn.isSyscall() ||
               isUncategorizedTrap(curInsn, abi->getArchitecture())) {
      ret.read |= (abi->getAllRegs());
    }
  }
  return ret;
}

void *LivenessAnalyzer::getPtrToInstruction(Block *block, Address addr) const{

	if (addr < block->start()) return NULL;
	if (addr > block->end()) return NULL;
	return block->region()->getPtrToInstruction(addr);
}
// The registers read by the call that ends `callBlock`: the upward-exposed reads
// of its callee. False when the callee is unknown (no single call target that
// is a function entry), when it is being summarized (recursion), or on
// architectures other than AMDGPU; the caller then assumes the ABI's call reads.
bool LivenessAnalyzer::calleeReads(Block *callBlock, LivenessSet &reads)
{
    if(!isArchitectureAMDGPU(abi->getArchitecture())) return false;
    Function *callee = nullptr;
    {
        boost::lock_guard<Block> g(*callBlock);
        for (Edge *e : callBlock->targets()) {
            if (e->type() != CALL) continue;
            if (e->sinkEdge() || callee) return false;
            std::vector<Function*> funcs;
            e->trg()->getFuncs(funcs);
            for (Function *f : funcs) {
                if (f->entry() == e->trg()) callee = f;
            }
            if (!callee) return false;
        }
    }
    if (!callee) return false;
    if (!summarizer_) {
        summarizer_ = std::make_shared<LivenessAnalyzer>(abi->getArchitecture(), 8);
        summarizer_->summaryMode_ = true;
    }
    LivenessAnalyzer &s = summaryMode_ ? *this : *summarizer_;
    return s.upwardExposedReads(callee, reads);
}

// The registers `callee` reads before writing them on some path from its entry.
bool LivenessAnalyzer::upwardExposedReads(Function *callee, LivenessSet &reads)
{
    if (summarizing_.count(callee)) return false;
    summarizing_.insert(callee);
    analyze(callee);
    summarizing_.erase(callee);
    // A callee reads a callee-saved register only to save it: by the ABI it
    // cannot depend on the value, so that read is not an input. A callee-saved
    // register that is also a call input (the stack pointer) stays.
    reads = blockData(callee, callee->entry()).in -
            (abi->getCalleeSavedRegisters() - abi->getCallReadRegisters());
    return true;
}

bool LivenessAnalyzer::hasReturnEdge(Block *block)
{
    boost::lock_guard<Block> g(*block);
    for (Edge *e : block->targets()) {
        if (e->isReturn()) return true;
    }
    return false;
}

bool LivenessAnalyzer::isExitBlock(Block *block)
{
    boost::lock_guard<Block> g(*block);
    const Block::edgelist & trgs = block->targets();

    bool interprocEdge = false;
    bool intraprocEdge = false;
    for (Block::edgelist::const_iterator eit=trgs.begin(); eit != trgs.end(); ++eit){
        if ((*eit)->isCatch()) continue;
	if ((*eit)->interproc()) interprocEdge = true; else intraprocEdge = true;
    }

    if (interprocEdge && !intraprocEdge) return true; else return false;
}
