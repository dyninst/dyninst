#include "Absloc.h"
#include "AbslocInterface.h"
#include "CFG.h"
#include "CodeSource.h"
#include "debug.h"
#include "DynAST.h"
#include "dyntypes.h"
#include "find_main.h"
#include "Graph.h"
#include "Instruction.h"
#include "InstructionDecoder.h"
#include "registers/aarch64_regs.h"
#include "Result.h"
#include "slicing.h"
#include "SymEval.h"
#include "Symtab.h"
#include "unaligned_memory_access.h"

#include <elf.h>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

/*
 * On aarch64 glibc's _start passes the address of main to __libc_start_main
 * in x0. sysdeps/aarch64/start.S computes it in one of these ways, chosen by
 * how the start file is built:
 *
 *     adrp x0, :got:main               PIC and SHARED: the start file of a
 *     ldr  x0, [x0, :got_lo12:main]    PIE (Scrt1.o)
 *
 *     adrp x0, __wrap_main             PIC and not SHARED: crt1.o of a glibc
 *     add  x0, x0, :lo12:__wrap_main   built with static-PIE support (2.27 on)
 *
 *     movz x0, #:abs_g3:main           not PIC: crt1.o of a glibc built
 *     movk x0, #:abs_g2_nc:main        without it (2.27 on, the MOVL macro)
 *     movk x0, #:abs_g1_nc:main
 *     movk x0, #:abs_g0_nc:main
 *
 *     ldr  x0, =main                   not PIC, glibc 2.26 and earlier: a
 *                                      literal placed after the code
 *
 * In the GOT and literal forms, main's address is a word in memory: a GOT
 * slot or a literal. What puts it there is a dynamic relocation against the word:
 * R_AARCH64_RELATIVE whose addend is main when main is not exported (the
 * usual stripped PIE), or R_AARCH64_GLOB_DAT / R_AARCH64_ABS64 against main
 * when it is. A static non-PIE link resolves the word at link time, so with no
 * relocation its contents are main.
 *
 * __wrap_main is a stub start.S defines right after _start:
 *
 *     __wrap_main:  b     main
 *
 * From glibc 2.33 on, a hint comes before the branch: bti c, or nop in a glibc
 * built without BTI (2.34 to 2.41); 2.27 to 2.32 have the bare branch.
 *
 * A _start built for BTI begins with bti c, which writes no register and is
 * passed over like the other argument setup.
 *
 * Rather than match these sequences, find_main slices back from the
 * instruction that sets x0 before the call and lets SymEval work out its value.
 */

namespace {

  namespace df = Dyninst::DataflowAPI;
  namespace st = Dyninst::SymtabAPI;
  namespace pa = Dyninst::ParseAPI;
  namespace ia = Dyninst::InstructionAPI;

  // A pointer to the size bytes at addr in the file, or nullptr when they are not
  // all in the file (outside every region, or in .bss).
  void const *file_bytes(st::Symtab *linkedFile, Dyninst::Address addr, Dyninst::Address size) {
    st::Region *reg{linkedFile->findEnclosingRegion(addr)};
    if(reg == nullptr || reg->getPtrToRawData() == nullptr ||
       reg->getRegionType() == st::Region::RT_BSS) {
      return nullptr;
    }
    Dyninst::Address const off{addr - reg->getMemOffset()};
    if(off > reg->getDiskSize() || reg->getDiskSize() - off < size) {
      return nullptr;
    }
    return static_cast<char const *>(reg->getPtrToRawData()) + off;
  }

  // Whether addr lies in code. isValidAddress accepts any loadable region when a
  // binary is opened for rewriting, and when _start is not glibc's the x0 of some
  // other call can be a string in .rodata.
  bool is_code_address(st::Symtab *linkedFile, Dyninst::Address addr) {
    st::Region *reg{linkedFile->findEnclosingRegion(addr)};
    return reg != nullptr && (reg->getRegionType() == st::Region::RT_TEXT ||
                              reg->getRegionType() == st::Region::RT_TEXTDATA);
  }

  // The address held in the GOT slot or literal at slot, or ADDRESS_INVALID if it
  // cannot be known without running the program.
  Dyninst::Address read_got_slot(st::Symtab *linkedFile, Dyninst::Address slot) {
    std::vector<st::Region *> regions;
    linkedFile->getAllRegions(regions);
    for(st::Region *reg : regions) {
      for(st::relocationEntry const &rel : reg->getRelocations()) {
        if(rel.rel_addr() != slot) {
          continue;
        }
        if(rel.getRelType() == R_AARCH64_RELATIVE) {
          return rel.addend();
        }
        bool const against_symbol{rel.getRelType() == R_AARCH64_GLOB_DAT ||
                                  rel.getRelType() == R_AARCH64_ABS64};
        if(against_symbol && rel.getDynSym() != nullptr && rel.getDynSym()->getOffset() != 0) {
          return rel.getDynSym()->getOffset() + rel.addend();
        }
        return Dyninst::ADDRESS_INVALID;
      }
    }

    // No relocation: the linker wrote the final value.
    void const *data{file_bytes(linkedFile, slot, sizeof(uint64_t))};
    if(data == nullptr) {
      return Dyninst::ADDRESS_INVALID;
    }
    return static_cast<Dyninst::Address>(Dyninst::read_memory_as<uint64_t>(data));
  }

