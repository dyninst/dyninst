// Rewrites an object whose DT_RELA and DT_JMPREL name the same section and
// checks the relocation ranges of the result (#2585).
//
// A riscv64 executable, shared library or PIE linked by GNU ld whose only
// dynamic relocations are its PLT ones has this layout.  The rewrite follows
// BinaryEdit::writeFile: a new .dyninstInst section holding one reference to
// a function in another library, then Symtab::emit.  The new relocation goes
// in a new dynamic relocation section, which must not take the PLT section's
// name, and whose DT_RELASZ must be its own size.  DT_JMPREL and DT_PLTRELSZ
// must still cover the PLT relocations.
//
//   rela_jmprel_shared <object> <library> <function> <reloc type> <output>
//
// The files are read and written, never run, so any host can check them.  The
// result is read with libelf rather than SymtabAPI.

#include "Region.h"
#include "Symbol.h"
#include "Symtab.h"

#include <cstdlib>
#include <fcntl.h>
#include <gelf.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace st = Dyninst::SymtabAPI;

namespace {

// Closes a file descriptor when it goes out of scope.
class FileDescriptor
{
public:
  explicit FileDescriptor(int fd) : fd_{fd} {}
  ~FileDescriptor()
  {
    if (fd_ >= 0)  {
      close(fd_);
    }
  }
  FileDescriptor(FileDescriptor const &) = delete;
  FileDescriptor &operator=(FileDescriptor const &) = delete;
  int get() const { return fd_; }

private:
  int fd_;
};

// Calls elf_end on an Elf handle when it goes out of scope.
struct ElfEnd {
  void operator()(Elf *elf) const { elf_end(elf); }
};
using ElfHandle = std::unique_ptr<Elf, ElfEnd>;

struct RelaSection {
  std::string name;
  GElf_Xword size;
  std::vector<GElf_Addr> offsets;  // r_offset of each relocation
};

// The dynamic tags, the SHT_RELA sections keyed by address, and the address of
// each section by name, of an ELF file.
bool read_elf(char const *path, std::map<GElf_Sxword, GElf_Xword> &tags,
              std::map<GElf_Addr, RelaSection> &relas,
              std::map<std::string, GElf_Addr> &addrs)
{
  FileDescriptor fd{open(path, O_RDONLY)};
  if (fd.get() < 0)  {
    std::cerr << "Unable to open '" << path << "'\n";
    return false;
  }
  elf_version(EV_CURRENT);
  ElfHandle elf{elf_begin(fd.get(), ELF_C_READ, nullptr)};
  if (!elf || elf_kind(elf.get()) != ELF_K_ELF)  {
    std::cerr << "'" << path << "' is not an ELF file\n";
    return false;
  }
  size_t shstrndx{};
  if (elf_getshdrstrndx(elf.get(), &shstrndx) != 0)  {
    std::cerr << "'" << path << "': unable to find the section name table: "
              << elf_errmsg(-1) << '\n';
    return false;
  }
  for (Elf_Scn *scn = elf_nextscn(elf.get(), nullptr); scn;
       scn = elf_nextscn(elf.get(), scn))  {
    GElf_Shdr shdr{};
    if (!gelf_getshdr(scn, &shdr))  {
      std::cerr << "'" << path << "': unable to read a section header: "
                << elf_errmsg(-1) << '\n';
      return false;
    }
    char const *name{elf_strptr(elf.get(), shstrndx, shdr.sh_name)};
    if (!name)  {
      std::cerr << "'" << path << "': a section has no name: " << elf_errmsg(-1)
                << '\n';
      return false;
    }
    bool has_entries{shdr.sh_type == SHT_DYNAMIC || shdr.sh_type == SHT_RELA};
    if (has_entries && shdr.sh_entsize == 0)  {
      std::cerr << "'" << path << "': section " << name
                << " has no entry size\n";
      return false;
    }
    Elf_Data *data{elf_getdata(scn, nullptr)};
    addrs[name] = shdr.sh_addr;
    if (shdr.sh_type == SHT_DYNAMIC && data)  {
      size_t n{shdr.sh_size / shdr.sh_entsize};
      for (size_t i = 0; i < n; i++)  {
        GElf_Dyn dyn{};
        gelf_getdyn(data, i, &dyn);
        if (!tags.count(dyn.d_tag))  {
          tags[dyn.d_tag] = dyn.d_un.d_val;
        }
      }
    }  else if (shdr.sh_type == SHT_RELA && (shdr.sh_flags & SHF_ALLOC) && data)  {
      RelaSection &r = relas[shdr.sh_addr];
      r.name = name;
      r.size = shdr.sh_size;
      size_t n{shdr.sh_size / shdr.sh_entsize};
      for (size_t i = 0; i < n; i++)  {
        GElf_Rela rela{};
        gelf_getrela(data, i, &rela);
        r.offsets.push_back(rela.r_offset);
      }
    }
  }
  return true;
}

// Sets value to a tag's value.  False, with a message on stderr, if the
// object has no such tag.
bool tag_value(std::map<GElf_Sxword, GElf_Xword> const &tags, GElf_Sxword tag,
               char const *tag_name, GElf_Xword &value)
{
  auto t = tags.find(tag);
  if (t == tags.end())  {
    std::cerr << "no " << tag_name << '\n';
    return false;
  }
  value = t->second;
  return true;
}

// The SHT_RELA section a tag names, or null.  Says what is wrong on stderr.
RelaSection const *tagged_section(std::map<GElf_Sxword, GElf_Xword> const &tags,
                                  std::map<GElf_Addr, RelaSection> const &relas,
                                  GElf_Sxword tag, char const *tag_name)
{
  auto t = tags.find(tag);
  if (t == tags.end())  {
    std::cerr << "no " << tag_name << '\n';
    return nullptr;
  }
  auto r = relas.find(t->second);
  if (r == relas.end())  {
    std::cerr << tag_name << " 0x" << std::hex << t->second << std::dec
              << " is not the address of a relocation section\n";
    return nullptr;
  }
  return &r->second;
}

}

