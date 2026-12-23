#include <cstdlib>
#include <iostream>
#include <set>

#include "CFG.h"
#include "CodeObject.h"
#include "Instruction.h"
#include "Result.h"

namespace pa = Dyninst::ParseAPI;
namespace ia = Dyninst::InstructionAPI;

/*
 * Each binary in test_binaries/parseAPI/JumpTableCases/aarch64 has one function f that
 * dispatches through a jump table to eight cases. Case k starts with 'mov w0, #(10 + k)'.
 * The jump must have exactly the eight cases as its targets and no sink edge.
 */
namespace {
  constexpr int num_cases = 8;
  constexpr long first_case_value = 10;

  // The immediate that the first instruction of the block writes to w0, or -1
  long case_value(pa::Block *b) {
    ia::Instruction insn = b->getInsn(b->start());
    if(!insn.isValid() || insn.size() == 0)
      return -1;
    std::vector<ia::Operand> const &ops = insn.getAllOperands();
    if(ops.size() != 2 || insn.format().find("w0") == std::string::npos)
      return -1;
    ia::Result r = ops[1].getValue()->eval();
    if(!r.defined)
      return -1;
    return static_cast<long>(r.convert<long>());
  }
}

int main(int argc, char **argv) {
  if(argc != 2) {
    std::cerr << "Usage: " << argv[0] << " <file>\n";
    return EXIT_FAILURE;
  }
  pa::SymtabCodeSource scs{argv[1]};
  pa::CodeObject co{&scs};
  co.parse();

  pa::Function *f{nullptr};
  for(pa::Function *g : co.funcs()) {
    if(g->name() == "f")
      f = g;
  }
  if(!f) {
    std::cerr << "function f not found\n";
    return EXIT_FAILURE;
  }

  pa::Block *jump{nullptr};
  for(pa::Block *b : f->blocks()) {
    for(pa::Edge *e : b->targets()) {
      if(e->type() == pa::INDIRECT)
        jump = b;
    }
  }
  if(!jump) {
    std::cerr << "no indirect jump in f\n";
    return EXIT_FAILURE;
  }

  int bad{0};
  std::set<long> values;
  std::set<Dyninst::Address> targets;
  for(pa::Edge *e : jump->targets()) {
    if(e->type() != pa::INDIRECT)
      continue;
    if(e->sinkEdge()) {
      std::cerr << std::hex << "jump at 0x" << jump->last() << " has a sink edge\n";
      ++bad;
      continue;
    }
    targets.insert(e->trg_addr());
    long const v = case_value(e->trg());
    if(v < first_case_value || v >= first_case_value + num_cases) {
      std::cerr << std::hex << "jump at 0x" << jump->last() << " has the target 0x" << e->trg_addr()
                << ", which is not a case\n";
      ++bad;
      continue;
    }
    values.insert(v);
  }
  if(targets.size() != num_cases || values.size() != num_cases) {
    std::cerr << std::hex << "jump at 0x" << jump->last() << " has " << std::dec << targets.size()
              << " targets and reaches " << values.size() << " of the " << num_cases << " cases\n";
    ++bad;
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
