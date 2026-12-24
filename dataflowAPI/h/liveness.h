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
#ifndef LIVENESS_H
#define LIVENESS_H

#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "Location.h"
#include "Instruction.h"
#include "InstructionDecoder.h"
#include "InstructionCache.h"
#include "bitArray.h"
#include "registers/abi.h"
#include <map>
#include <memory>
#include <set>
#include "Register.h"



struct livenessData{
	Dyninst::LivenessSet in, out, use, def;
};

class DYNINST_EXPORT LivenessAnalyzer{
	// Per function: a block shared by several functions has a different
	// liveness in each, because what is live at a sink edge depends on the
	// function (funcRegsDefined).
	std::map<Dyninst::ParseAPI::Function*, std::map<Dyninst::ParseAPI::Block*, livenessData>> blockLiveInfo;
	std::map<Dyninst::ParseAPI::Function*, bool> liveFuncCalculated;
        std::map<Dyninst::ParseAPI::Function*, Dyninst::LivenessSet> funcRegsDefined;
	InstructionCache cachedLivenessInfo;

	livenessData& blockData(Dyninst::ParseAPI::Function *func, Dyninst::ParseAPI::Block *block);
	const Dyninst::LivenessSet& getLivenessIn(Dyninst::ParseAPI::Function *func, Dyninst::ParseAPI::Block *block);
	const Dyninst::LivenessSet& getLivenessOut(Dyninst::ParseAPI::Function *func, Dyninst::ParseAPI::Block *block, Dyninst::LivenessSet &allRegsDefined);
	void processEdgeLiveness(Dyninst::ParseAPI::Edge* e, Dyninst::ParseAPI::Function* func, livenessData& data, Dyninst::ParseAPI::Block* block, const Dyninst::LivenessSet& allRegsDefined);
	
	void summarizeBlockLivenessInfo(Dyninst::ParseAPI::Function* func, Dyninst::ParseAPI::Block *block, Dyninst::LivenessSet &allRegsDefined);
	bool updateBlockLivenessInfo(Dyninst::ParseAPI::Function *func, Dyninst::ParseAPI::Block *block, Dyninst::LivenessSet &allRegsDefined);
	
	ReadWriteInfo calcRWSets(Dyninst::InstructionAPI::Instruction curInsn, Dyninst::ParseAPI::Block *blk, Dyninst::Address a);

	void* getPtrToInstruction(Dyninst::ParseAPI::Block *block, Dyninst::Address addr) const;	
	bool isExitBlock(Dyninst::ParseAPI::Block *block);
	bool hasReturnEdge(Dyninst::ParseAPI::Block *block);
	Dyninst::ABI const* abi;

	// AMDGPU: the registers a call to a known callee reads are the callee's
	// upward-exposed reads (read before written), computed by a second analyzer
	// in summary mode. In that mode a return reads only its own operands.
	bool summaryMode_{false};
	std::shared_ptr<LivenessAnalyzer> summarizer_;
	std::set<Dyninst::ParseAPI::Function*> summarizing_;
	bool calleeReads(Dyninst::ParseAPI::Block *callBlock, Dyninst::LivenessSet &reads);
	bool upwardExposedReads(Dyninst::ParseAPI::Function *callee, Dyninst::LivenessSet &reads);

public:
	typedef enum {Before, After} Type;
	LivenessAnalyzer(int w);
	LivenessAnalyzer(Dyninst::Architecture arch, int w);
	void analyze(Dyninst::ParseAPI::Function *func);

	bool query(Dyninst::ParseAPI::Location loc, Type type, const Dyninst::MachRegister &machReg, bool& live);
	// The registers live at `loc`. On failure the set is not valid
	// (LivenessSet::isValid), e.g. when `loc` is not a valid location.
	Dyninst::LivenessSet query(Dyninst::ParseAPI::Location loc, Type type);

	// The live registers as raw bits, indexed by getIndex(). The bits follow
	// the ABI's layout, not the per-architecture index tables of earlier
	// releases.
	bool query(Dyninst::ParseAPI::Location loc, Type type, bitArray &bitarray);

	int getIndex(Dyninst::MachRegister machReg);
	Dyninst::ABI const* getABI() const { return abi; }
};


#endif  // LIVESS_H