  /*
   * Folds the expression SymEval gives for x0 to an address. The PC is the
   * address of the instruction that reads it (SymEval leaves it as an input
   * variable at that address). Constants and their sums, masks, shifts, bit
   * extracts and sign extensions fold; a load from a constant address is
   * resolved with read_got_slot, because the word it reads (a GOT slot or a
   * literal) is filled by a relocation or by the linker, not by any
   * instruction. Anything else (another input register, an unknown load) stays
   * unresolved.
   */
  class MainAddressVisitor final : public Dyninst::ASTVisitor {
    using ASTVisitor::visit;
    st::Symtab *linkedFile;

  public:
    explicit MainAddressVisitor(st::Symtab *obj) : linkedFile{obj} {}

    ASTPtr visit(Dyninst::AST *a) override { return a->ptr(); }

    ASTPtr visit(df::BottomAST *a) override { return a->ptr(); }

    ASTPtr visit(df::ConstantAST *c) override { return c->ptr(); }

    ASTPtr visit(df::VariableAST *v) override {
      Dyninst::Absloc const &loc = v->val().reg.absloc();
      if(loc.type() == Dyninst::Absloc::Register &&
         loc.reg() == Dyninst::MachRegister::getPC(Dyninst::Arch_aarch64)) {
        return df::ConstantAST::create(df::Constant(v->val().addr));
      }
      return v->ptr();
    }

    ASTPtr visit(df::RoseAST *r) override {
      Dyninst::AST::Children kids;
      for(unsigned i = 0; i < r->numChildren(); ++i) {
        kids.push_back(r->child(i)->accept(this));
      }

      auto constant = [&kids](unsigned i, uint64_t &v) {
        if(i >= kids.size() || kids[i]->getID() != Dyninst::AST::V_ConstantAST) {
          return false;
        }
        v = df::ConstantAST::convert(kids[i])->val().val;
        return true;
      };
      auto folded = [](uint64_t v) { return df::ConstantAST::create(df::Constant(v)); };

      uint64_t a{};
      uint64_t b{};
      switch(r->val().op) {
        case df::ROSEOperation::addOp:
          if(constant(0, a) && constant(1, b)) {
            return folded(a + b);
          }
          break;
        case df::ROSEOperation::andOp:
          if(constant(0, a) && constant(1, b)) {
            return folded(a & b);
          }
          break;
        case df::ROSEOperation::orOp:
          if(constant(0, a) && constant(1, b)) {
            return folded(a | b);
          }
          break;
        case df::ROSEOperation::shiftLOp:
          if(constant(0, a) && constant(1, b) && b < 64) {
            return folded(a << b);
          }
          break;
        case df::ROSEOperation::extractOp: {
          // extract(value, lo, hi): bits lo..hi of value; an upper bound of 0
          // or past bit 63 keeps the rest
          uint64_t lo{};
          uint64_t hi{};
          if(constant(0, a) && constant(1, lo) && constant(2, hi) && lo < 64) {
            uint64_t v{a >> lo};
            if(hi > lo && hi - lo < 64) {
              v &= (uint64_t{1} << (hi - lo)) - 1;
            }
            return folded(v);
          }
          break;
        }
        case df::ROSEOperation::signExtendOp:
          // signExtend(value, width): only a width below 64 changes a 64-bit value
          if(constant(0, a) && constant(1, b)) {
            if(b > 0 && b < 64 && (a & (uint64_t{1} << (b - 1))) != 0) {
              a |= ~((uint64_t{1} << b) - 1);
            }
            return folded(a);
          }
          break;
        case df::ROSEOperation::derefOp:
          if(constant(0, a)) {
            Dyninst::Address const word{read_got_slot(linkedFile, a)};
            if(word != Dyninst::ADDRESS_INVALID) {
              return folded(word);
            }
          }
          break;
        default:
          break;
      }
      return df::RoseAST::create(r->val(), kids);
    }
  };

