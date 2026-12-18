import sys

if len(sys.argv) != 3:
  print(f"Usage: {sys.argv[0]} dyninst_file external_file")
  exit(-1)

seen: set[str] = set()


def _read(file: str) -> set[str]:
  all: set[str] = set()
  with open(file, "r", encoding="utf-8") as fd:
    for name in fd:
      name = name.strip()
      if name in all:
        print(f"ERROR: duplicate mnemonic '{name}'")
      all.add(name)
  return all


dyninst = _read(sys.argv[1])
external = _read(sys.argv[2])

print("Only in Dyninst: ")

for m in sorted(dyninst-external):
  print(f"  {m}")