int main(int argc, char **argv)
{
  if (argc != 6)  {
    std::cerr << "Usage: " << argv[0]
              << " <object> <library> <function> <reloc type> <output>\n";
    return EXIT_FAILURE;
  }
  char const *const out_path{argv[5]};

  // The layout this is about.
  std::map<GElf_Sxword, GElf_Xword> in_tags;
  std::map<GElf_Addr, RelaSection> in_relas;
  std::map<std::string, GElf_Addr> in_addrs;
  if (!read_elf(argv[1], in_tags, in_relas, in_addrs))  {
    return EXIT_FAILURE;
  }
  GElf_Xword in_rela{};
  GElf_Xword in_jmprel{};
  GElf_Xword plt_relocs{};
  if (!tag_value(in_tags, DT_RELA, "DT_RELA", in_rela) ||
      !tag_value(in_tags, DT_JMPREL, "DT_JMPREL", in_jmprel) ||
      !tag_value(in_tags, DT_PLTRELSZ, "DT_PLTRELSZ", plt_relocs))  {
    std::cerr << argv[1] << ": not the layout to test\n";
    return EXIT_FAILURE;
  }
  if (in_rela != in_jmprel)  {
    std::cerr << argv[1] << ": DT_RELA and DT_JMPREL differ; not the layout to test\n";
    return EXIT_FAILURE;
  }

  st::Symtab *exe{};
  st::Symtab *lib{};
  if (!st::Symtab::openFile(exe, argv[1]) || !st::Symtab::openFile(lib, argv[2]))  {
    std::cerr << "Unable to open the inputs\n";
    return EXIT_FAILURE;
  }
  std::vector<st::Symbol *> syms;
  if (!lib->findSymbol(syms, argv[3]) || syms.empty())  {
    std::cerr << argv[2] << ": no symbol " << argv[3] << '\n';
    return EXIT_FAILURE;
  }

  // The new section's contents, never run.  Nothing depends on its size as
  // long as it holds the 8-byte address the relocation fills in.  The Region
  // keeps a pointer to it, so it must last until emit.
  static char code[16]{};
  exe->addRegion(exe->getFreeOffset(sizeof code), code, sizeof code, ".dyninstInst",
                 st::Region::RT_TEXTDATA, true);
  st::Region *inst{};
  if (!exe->findRegion(inst, ".dyninstInst"))  {
    std::cerr << "The new section was not added\n";
    return EXIT_FAILURE;
  }
  unsigned long const rel_type{std::strtoul(argv[4], nullptr, 0)};
  st::relocationEntry rel(inst->getMemOffset(), syms[0]->getMangledName(), syms[0], rel_type);
  if (!exe->addExternalSymbolReference(syms[0], inst, rel))  {
    std::cerr << "addExternalSymbolReference failed\n";
    return EXIT_FAILURE;
  }
  bool const emitted{exe->emit(out_path)};
  st::Symtab::closeSymtab(exe);
  st::Symtab::closeSymtab(lib);
  if (!emitted)  {
    std::cerr << "Unable to write '" << out_path << "'\n";
    return EXIT_FAILURE;
  }

  std::map<GElf_Sxword, GElf_Xword> tags;
  std::map<GElf_Addr, RelaSection> relas;
  std::map<std::string, GElf_Addr> addrs;
  if (!read_elf(out_path, tags, relas, addrs))  {
    return EXIT_FAILURE;
  }
  // Where the reference is in the output.  emitElf moves a shared library or
  // PIE up by a page or more, so it is not the address it had before emit.
  auto inst_addr = addrs.find(".dyninstInst");
  if (inst_addr == addrs.end())  {
    std::cerr << "the output has no .dyninstInst section\n";
    return EXIT_FAILURE;
  }
  GElf_Addr const ref_addr{inst_addr->second};

  int failures{0};
  RelaSection const *dyn{tagged_section(tags, relas, DT_RELA, "DT_RELA")};
  if (!dyn)  {
    failures++;
  }  else  {
    GElf_Xword relasz{};
    if (!tag_value(tags, DT_RELASZ, "DT_RELASZ", relasz))  {
      failures++;
    }  else if (relasz != dyn->size)  {
      std::cerr << "DT_RELASZ is " << relasz << ", but the section DT_RELA "
                << "names (" << dyn->name << ") is " << dyn->size << " bytes\n";
      failures++;
    }
    bool has_ref{false};
    for (auto off : dyn->offsets)  {
      if (off == ref_addr)  {
        has_ref = true;
      }
    }
    if (!has_ref)  {
      std::cerr << "the section DT_RELA names (" << dyn->name
                << ") lacks the added relocation\n";
      failures++;
    }
    if (dyn->name == ".rela.plt")  {
      std::cerr << "the section DT_RELA names is called .rela.plt\n";
      failures++;
    }
  }

  RelaSection const *plt{tagged_section(tags, relas, DT_JMPREL, "DT_JMPREL")};
  if (!plt)  {
    failures++;
  }  else  {
    GElf_Xword pltrelsz{};
    if (!tag_value(tags, DT_PLTRELSZ, "DT_PLTRELSZ", pltrelsz))  {
      failures++;
    }  else if (pltrelsz != plt->size)  {
      std::cerr << "DT_PLTRELSZ is " << pltrelsz
                << ", but the section DT_JMPREL names (" << plt->name << ") is "
                << plt->size << " bytes\n";
      failures++;
    }
    if (plt->size != plt_relocs)  {
      std::cerr << "the PLT relocations are " << plt->size
                << " bytes, the original's " << plt_relocs << '\n';
      failures++;
    }
  }

  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
