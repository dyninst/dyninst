#include "find_main.h"
#include "Symtab.h"

namespace Dyninst { namespace DyninstAPI { namespace pe {

  namespace st = Dyninst::SymtabAPI;

  /*
   * Microsoft Portable Executable and Common Object File Format Specification
   * Revision 11
   * January 23, 2017
   *
   * 3.4.1 Optional Header Standard Fields (Image Only)
   */

  main_addr_t find_main(st::Symtab *symtab) {

    /* AddressOfEntryPoint
     *
     *  The address of the entry point relative to the image base when the executable
     *  file is loaded into memory. For program images, this is the starting address.
     *  For device drivers, this is the address of the initialization function. An
     *  entry point is optional for DLLs.
     *
     *  When no entry point is present, this field -- must be zero --.
     */
    const auto entry = symtab->getEntryOffset();

    // It is technically possible that the image's entry actually starts
    // at address zero, but that seems very unlikely. Assume a zero value
    // here indicates there is no entry point.
    if(entry == Dyninst::ADDR_NULL) {
      return main_addr_t{}.unknown();
    }

    return main_addr_t{entry};
  }

}}}
