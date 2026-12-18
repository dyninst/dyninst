from Instruction.mnemonics import Mnemonic

import argparse


parser = argparse.ArgumentParser(
    description="Import third-party instruction decoder entries into Dyninst",
    epilog="""
  The mnemonics are stored in the output file 'mnemonics.<arch>'. This can be directly copied to
  the appropriate architecture file in Dyninst (e.g., common/mnemonics/x86_entryIDs.h).
""",
)
parser.add_argument(
    "--decoder-dir",
    type=str,
    required=True,
    help="Source directory for the third-party decoder (e.g., /capstone-engine/capstone/)",
)
parser.add_argument(
    "--dyninst-dir",
    type=str,
    required=True,
    help="Dyninst source directory (e.g., /dyninst/src/)",
)

parser.add_argument(
    "--arch", type=str, choices=["x86", "aarch64", "ppc", "riscv64"], default="x86"
)
args = parser.parse_args()

print("Processing mnemonics for {0:s}".format(args.arch))

if args.arch == "x86":
    from zydis import mnemonics

    parser = mnemonics.load(args.decoder_dir, args.dyninst_dir)
elif args.arch == "aarch64":
    from capstone.aarch64 import mnemonics as capm

    parser = capm.load(args.decoder_dir, args.dyninst_dir)

elif args.arch == "ppc":
    from capstone.ppc import mnemonics as capm

    parser = capm.load(args.decoder_dir, args.dyninst_dir)
elif args.arch == "riscv64":
    from capstone.riscv64 import mnemonics as capm

    parser = capm.load(args.decoder_dir, args.dyninst_dir)
else:
    raise argparse.ArgumentError(f"Unknown arch '{args.arch}'")


## Check for duplicates
#if True:
#    all_mnemonics: list[Mnemonic] = []
#    srcs = [
#        parser.external,
#        parser.missing,
#        parser.pseudo,
#        parser.dyninst,
#    ]
#    for src in srcs:
#        for m in src:
#            if m in all_mnemonics:
#                raise RuntimeError(f"Duplicate mnemonic: '({m.name},{m.alias})'")
#            all_mnemonics.append(m)
#    del all_mnemonics


with open("mnemonics.{0:s}".format(args.arch), "w") as f:
    prefix = parser.dyninst_prefix
    for p in parser.pseudo:
        f.write(f"{prefix}_{p.name}, /* pseudo mnemonic */\n")
        if p.alias:
            f.write(f"{prefix}_{p.alias} = {prefix}_{p.name}, /* pseudo mnemonic */\n")

    all_mnemonics = sorted(
        (set(parser.external) | set(parser.missing) | set(parser.aliases))
        - set(parser.pseudo)
    )

    seen: set[str] = set()
    for m in all_mnemonics:
        if not m.name in seen:
            seen.add(m.name)
            f.write(f"{prefix}_{m.name}")
            if m.comment:
                f.write(f", {m.comment}\n")
            else:
                f.write(",\n")

        if m.alias:
            f.write(f"{prefix}_{m.alias} = {prefix}_{m.name},\n")
    del all_mnemonics


print("New mnemonics added from third-party decoder: ")
if True:
    new_mnemonics = set(parser.external) - set(parser.dyninst)
    if len(new_mnemonics) > 0:
        for m in sorted(new_mnemonics):
            print("    {0:s}".format(m))
    else:
        print("None")
    del new_mnemonics


print("\nMnemonics known to be missing from third-party decoder: ")
if True:
    if len(parser.missing) > 0:
        for m in sorted(parser.missing):
            print("    {0:s}".format(m))
    else:
        print("None")


print("\nMnemonics found in Dyninst, but not third-party decoder (likely an error!!): ")
if True:
    missing = (
        set(parser.dyninst)
        - set(parser.aliases)
        - set(parser.external)
        - set(parser.missing)
        - set(parser.pseudo)
    )
    if len(missing) > 0:
        print()
        for m in sorted(missing):
            print(f"    ({m.name}, alias='{m.alias}')")
    else:
        print("None")
    del missing
