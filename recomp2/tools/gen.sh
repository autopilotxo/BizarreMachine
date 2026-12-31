#!/bin/sh
# Both programs from the game files to gen/ and gen_ocs/ (in the recomp2 folder; needs Python 3 and capstone)
set -e
python3 tools/unpack_seven.py ../chaos2_aga/seven.bin build
python3 tools/unpack_seven.py ../chaos2_ocs/seven.bin build_ocs
[ "$1" = quick ] || python3 tools/disasm.py build/CHAOS2.bin build/CHAOS2.relocs.txt build/chaos2
[ "$1" = quick ] || CODE_END=30940 SEEDS=tools/seeds_ocs.txt python3 tools/disasm.py build_ocs/CHAOS2.bin build_ocs/CHAOS2.relocs.txt build_ocs/chaos2
python3 tools/align.py
mkdir -p gen gen_ocs
python3 tools/m68k2c.py build/CHAOS2.bin build/CHAOS2.relocs.txt build/chaos2.pkl tools/symbols.txt gen
PREFIX=o_ MAP=build_ocs/map.pkl python3 tools/m68k2c.py build_ocs/CHAOS2.bin build_ocs/CHAOS2.relocs.txt build_ocs/chaos2.pkl tools/symbols.txt gen_ocs
python3 tools/addrmap.py | grep '??' || true