  /*
   * The expression for node's assignment, with the expressions of the
   * assignments that define its inputs substituted in. This is what
   * SymEval::expand does for a whole slice, less its stack simplification: that
   * needs StackAnalysis, which is not implemented for aarch64.
   */
  Dyninst::AST::Ptr expand_slice_node(Dyninst::SliceNode::Ptr node,
                                      std::map<Dyninst::SliceNode::Ptr, Dyninst::AST::Ptr> &done) {
    auto const known = done.find(node);
    if(known != done.end()) {
      return known->second;
    }
    done[node] = Dyninst::AST::Ptr(); // no expression while on the path (cycles)
    if(!node->assign()) {
      return Dyninst::AST::Ptr();
    }
    constexpr bool apply_visitors = false;
    Dyninst::AST::Ptr ast{df::SymEval::expand(node->assign(), apply_visitors).first};
    if(!ast) {
      return ast;
    }
    Dyninst::EdgeIterator begin;
    Dyninst::EdgeIterator end;
    node->ins(begin, end);
    for(; begin != end; ++begin) {
      auto edge{boost::static_pointer_cast<Dyninst::SliceEdge>(*begin)};
      auto source{boost::static_pointer_cast<Dyninst::SliceNode>(edge->source())};
      Dyninst::AST::Ptr definition{expand_slice_node(source, done)};
      if(!definition) {
        continue;
      }
      auto use{df::VariableAST::create(df::Variable(edge->data(), node->addr()))};
      ast = Dyninst::AST::substitute(ast, use, definition);
    }
    done[node] = ast;
    return ast;
  }

  bool writes_x0(ia::Instruction const &insn) {
    std::set<ia::RegisterAST::Ptr> written;
    insn.getWriteSet(written);
    for(auto const &r : written) {
      if(r->getID().getBaseRegister() == Dyninst::aarch64::x0.getBaseRegister()) {
        return true;
      }
    }
    return false;
  }

  /*
   * b ends with the call to __libc_start_main. Returns the address of main that
   * _start passes in x0, or ADDRESS_INVALID if it cannot be worked out from the
   * code: slice back from the last instruction in b that writes x0, expand the
   * slice to an expression, and fold it.
   */
  Dyninst::Address evaluate_main_address(st::Symtab *linkedFile, pa::Function *f, pa::Block *b) {
    pa::Block::Insns insns;
    b->getInsns(insns);
    ia::Instruction x0_def;
    Dyninst::Address x0_def_addr{Dyninst::ADDRESS_INVALID};
    for(auto const &i : insns) {
      if(writes_x0(i.second)) {
        x0_def = i.second;
        x0_def_addr = i.first;
      }
    }
    if(x0_def_addr == Dyninst::ADDRESS_INVALID) {
      startup_printf("find_main: aarch64: no x0 write in block 0x%lx\n", b->start());
      return Dyninst::ADDRESS_INVALID;
    }

    // No stack analysis: x0 does not involve the stack, and stack analysis is
    // not implemented for aarch64.
    constexpr bool cache = true;
    constexpr bool stack_analysis = false;
    Dyninst::AssignmentConverter conv(cache, stack_analysis);
    std::vector<Dyninst::Assignment::Ptr> assigns;
    conv.convert(x0_def, x0_def_addr, f, b, assigns);
    Dyninst::Assignment::Ptr x0_assign;
    for(auto const &a : assigns) {
      Dyninst::Absloc const &out{a->out().absloc()};
      if(out.type() == Dyninst::Absloc::Register &&
         out.reg().getBaseRegister() == Dyninst::aarch64::x0.getBaseRegister()) {
        x0_assign = a;
      }
    }
    if(!x0_assign) {
      startup_printf("find_main: aarch64: no x0 assignment at 0x%lx (%zu)\n", x0_def_addr,
                     assigns.size());
      return Dyninst::ADDRESS_INVALID;
    }

    Dyninst::Slicer slicer(x0_assign, b, f, cache, stack_analysis);
    Dyninst::Slicer::Predicates preds;
    Dyninst::GraphPtr slice{slicer.backwardSlice(preds)};
    Dyninst::NodeIterator nbegin;
    Dyninst::NodeIterator nend;
    slice->allNodes(nbegin, nend);
    std::map<Dyninst::SliceNode::Ptr, Dyninst::AST::Ptr> done;
    Dyninst::AST::Ptr value;
    // The slicer converts the instruction again, so the root node holds its own
    // copy of the assignment: find it by address and output.
    for(; nbegin != nend; ++nbegin) {
      auto node{boost::static_pointer_cast<Dyninst::SliceNode>(*nbegin)};
      Dyninst::Assignment::Ptr a{node->assign()};
      if(a && a->addr() == x0_def_addr && a->out() == x0_assign->out()) {
        value = expand_slice_node(node, done);
      }
    }

    // SymEval gives no expression for a load from a fixed address, such as LDR
    // (literal): its assignment's only input is that memory word.
    if(!value) {
      std::vector<Dyninst::AbsRegion> const &in = x0_assign->inputs();
      if(in.size() == 1 && in[0].absloc().type() == Dyninst::Absloc::Heap) {
        return read_got_slot(linkedFile, in[0].absloc().addr());
      }
      startup_printf("find_main: aarch64: x0 at 0x%lx: no expression\n", x0_def_addr);
      return Dyninst::ADDRESS_INVALID;
    }
    startup_printf("find_main: aarch64: x0 at 0x%lx: %s\n", x0_def_addr, value->format().c_str());

    MainAddressVisitor fold{linkedFile};
    Dyninst::AST::Ptr result{value->accept(&fold)};
    if(result->getID() != Dyninst::AST::V_ConstantAST) {
      startup_printf("find_main: aarch64: x0 at 0x%lx does not fold: %s\n", x0_def_addr,
                     result->format().c_str());
      return Dyninst::ADDRESS_INVALID;
    }
    return static_cast<Dyninst::Address>(df::ConstantAST::convert(result)->val().val);
  }

