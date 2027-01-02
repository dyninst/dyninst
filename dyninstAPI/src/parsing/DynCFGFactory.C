#include "DynCFGFactory.h"
#include "Function.h"
#include "image.h"
#include "parse_block.h"
#include "parse_func.h"
#include "relocationEntry.h"

#include <boost/thread/lock_guard.hpp>
#include <limits>

namespace {

  class PLTFunction : public Dyninst::SymtabAPI::Function {
    Dyninst::SymtabAPI::relocationEntry r;

  public:
    explicit PLTFunction(Dyninst::SymtabAPI::relocationEntry re)
        : Dyninst::SymtabAPI::Function(re.getDynSym()), r{re} {
    }

    std::string getName() const override {
      return r.name();
    }

    Offset getOffset() const override {
      return r.target_addr();
    }

    unsigned int getSize() const override {
      return 0;
    }

    SymtabAPI::Module *getModule() const override {
      return nullptr;
    }
  };


  // ARM, AArch64 and RISC-V put a mapping symbol ($a, $d, $t or $x, optionally
  // followed by '.' and more) where each run of code or data starts.  RISC-V
  // can also put the ISA right after $x, as in $xrv64i2p1_m2p0.  A mapping
  // symbol is untyped and can sit where a function starts, but it is not a
  // name.
  bool isMappingSymbol(const std::string &name) {
    if (name.size() < 2 || name[0] != '$') {
      return false;
    }
    if (name[1] != 'a' && name[1] != 'd' && name[1] != 't' && name[1] != 'x') {
      return false;
    }
    return name.size() == 2 || name[2] == '.' || name.compare(0, 4, "$xrv") == 0;
  }


  // Whether a function can take this symbol's name.
  //
  // Usually the symbol is untyped (ST_NOTYPE): hand-written assembly often
  // labels an entry point without a type.  An ST_FUNCTION symbol would already
  // have been found by the caller's lookup, except in a relocatable file, so
  // it is accepted too.
  //
  // ST_CODE is the cold part GCC splits off a function, such as foo.cold.  It
  // is entered by a jump, so it is parsed as a function only if the parser
  // takes that jump for a tail call.  That is rare, but then the symbol's name
  // says more than targ<addr>.
  bool namesAFunction(Dyninst::SymtabAPI::Symbol *sym) {
    using Dyninst::SymtabAPI::Symbol;
    Symbol::SymbolType t{sym->getType()};
    if (t != Symbol::ST_FUNCTION && t != Symbol::ST_NOTYPE && t != Symbol::ST_CODE) {
      return false;
    }
    return !sym->getMangledName().empty() && !isMappingSymbol(sym->getMangledName());
  }


  // Several symbols can share an address, and findSymbolByOffset returns
  // them in no fixed order.  So the choice is fixed here: a typed symbol
  // first, then global before weak before local, then the name that sorts
  // first.
  bool outranks(Dyninst::SymtabAPI::Symbol *lhs, Dyninst::SymtabAPI::Symbol *rhs) {
    using Dyninst::SymtabAPI::Symbol;
    auto rank = [](Symbol *s) {
      int r{0};
      if (s->getType() == Symbol::ST_FUNCTION) {
        r += 3;
      }
      if (s->getLinkage() == Symbol::SL_GLOBAL) {
        r += 2;
      } else if (s->getLinkage() == Symbol::SL_WEAK) {
        r += 1;
      }
      return r;
    };
    if (rank(lhs) != rank(rhs)) {
      return rank(lhs) > rank(rhs);
    }
    return lhs->getMangledName() < rhs->getMangledName();
  }

}

namespace Dyninst { namespace DyninstAPI {

  ParseAPI::Block *DynCFGFactory::mkblock(ParseAPI::Function *f, ParseAPI::CodeRegion *r,
                                          Address addr) {
    auto *block = new parse_block(static_cast<parse_func *>(f), r, addr);

    if (_img->trackNewBlocks_) {
      _img->newBlocks_.push_back(block);
    }
    return block;
  }

  ParseAPI::Edge *DynCFGFactory::mkedge(ParseAPI::Block *src, ParseAPI::Block *trg,
                                        ParseAPI::EdgeTypeEnum type) {
    return new ParseAPI::Edge(src, trg, type);
  }

  ParseAPI::Function *DynCFGFactory::mkfunc(Address addr, ParseAPI::FuncSource src,
                                            std::string name, ParseAPI::CodeObject *obj,
                                            ParseAPI::CodeRegion *reg,
                                            InstructionSource *isrc) {
    boost::lock_guard<decltype(_mtx)> _lock{_mtx};

    SymtabAPI::Symtab *st = _img->getObject();
    SymtabAPI::Function *stf{};
    pdmodule *pdmod = _img->getOrCreateModule(st->getDefaultModule());

    auto found = obj->cs()->linkage().find(addr);
    // PLT stub
    if (found != obj->cs()->linkage().end()) {
      name = found->second;
      SymtabAPI::relocationEntry reloc;
      if (st->findPltEntryByTarget(found->first, reloc)) {
        stf = new PLTFunction(reloc);
      }
      if (stf && stf->getFirstSymbol()) {
        auto *ret = parse_func::plt_func(stf, pdmod, _img, obj, reg, isrc, src);
        // PLT stubs are typically are undefined symbols in the binary,
        // so there is no corresponding SymtabAPI::Function at Symtab level.
        // PLTFunction is a subclass of SymtabAPI::Function to represent PLT stubs.
        // However, since there is no easy way to add a PLTFunction back to the
        // Symtab object, we need to add PLTFunction to a data structure for
        // future lookup.
        _img->insertPLTParseFuncMap(stf->getName(), ret);
        return ret;
      }
    }
    if (!st->findFuncByEntryOffset(stf, addr)) {
      // A function found by following a call, not from a hint, gets a made-up
      // name, targ<addr>.  An excluded object is parsed with no hints, so
      // every function an on-demand parse finds arrives here with such a
      // name.  If the symbol table has a name for the address, use it.
      //
      // Only for an excluded object.  A normal parse gets no hint from an
      // untyped symbol either, so there the function keeps its targ<addr>
      // name; renaming it would change what existing callers see.
      SymtabAPI::Symbol *best{};
      if (_img->analysisExcluded()) {
        for (auto *sym : st->findSymbolByOffset(addr)) {
          if (!namesAFunction(sym)) {
            continue;
          }
          if (!best || outranks(sym, best)) {
            best = sym;
          }
        }
      }
      if (best) {
        name = best->getMangledName();
      }
      stf = st->createFunction(name, addr, 0, pdmod->mod());
    } else {
      pdmod = _img->getOrCreateModule(stf->getModule());
    }
    assert(stf);

    return new parse_func(stf, pdmod, _img, obj, reg, isrc, src);
  }

  ParseAPI::Block *DynCFGFactory::mksink(ParseAPI::CodeObject *obj,
                                         ParseAPI::CodeRegion *r) {
    return new parse_block(obj, r, std::numeric_limits<Address>::max());
  }

}}
