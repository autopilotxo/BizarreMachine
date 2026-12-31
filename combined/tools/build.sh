#!/bin/bash
# The Chaos Engine 1 and 2 as one program. Needs ../recomp and ../recomp2 (with their gen folders) beside this folder.
#   tools/build.sh linux     -> out-linux/ChaosEngine       (gcc, binutils, SDL2 development files)
#   tools/build.sh mac       -> out-mac/ChaosEngine.app     (on a Mac: Xcode's command line tools; elsewhere: Python's ziglang, LLVM's
#                               lld and lipo, rcodesign. SDL2_FRAMEWORK = the folder with SDL2.framework, from SDL2's .dmg)
#   tools/build.sh windows   -> out-windows/ChaosEngine.exe (mingw-w64; SDL2_MINGW = the x86_64-w64-mingw32 folder of SDL2's mingw package)
set -e
[ "$1" = mac ] && exec "$(dirname "$0")/build_mac.sh"
cd "$(dirname "$0")/.."; T=${1:-linux}; O=out-$T; mkdir -p $O
if [ $T = windows ]; then
  P=x86_64-w64-mingw32-; SDLC="-I$SDL2_MINGW/include/SDL2"; EXE=ChaosEngine.exe
  NOPIE=-mcmodel=small      # no .refptr stubs: the linker would merge those of the two games by name
  SDLL="-L$SDL2_MINGW/lib -lmingw32 -lSDL2main -lSDL2 -mwindows -static-libgcc"
else P=; SDLC=$(sdl2-config --cflags); SDLL="$(sdl2-config --libs) -lm"; EXE=ChaosEngine; NOPIE="-fno-pie"; fi
CC=${P}gcc; F="-std=gnu99 -O3 -DNDEBUG -fno-common -fno-strict-aliasing $NOPIE $SDLC"
MF=$O/Makefile; : > $MF
all=
game() {   # number, source folder, source files...
  local n=$1 d=$2; shift 2; local objs=
  for f in "$@"; do
    local o=$O/g$n/$(echo ${f#../} | tr / _ | sed 's/\.c$/.o/'); objs="$objs $o"
    case $f in */gen*/*) x="-w -I$d/src -I$d/gen" ;; *third_party*) x="-w -DCOMBINED -DGAME=$n -include src/combined.h" ;;
      *) x="-Wall -Wextra -Wno-unused-parameter -DCOMBINED -DGAME=$n -DCOMBINED_MAIN=ce${n}_main -include src/combined.h -I$d/src -I$d/gen" ;; esac
    printf '%s: %s\n\t%s %s %s -MMD -c %s -o %s\n' $o $f "$CC" "$F" "$x" $f $o >> $MF
  done
  # marks before and after all of the game's variables, one object, everything else hidden
  mkdir -p $O/g$n
  echo "__attribute__((aligned(64))) char ce${n}_data_a[64] = {1}; __attribute__((aligned(64))) char ce${n}_bss_a[64];" > $O/g$n/a.c
  echo "__attribute__((aligned(64))) char ce${n}_data_z[64] = {1}; __attribute__((aligned(64))) char ce${n}_bss_z[64];" > $O/g$n/z.c
  printf '%s: %s\n\t%s %s -c %s/a.c -o %s/a.o\n\t%s %s -c %s/z.c -o %s/z.o\n\t%s -r -o %s/all.o %s/a.o %s %s/z.o\n\t%s %s --keep-global-symbol=ce%s_main --keep-global-symbol=ce%s_data_a --keep-global-symbol=ce%s_data_z --keep-global-symbol=ce%s_bss_a --keep-global-symbol=ce%s_bss_z %s/all.o %s\n' \
    $O/ce$n.o "$objs" "$CC" "$F" $O/g$n $O/g$n "$CC" "$F" $O/g$n $O/g$n "${P}ld" $O/g$n $O/g$n "$objs" $O/g$n \
    "${P}objcopy" "" $n $n $n $n $n $O/g$n $O/ce$n.o >> $MF
  all="$all $O/ce$n.o"
}
printf 'default: %s/%s\n' $O $EXE >> $MF
R=../recomp; game 1 $R $(ls $R/src/*.c | grep -v selftest) $(ls $R/gen/*.c) $R/third_party/stb_vorbis.c
R=../recomp2; game 2 $R $(ls $R/src/*.c) $(ls $R/gen/*.c $R/gen_ocs/*.c)
for x in shell paths; do printf '%s/%s.o: src/%s.c src/combined.h src/art.h src/paths.h\n\t%s %s -Wall -Wextra -c src/%s.c -o %s/%s.o\n' $O $x $x "$CC" "$F" $x $O $x >> $MF; done
printf '%s/%s: %s/shell.o %s/paths.o %s\n\t%s -s %s -o $@ %s/shell.o %s/paths.o %s %s\n' $O $EXE $O $O "$all" "$CC" "$([ $T = linux ] && echo -no-pie)" $O $O "$all" "$SDLL" >> $MF
printf -- '-include %s/g1/*.d %s/g2/*.d\n' $O $O >> $MF
make -f $MF -j${JOBS:-2}
if [ $T = linux ]; then                 # the names both games may use, for the Mac build (tools/apart.h)
  for n in 1 2; do nm -g --defined-only $(ls $O/g$n/*.o | grep -v -e /all.o -e /a.o -e /z.o) | awk 'NF == 3 { print $3 }' | grep -v '_main$' | LC_ALL=C sort -u |
    awk -v n=$n '{ print "#define " $1 " ce" n "_" $1 }' > $O/names_$n.h
    cmp -s $O/names_$n.h src/names_$n.h || cp $O/names_$n.h src/names_$n.h; done
fi
if ${P}objdump -h $O/ce1.o $O/ce2.o | grep -q LINK_ONCE; then echo "error: sections the linker would merge between the games"; rm $O/$EXE; exit 1; fi
