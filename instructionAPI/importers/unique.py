import sys

if len(sys.argv) != 2:
  print(f"Usage: {sys.argv[0]} file")
  exit(-1)

seen: set[str] = set()

print("Duplicates: ")
with open(sys.argv[1], "r", encoding="utf-8") as fd:
  for name in fd:
    name = name.strip()
    if name in seen:
      print(name)
    seen.add(name)