  // How far after the entry point __wrap_main may lie. It follows _start
  // directly, and glibc's _start is about 14 instructions; the limit leaves room
  // for alignment padding while keeping a main that starts with a tail call,
  // further away, from being taken for the stub.
  constexpr Dyninst::Address wrap_main_max_distance{256};

  // If addr is a __wrap_main stub close behind the entry point, where it
  // branches; otherwise addr.
  Dyninst::Address follow_wrap_main(st::Symtab *linkedFile, Dyninst::Address entry,
                                    Dyninst::Address addr) {
    if(addr <= entry || addr - entry > wrap_main_max_distance) {
      return addr;
    }
    // two instructions at most: an optional hint, then the branch
    constexpr unsigned insn_size{4};
    constexpr unsigned max_len{2 * insn_size};
    unsigned len{max_len};
    void const *code{file_bytes(linkedFile, addr, len)};
    if(code == nullptr) {
      len = insn_size;
      code = file_bytes(linkedFile, addr, len);
    }
    if(code == nullptr) {
      return addr;
    }
    ia::InstructionDecoder dec(code, len, Dyninst::Arch_aarch64);

    Dyninst::Address pc{addr};
    ia::Instruction insn{dec.decode()};
    if(insn.isValid() && (insn.getOperation().getID() == aarch64_op_hint ||
                          insn.getOperation().getID() == aarch64_op_nop_hint)) {
      pc += insn.size();
      insn = dec.decode();
    }
    if(!insn.isValid() || insn.getOperation().getID() != aarch64_op_b_uncond) {
      return addr;
    }
    ia::Expression::Ptr target{insn.getControlFlowTarget()};
    if(!target) {
      return addr;
    }
    ia::RegisterAST thePC(Dyninst::MachRegister::getPC(Dyninst::Arch_aarch64));
    target->bind(&thePC, ia::Result(ia::u64, pc));
    ia::Result res{target->eval()};
    return res.defined ? res.convert<Dyninst::Address>() : addr;
  }

}

namespace Dyninst { namespace DyninstAPI { namespace aarch64 {

  /*
   * As on ppc64: try _start's entry block, which makes the __libc_start_main
   * call in glibc's _start, then each call-edge source, until one yields an
   * address in code. A __wrap_main stub is followed to main. A value outside
   * the code, such as a string a different _start passes, or a .plt stub, is
   * not main.
   */
  main_addr_t find_main(st::Symtab *linkedFile, pa::Block *entryBlock,
                        pa::SymtabCodeSource const &scs, pa::Function *f) {
    std::vector<pa::Block *> candidates;
    if(entryBlock) {
      candidates.push_back(entryBlock);
    }
    for(pa::Edge *e : f->callEdges()) {
      if(e->src() && e->src() != entryBlock) {
        candidates.push_back(e->src());
      }
    }

    st::Region *plt{};
    linkedFile->findRegion(plt, ".plt");

    for(pa::Block *b : candidates) {
      Dyninst::Address cand{evaluate_main_address(linkedFile, f, b)};
      if(cand == Dyninst::ADDRESS_INVALID) {
        continue;
      }
      cand = follow_wrap_main(linkedFile, f->addr(), cand);
      if(!scs.isValidAddress(cand) || !is_code_address(linkedFile, cand) ||
         (plt != nullptr && plt->isOffsetInRegion(cand))) {
        startup_printf("find_main: aarch64: 0x%lx is not code\n", cand);
        continue;
      }
      return main_addr_t{cand};
    }
    return main_addr_t{}.unknown();
  }

}}}
