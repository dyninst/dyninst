/*
 * Parse pulled_block.S in the order that made the merge of two overlapping
 * blocks take over a block that another thread was still parsing (issue 1674),
 * and check the blocks of f1, g and h afterwards.
 *
 * The order, forced by holding parser threads in ParseCallbacks:
 *   1. h parses its block from .Lmid to the jne and registers it.
 *   2. g creates its block at .Lcommon, parses it to the jne and is held there,
 *      before the block has an end.
 *   3. f1 parses its blocks from .Llock and from .Lnolock. Both reach the jne,
 *      are split against h's block, and do not decode consistently, so they
 *      are merged at .Lcommon, where g's block already starts.
 *   4. g goes on and ends its block.
 * Before the fix the merge set the end of g's block and moved a fallthrough
 * edge to .Lmid into it; g then set another end, and the next split aborted
 * in Block::addTarget.
 *
 * The functions are parsed by one ordinary parallel parse. Several threads
 * may not each call CodeObject::parse(addr, false) at once: Parser::parse_at
 * has no lock, and its calls share _parse_state, the function lists it
 * clears, delayed_frames and the frames that each call deletes at its end.
 * Each parser thread runs one function's frame at a time, so the order can
 * only be forced if a thread is free for each of f1, g and h while the others
 * are held (OMP_NUM_THREADS=4 in CMakeLists.txt). If a function never starts
 * while the others wait, the order was not forced and the test is skipped.
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "ParseCallback.h"
#include "Region.h"
#include "Symbol.h"
#include "Symtab.h"
#include "dyninst_test_skip.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <vector>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

namespace {

// Index of each offset from f1 in pulled_block_offsets, in the order of pulled_block.S
enum Label { LABEL_LOCK, LABEL_NOLOCK, LABEL_COMMON, LABEL_MID, LABEL_JNE, LABEL_RET, LABEL_F1_END, NUM_LABELS };

// How long one step of the forced order may take before the test gives up
constexpr std::chrono::seconds step_timeout{10};

SymtabAPI::Symbol *find_symbol(SymtabAPI::Symtab *symtab, std::string const &name,
                               SymtabAPI::Symbol::SymbolType type) {
  std::vector<SymtabAPI::Symbol *> syms;
  if (!symtab->findSymbol(syms, name, type) || syms.empty()) {
    fprintf(stderr, "No symbol '%s'\n", name.c_str());
    return nullptr;
  }
  return syms.front();
}

// The offsets of the labels from f1, read from pulled_block_offsets; empty on failure
std::vector<Address> read_offsets(SymtabAPI::Symtab *symtab) {
  SymtabAPI::Symbol *table{find_symbol(symtab, "pulled_block_offsets", SymtabAPI::Symbol::ST_OBJECT)};
  if (!table) {
    return std::vector<Address>();
  }
  std::vector<std::uint64_t> raw(NUM_LABELS);
  std::size_t const table_size{raw.size() * sizeof(std::uint64_t)};
  if (table->getSize() != table_size) {
    fprintf(stderr, "pulled_block_offsets has %u bytes, not %zu\n", table->getSize(), table_size);
    return std::vector<Address>();
  }
  SymtabAPI::Region *region{symtab->findEnclosingRegion(table->getOffset())};
  if (!region || !region->getPtrToRawData()) {
    fprintf(stderr, "No data for pulled_block_offsets at %lx\n", table->getOffset());
    return std::vector<Address>();
  }
  char const *data{static_cast<char const *>(region->getPtrToRawData()) +
                   (table->getOffset() - region->getMemOffset())};
  std::memcpy(raw.data(), data, table_size);
  return std::vector<Address>(raw.begin(), raw.end());
}

// Holds parser threads at instructions and releases them on parse events,
// so that steps 1 to 4 above happen in that order.
class BlockPullScheduler : public ParseCallback {
 public:
  enum Outcome { FORCED, NOT_FORCED, FAILED };

  BlockPullScheduler(Address f1, Address g, Address h, std::vector<Address> const &offsets)
      : f1_{f1}, g_{g}, h_{h}, common_{f1 + offsets[LABEL_COMMON]}, mid_{f1 + offsets[LABEL_MID]},
        jne_{f1 + offsets[LABEL_JNE]} {}

  // After the parse: whether the order was forced, and if not, why
  Outcome outcome() {
    std::lock_guard<std::mutex> lock{mutex_};
    if (outcome_ == FORCED && !(h_registered_ && g_held_ && merged_)) {
      outcome_ = FAILED;
      message_ = "the parse ended before all steps happened";
    }
    return outcome_;
  }
  std::string message() const {
    std::lock_guard<std::mutex> lock{mutex_};
    return message_;
  }

 protected:
  void instruction_cb(Function *f, Block *b, Address addr, insn_details *) override {
    std::unique_lock<std::mutex> lock{mutex_};
    Address const func{f->addr()};
    started_.insert(func);
    if (func == g_ && addr == g_) {
      await(lock, h_registered_, "step 1: h did not register its block at .Lmid");
    } else if (func == g_ && b->start() == common_ && addr == jne_) {
      g_held_ = true;
      changed_.notify_all();
      await(lock, merged_, "step 3: f1 did not merge its blocks at .Lcommon");
    } else if (func == f1_ && addr == f1_) {
      await(lock, g_held_, "step 2: g did not reach the jne of its block at .Lcommon");
    }
  }

  void add_edge_cb(Block *b, Edge *e, edge_type_t type) override {
    std::lock_guard<std::mutex> lock{mutex_};
    // h adds the out-edges of its block only after registering it
    if (type == target && b->start() == mid_) {
      h_registered_ = true;
    }
    // The merge links the blocks from .Llock and .Lnolock to the block at .Lcommon
    if (type == source && b->start() == common_ && e->type() == FALLTHROUGH) {
      merged_ = true;
    }
    changed_.notify_all();
  }

 private:
  // Waits until event is set. On a timeout, releases every held thread. The
  // order was not forced if one of f1, g and h never started: no thread was
  // free for it while the others were held.
  void await(std::unique_lock<std::mutex> &lock, bool const &event, char const *step) {
    if (changed_.wait_for(lock, step_timeout, [this, &event]() { return event || gave_up_; })) {
      return;
    }
    gave_up_ = true;
    changed_.notify_all();
    std::vector<Address> const funcs{f1_, g_, h_};
    bool const all_started{std::all_of(funcs.begin(), funcs.end(),
                                       [this](Address a) { return started_.count(a) != 0; })};
    outcome_ = all_started ? FAILED : NOT_FORCED;
    message_ = all_started ? step : "order not forced: one of f1, g and h never ran while the others were held";
  }

  Address const f1_;
  Address const g_;
  Address const h_;
  Address const common_;
  Address const mid_;
  Address const jne_;

  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::set<Address> started_;
  bool h_registered_{false};
  bool g_held_{false};
  bool merged_{false};
  bool gave_up_{false};
  Outcome outcome_{FORCED};
  std::string message_;
};

// A block in f1's code, as offsets from f1. fallthrough is the start of the
// block that its fallthrough or not-taken edge goes to, ADDRESS_INVALID if none.
struct BlockShape {
  Address start;
  Address end;
  Address fallthrough;

  bool operator==(BlockShape const &o) const {
    return start == o.start && end == o.end && fallthrough == o.fallthrough;
  }
  bool operator<(BlockShape const &o) const { return start < o.start; }
};

void print_shapes(char const *what, std::vector<BlockShape> const &shapes) {
  fprintf(stderr, "  %s:\n", what);
  std::for_each(shapes.begin(), shapes.end(), [](BlockShape const &s) {
    fprintf(stderr, "    [%lx,%lx) fallthrough %lx\n", s.start, s.end, s.fallthrough);
  });
}

// Checks the blocks of the function named name that lie in f1's code
bool check_blocks(CodeObject &co, std::string const &name, Address f1, Address f1_size,
                  std::vector<BlockShape> const &expected) {
  CodeObject::funclist const &funcs{co.funcs()};
  auto const fit = std::find_if(funcs.begin(), funcs.end(),
                                [&name](Function *f) { return f->name() == name; });
  if (fit == funcs.end()) {
    fprintf(stderr, "No function '%s'\n", name.c_str());
    return false;
  }
  auto const blocks = (*fit)->blocks();
  std::vector<Block *> in_f1;
  std::copy_if(blocks.begin(), blocks.end(), std::back_inserter(in_f1),
               [f1, f1_size](Block *b) { return b->start() >= f1 && b->start() < f1 + f1_size; });
  std::vector<BlockShape> actual;
  std::transform(in_f1.begin(), in_f1.end(), std::back_inserter(actual), [f1](Block *b) {
    Block::edgelist const &targets{b->targets()};
    auto const ft = std::find_if(targets.begin(), targets.end(), [](Edge *e) {
      return !e->sinkEdge() && (e->type() == FALLTHROUGH || e->type() == COND_NOT_TAKEN);
    });
    Address const fallthrough{ft == targets.end() ? ADDRESS_INVALID : (*ft)->trg()->start() - f1};
    return BlockShape{b->start() - f1, b->end() - f1, fallthrough};
  });
  std::sort(actual.begin(), actual.end());
  if (actual.size() == expected.size() && std::equal(actual.begin(), actual.end(), expected.begin())) {
    return true;
  }
  fprintf(stderr, "Blocks of %s in f1's code, as offsets from f1, differ:\n", name.c_str());
  print_shapes("expected", expected);
  print_shapes("actual", actual);
  return false;
}

}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s <binary>\n", argv[0]);
    return EXIT_FAILURE;
  }

  SymtabAPI::Symtab *symtab{nullptr};
  if (!SymtabAPI::Symtab::openFile(symtab, argv[1])) {
    fprintf(stderr, "Unable to open '%s'\n", argv[1]);
    return EXIT_FAILURE;
  }
  SymtabAPI::Symbol *f1_sym{find_symbol(symtab, "f1", SymtabAPI::Symbol::ST_FUNCTION)};
  SymtabAPI::Symbol *g_sym{find_symbol(symtab, "g", SymtabAPI::Symbol::ST_FUNCTION)};
  SymtabAPI::Symbol *h_sym{find_symbol(symtab, "h", SymtabAPI::Symbol::ST_FUNCTION)};
  std::vector<Address> const offsets{read_offsets(symtab)};
  if (!f1_sym || !g_sym || !h_sym || offsets.empty()) {
    return EXIT_FAILURE;
  }
  Address const f1{f1_sym->getOffset()};

  // The CodeObject deletes its callbacks
  BlockPullScheduler *scheduler{new BlockPullScheduler{f1, g_sym->getOffset(), h_sym->getOffset(), offsets}};
  SymtabCodeSource source{symtab};
  CodeObject co{&source, nullptr, scheduler};  // the constructor parses

  BlockPullScheduler::Outcome const outcome{scheduler->outcome()};
  if (outcome == BlockPullScheduler::NOT_FORCED) {
    return skip_message(scheduler->message());
  }
  if (outcome == BlockPullScheduler::FAILED) {
    fprintf(stderr, "%s\n", scheduler->message().c_str());
    return EXIT_FAILURE;
  }

  Address const lock{offsets[LABEL_LOCK]};
  Address const nolock{offsets[LABEL_NOLOCK]};
  Address const common{offsets[LABEL_COMMON]};
  Address const mid{offsets[LABEL_MID]};
  Address const ret{offsets[LABEL_RET]};
  Address const f1_size{offsets[LABEL_F1_END]};
  // The code from .Lcommon on, which g reaches; h starts at .Lmid, one block later
  std::vector<BlockShape> const shared{
      {common, mid, mid},
      {mid, ret, ret},
      {ret, f1_size, ADDRESS_INVALID},
  };
  std::vector<BlockShape> f1_blocks{
      {0, lock, lock},
      {lock, common, common},
      {nolock, common, common},
  };
  f1_blocks.insert(f1_blocks.end(), shared.begin(), shared.end());
  std::vector<BlockShape> const h_blocks(shared.begin() + 1, shared.end());

  bool const f1_ok{check_blocks(co, "f1", f1, f1_size, f1_blocks)};
  bool const g_ok{check_blocks(co, "g", f1, f1_size, shared)};
  bool const h_ok{check_blocks(co, "h", f1, f1_size, h_blocks)};
  return f1_ok && g_ok && h_ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
