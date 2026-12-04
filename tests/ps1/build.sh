#!/bin/sh
# Compila un programa de prueba de PS1: build.sh <salida> <fuentes...>
set -e
SDK=$(dirname "$0")/sdk
CF="-Wno-unused-command-line-argument -target mipsel-none-elf -march=mips1 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -O2 -ffreestanding -fno-builtin -mno-check-zero-division"
out=$1; shift
objs=""
for s in $SDK/crt0.s $SDK/bios.s "$@"; do
  o=/tmp/ps1_$(basename $s).o
  clang $CF -c $s -o $o 2>&1 | grep -v -e experimental -e "division by zero" -e "^\s" -e "\^" || true
  objs="$objs $o"
done
ld.lld -m elf32ltsmip -T $SDK/ps1.ld -o $out.elf $objs
python3 $SDK/mkexe.py $out.elf $out.exe
