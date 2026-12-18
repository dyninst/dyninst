#!/usr/bin/env bash

set -e

declare arch=$1

if [[ -z "$arch" ]]; then
  echo "Usage: $0 arch"
  exit -1
fi

declare dyn_dir="/home/tim/paradyn/dyninst "

decode_dir="/home/tim/workspace/capstone-engine/capstone/build/install"
if [[ "$arch" = "x86" ]]; then
  decode_dir="/home/tim/workspace/zydis/build/install"
fi

opts="--dyninst-dir $dyn_dir "
opts+="--decoder-dir $decode_dir "
opts+="--arch $arch "

python3 import_mnemonics.py $opts
