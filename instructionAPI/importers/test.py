#from zydis import mnemonics as zydm
#
#cap_dir = "/home/tim/workspace/capstone-engine/capstone/build/install"
# ext_dir = "/home/tim/workspace/zydis/build/install"
# dyn_dir = "/home/tim/paradyn/dyninst"
#
# ms = zydm.load(ext_dir, dyn_dir)
#
# with open("x86-mnemonics-names", "w", encoding="utf-8") as fd:
  # for a in ms.aliases:
      # fd.write(f"{a.name}\n")
#
# with open("x86-aliases-names", "w", encoding="utf-8") as fd:
  # for m in ms.aliases:
    # fd.write(f"{m.name},{m.alias}\n")

with open("zydis-mnemonics-names", "r") as fd:
  zydis: list[str] = []
  for name in fd:
    zydis.append(name.strip())
