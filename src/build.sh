#!/bin/sh
# Builds VI-NoMissionFail.asi with clang + lld-link (no Windows SDK or C runtime needed).
set -e
cd "$(dirname "$0")"
llvm-dlltool -m i386:x86-64 -d kernel32.def -l kernel32.lib
clang --target=x86_64-pc-windows-msvc -O2 -ffreestanding -fno-stack-protector -fno-builtin -mno-stack-arg-probe \
  -fms-extensions -Wall -Wextra -Wno-unused-parameter -c vi_no_mission_fail.c -o m.obj
lld-link /dll /nologo /entry:DllMain /nodefaultlib /subsystem:windows /machine:x64 /opt:ref /out:../VI-NoMissionFail.asi m.obj kernel32.lib
rm -f ../VI-NoMissionFail.lib m.obj kernel32.lib
echo built ../VI-NoMissionFail.asi
