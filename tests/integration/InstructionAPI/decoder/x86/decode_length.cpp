#include "Architecture.h"
#include "Instruction.h"
#include "InstructionDecoder.h"
#include "Operation_impl.h"
#include "entryIDs.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
#include <vector>

/*
 *  x86 length-only decoding test
 *
 *  InstructionDecoder::decodeLength must return what decode().size() would
 *  and advance through the buffer the same way. On x86 it takes a shortcut
 *  that skips decoding the operands, so check it against decode() on known
 *  instructions, on random bytes, and with and without an unknown-instruction
 *  callback. Also check that decodeLength does not leave state behind that
 *  changes what a later decode() on the same decoder returns.
 */

namespace di = Dyninst::InstructionAPI;

namespace {

  struct known_insn {
    std::vector<uint8_t> bytes;
    size_t length;
    char const* text;
  };

  // clang-format off
  std::vector<known_insn> const x86_64_insns = {
    {{0xc3},                                                       1, "ret"},
    {{0x90},                                                       1, "nop"},
    {{0x55},                                                       1, "push rbp"},
    {{0x66, 0x90},                                                 2, "xchg ax, ax"},
    {{0xf3, 0xc3},                                                 2, "rep ret"},
    {{0x48, 0x89, 0xe5},                                           3, "mov rbp, rsp"},
    {{0x0f, 0x1f, 0x00},                                           3, "nop [rax]"},
    {{0xc5, 0xf8, 0x77},                                           3, "vzeroupper"},
    {{0xf3, 0x0f, 0x1e, 0xfa},                                     4, "endbr64"},
    {{0x48, 0x83, 0xec, 0x10},                                     4, "sub rsp, 0x10"},
    {{0xe8, 0x00, 0x00, 0x00, 0x00},                               5, "call rel32"},
    {{0xe9, 0x10, 0x00, 0x00, 0x00},                               5, "jmp rel32"},
    {{0x0f, 0x84, 0x10, 0x00, 0x00, 0x00},                         6, "je rel32"},
    {{0x48, 0x8b, 0x05, 0x00, 0x00, 0x00, 0x00},                   7, "mov rax, [rip]"},
    {{0x48, 0x8b, 0x84, 0x24, 0x00, 0x01, 0x00, 0x00},             8, "mov rax, [rsp+0x100]"},
    {{0xc7, 0x44, 0x24, 0x08, 0x01, 0x00, 0x00, 0x00},             8, "mov dword [rsp+8], 1"},
    {{0x48, 0xb8, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}, 10, "movabs rax, imm64"},
    {{0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
                                                                  11, "data16 nop cs:[rax+rax]"},
  };

  std::vector<known_insn> const x86_insns = {
    {{0xc3},                                     1, "ret"},
    {{0x55},                                     1, "push ebp"},
    {{0x40},                                     1, "inc eax"},
    {{0x89, 0xe5},                               2, "mov ebp, esp"},
    {{0xf3, 0x0f, 0x1e, 0xfb},                   4, "endbr32"},
    {{0xe8, 0x00, 0x00, 0x00, 0x00},             5, "call rel32"},
    {{0x8b, 0x84, 0x24, 0x00, 0x01, 0x00, 0x00}, 7, "mov eax, [esp+0x100]"},
    {{0x9a, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05}, 7, "call far ptr16:32"},
  };
  // clang-format on

  // Unknown-instruction callbacks: one that steps over a single byte, and
  // one that cannot make progress
  di::Instruction one_byte_callback(di::InstructionDecoder::buffer b) {
    return di::Instruction{di::Operation{e_nop, "nop", Dyninst::Arch_x86_64}, 1, b.start,
                           Dyninst::Arch_x86_64};
  }

  di::Instruction zero_length_callback(di::InstructionDecoder::buffer) {
    return di::Instruction{};
  }

  struct callback_mode {
    char const* name;
    di::InstructionDecoder::unknown_instruction::callback_t cb;
  };

  std::vector<callback_mode> const callback_modes = {
    {"no callback", nullptr},
    {"one-byte callback", one_byte_callback},
    {"zero-length callback", zero_length_callback},
  };

  char const* arch_name(Dyninst::Architecture arch) {
    return arch == Dyninst::Arch_x86_64 ? "x86_64" : "x86";
  }

  // The sizes 'decode' gives when walking 'bytes' from the start. Stops at
  // the end of the buffer or at a zero-size instruction, which does not
  // advance the decoder.
  std::vector<size_t> sizes_by_decode(std::vector<uint8_t> const& bytes,
                                      Dyninst::Architecture arch) {
    di::InstructionDecoder d(bytes.data(), bytes.size(), arch);
    std::vector<size_t> sizes;
    while(true) {
      size_t const s = d.decode().size();
      sizes.push_back(s);
      if(s == 0) {
        break;
      }
    }
    return sizes;
  }

  std::vector<size_t> sizes_by_decodeLength(std::vector<uint8_t> const& bytes,
                                            Dyninst::Architecture arch) {
    di::InstructionDecoder d(bytes.data(), bytes.size(), arch);
    std::vector<size_t> sizes;
    while(true) {
      size_t const s = d.decodeLength();
      sizes.push_back(s);
      if(s == 0) {
        break;
      }
    }
    return sizes;
  }

  std::string hex(std::vector<uint8_t> const& bytes) {
    static char const digits[] = "0123456789abcdef";
    std::string s;
    for(auto b : bytes) {
      if(!s.empty()) {
        s += ' ';
      }
      s += digits[b >> 4];
      s += digits[b & 0xf];
    }
    return s;
  }

  bool same_walk(std::vector<uint8_t> const& bytes, Dyninst::Architecture arch,
                 char const* what) {
    auto const expected = sizes_by_decode(bytes, arch);
    auto const actual = sizes_by_decodeLength(bytes, arch);
    if(expected == actual) {
      return true;
    }
    std::cerr << arch_name(arch) << ", " << what << ": decodeLength and decode().size() differ on "
              << hex(bytes) << '\n';
    return false;
  }

  // Each known instruction has the expected length either way
  bool test_known_lengths(std::vector<known_insn> const& insns, Dyninst::Architecture arch) {
    bool ok = true;
    for(auto const& k : insns) {
      di::InstructionDecoder d1(k.bytes.data(), k.bytes.size(), arch);
      di::InstructionDecoder d2(k.bytes.data(), k.bytes.size(), arch);
      di::Instruction const insn = d1.decode();
      size_t const len = d2.decodeLength();
      if(!insn.isValid() || insn.size() != k.length || len != k.length) {
        std::cerr << arch_name(arch) << ": '" << k.text << "' (" << hex(k.bytes) << "): expected "
                  << k.length << " bytes, decode gave " << insn.size()
                  << (insn.isValid() ? "" : " (invalid)") << ", decodeLength gave " << len << '\n';
        ok = false;
      }
      if(d2.decodeLength() != 0) {
        std::cerr << arch_name(arch) << ": '" << k.text
                  << "': decodeLength did not return 0 at the end of the buffer\n";
        ok = false;
      }
    }
    return ok;
  }

  // All known instructions back to back, then every prefix of that buffer
  // (so the last instruction is truncated at every possible point)
  bool test_sequences(std::vector<known_insn> const& insns, Dyninst::Architecture arch,
                      char const* what) {
    std::vector<uint8_t> all;
    for(auto const& k : insns) {
      all.insert(all.end(), k.bytes.begin(), k.bytes.end());
    }
    bool ok = true;
    for(size_t n = 0; n <= all.size(); n++) {
      ok &= same_walk(std::vector<uint8_t>(all.begin(), all.begin() + n), arch, what);
    }
    return ok;
  }

  bool test_random(Dyninst::Architecture arch, char const* what) {
    std::mt19937 gen(20261128);
    std::uniform_int_distribution<int> byte(0, 255);
    std::uniform_int_distribution<size_t> length(1, 48);
    bool ok = true;
    for(int i = 0; i < 4000 && ok; i++) {
      std::vector<uint8_t> bytes(length(gen));
      for(auto& b : bytes) {
        b = static_cast<uint8_t>(byte(gen));
      }
      ok &= same_walk(bytes, arch, what);
    }
    return ok;
  }

  // decodeLength and decode alternating on one decoder give the same
  // instructions as decode alone. In particular, decodeLength on ENDBR64 or
  // ENDBR32 must not make the next decode() report that mnemonic.
  bool test_interleaved(std::vector<known_insn> const& insns, Dyninst::Architecture arch,
                        char const* what) {
    std::vector<uint8_t> all;
    for(auto const& k : insns) {
      all.insert(all.end(), k.bytes.begin(), k.bytes.end());
    }
    bool ok = true;
    for(int first_is_length = 0; first_is_length < 2; first_is_length++) {
      di::InstructionDecoder ref(all.data(), all.size(), arch);
      di::InstructionDecoder mixed(all.data(), all.size(), arch);
      for(size_t i = 0;; i++) {
        di::Instruction const expected = ref.decode();
        bool const use_length = (i % 2 == 0) == (first_is_length == 1);
        if(use_length) {
          size_t const len = mixed.decodeLength();
          if(len != expected.size()) {
            std::cerr << arch_name(arch) << ", " << what << ": instruction " << i
                      << ": decodeLength gave " << len << ", decode gave " << expected.size()
                      << '\n';
            ok = false;
            break;
          }
        } else {
          di::Instruction const actual = mixed.decode();
          if(actual.size() != expected.size() || actual.isValid() != expected.isValid() ||
             actual.format() != expected.format()) {
            std::cerr << arch_name(arch) << ", " << what << ": instruction " << i
                      << ": decode after decodeLength gave '" << actual.format() << "', expected '"
                      << expected.format() << "'\n";
            ok = false;
            break;
          }
        }
        if(expected.size() == 0) {
          break;
        }
      }
    }
    return ok;
  }

  // The case decodeLength has to clean up after: ENDBR, then an instruction
  // whose mnemonic decode() takes from the opcode tables
  bool test_endbr_then_decode(Dyninst::Architecture arch) {
    std::vector<uint8_t> const bytes =
        (arch == Dyninst::Arch_x86_64) ? std::vector<uint8_t>{0xf3, 0x0f, 0x1e, 0xfa, 0x90}
                                       : std::vector<uint8_t>{0xf3, 0x0f, 0x1e, 0xfb, 0x90};
    di::InstructionDecoder fresh(bytes.data() + 4, 1, arch);
    std::string const expected = fresh.decode().format();

    di::InstructionDecoder d(bytes.data(), bytes.size(), arch);
    if(d.decodeLength() != 4) {
      std::cerr << arch_name(arch) << ": ENDBR is not 4 bytes long\n";
      return false;
    }
    std::string const actual = d.decode().format();
    if(actual != expected) {
      std::cerr << arch_name(arch) << ": after decodeLength on ENDBR, 'nop' decoded as '" << actual
                << "'\n";
      return false;
    }
    return true;
  }
}

int main() {
  bool ok = true;

  // Dyninst may install a callback by default; start from none
  auto const saved = di::InstructionDecoder::unknown_instruction::unregister_callback();

  for(auto arch : {Dyninst::Arch_x86_64, Dyninst::Arch_x86}) {
    auto const& insns = (arch == Dyninst::Arch_x86_64) ? x86_64_insns : x86_insns;

    ok &= test_known_lengths(insns, arch);
    ok &= test_endbr_then_decode(arch);

    for(auto const& mode : callback_modes) {
      di::InstructionDecoder::unknown_instruction::register_callback(mode.cb);
      ok &= test_sequences(insns, arch, mode.name);
      ok &= test_random(arch, mode.name);
      ok &= test_interleaved(insns, arch, mode.name);
    }
    di::InstructionDecoder::unknown_instruction::unregister_callback();
  }

  if(saved) {
    di::InstructionDecoder::unknown_instruction::register_callback(saved);
  }

  if(!ok) {
    return EXIT_FAILURE;
  }
  std::clog << "decodeLength matches decode().size()\n";
  return EXIT_SUCCESS;
}
