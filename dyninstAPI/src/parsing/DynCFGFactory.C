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
      // No symbol at all, in an object being parsed one function at a time:
      // on ppc64 this is what a call inside the object looks like, since ELFv2
      // gives a function two entry points and a symbol only at the global one.
      // Note the owner so the image can bring it in and pair the two entries,
      // which is the state a full parse would have reached.
      if (_img->analysisExcluded() && addr > 8 &&
          obj->cs()->getArch() == Arch_ppc64 &&
          st->findSymbolByOffset(addr).empty()) {
        SymtabAPI::Function *gep{};
        if (st->findFuncByEntryOffset(gep, addr - 8)) {
          _img->notePowerGlobalEntry(gep);
        }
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
