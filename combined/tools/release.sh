#!/bin/bash
# The packages for other people: no game code or data in them (tools/check_release.py makes sure).
#   tools/release.sh windows | linux | mac-arm | mac-intel | all        -> release/BizarreMachine-vVERSION-SYSTEM_PROCESSOR.zip or .tar.xz
# Runs on Linux (also WSL). tools/get_tools.sh downloads what it needs; the main README.md says what to install before that.
# Everything is put together in a new folder under release/work each time; old ones can be deleted by hand.
set -e
cd "$(dirname "$0")/.."; [ -n "$DOWNLOADS" ] || [ ! -f downloads/env.sh ] || . downloads/env.sh
V=1.0; TAG=v100; D=${DOWNLOADS:?}; R=release; W=$R/work; mkdir -p $W
if [ "$1" = all ]; then for x in windows linux mac-arm mac-intel; do "$0" $x; done; exit; fi
T=$1; CS=third_party/capstone; O=$W/obj-$T; mkdir -p $O; N=$(mktemp -d "$W/$T.XXXX"); P="$N/Chaos Engine"; mkdir "$P"
MAIN="src/shell.c src/paths.c src/ui.c src/build.c translate/translate.c ../recomp/src/rnc.c $(ls $CS/*.c $CS/arch/M68K/*.c)"
SETUP="setup/setup.c setup/extract.c setup/dialog.c src/paths.c src/ui.c ../recomp/src/rnc.c ../recomp/src/lzhuf.c $(ls third_party/ogg/src/*.c third_party/vorbis/lib/*.c)"
F="-O2 -DNDEBUG -DGAME_LIBS -D_FILE_OFFSET_BITS=64 -DCAPSTONE_HAS_M68K -DCAPSTONE_USE_SYS_DYN_MEM -Isrc -Isetup -Itranslate -I../recomp/src -I$CS/include -Ithird_party/ogg/include -Ithird_party/vorbis/include -Ithird_party/vorbis/lib -w"
objects() {  # name, compiler and flags, files...: compiles what is new, sets OBJ
  local n=$1 cc=$2 f o; shift 2; mkdir -p $O/$n
  for f in "$@"; do o=$O/$n/$(echo ${f#../} | tr / _ | sed 's/\.c$/.o/'); [ $o -nt $f ] && [ $o -nt src/combined.h ] && [ $o -nt src/ui.h ] || echo "$cc $F -c $f -o $o"; done | xargs -r -P ${JOBS:-2} -I{} sh -c '{} || exit 255'
  OBJ=; for f in "$@"; do OBJ="$OBJ $O/$n/$(echo ${f#../} | tr / _ | sed 's/\.c$/.o/')"; done; }

case $T in
windows)
  CC="x86_64-w64-mingw32-gcc -std=gnu99 -I$SDL2_MINGW/include/SDL2"
  exe() {  # exe name, title, icon, objects
    python3 -c "from PIL import Image; Image.open('$3').save('$O/$1.ico', sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])"
    sed "s#@ICON@#$O/$1.ico#; s#@MANIFEST@#setup/windows.manifest#; s#@NAME@#$2#g; s#@EXE@#$1.exe#" setup/windows.rc.in > $O/$1.rc; x86_64-w64-mingw32-windres $O/$1.rc $O/$1.res.o
    x86_64-w64-mingw32-gcc -s -o "$P/$1.exe" $4 $O/$1.res.o -L$SDL2_MINGW/lib -lmingw32 -lSDL2main -lSDL2 -lole32 -luuid -mwindows -static-libgcc; }
  objects main "$CC" $MAIN; exe ChaosEngine "The Chaos Engine" art/game-icon.png "$OBJ"
  objects setup "$CC" $SETUP; exe ChaosEngineSetup "Chaos Engine Setup" art/setup-icon.png "$OBJ"
  mkdir -p "$P/engine/sdl"; cp $SDL2_MINGW/bin/SDL2.dll "$P/"; cp $SDL2_MINGW/lib/libSDL2.dll.a "$P/engine/sdl/"; SDLH=$SDL2_MINGW/include/SDL2; ZW=win_amd64; KEEP="any-windows-any"; LIBC="mingw" ;;
linux)
  mkdir -p "$P/lib" $O/sdl; unzip -qoj $D/pysdl2_dll-*manylinux_2_28_x86_64.whl 'sdl2dll/dll/libSDL2-2.0.so' -d $O/sdl; cp $O/sdl/libSDL2-2.0.so $O/sdl/libSDL2-2.0.so.0; cp $O/sdl/libSDL2-2.0.so "$P/lib/libSDL2-2.0.so.0"
  SDLH=${SDL2_SOURCE:?the unpacked SDL2 source}/include; Z="python3 -m ziglang cc -target x86_64-linux-gnu.2.28 -mcpu=baseline"; CC="$Z -std=gnu99 -I$SDLH"
  link() { $Z -s -o "$P/$1" $2 $O/sdl/libSDL2-2.0.so.0 -lm -lpthread '-Wl,-rpath,$ORIGIN/lib'; }
  objects main "$CC" $MAIN; link ChaosEngine "$OBJ"; objects setup "$CC" $SETUP; link ChaosEngineSetup "$OBJ"
  ZW=manylinux; KEEP="generic-glibc|any-linux-any|x86-linux-any|x86_64-linux-any|x86_64-linux-gnu|x86-linux-gnu"; LIBC="glibc" ;;
mac-*)
  A=$P; FW=$SDL2_FRAMEWORK; O=$W/obj-mac; mkdir -p $O; LLD=$(ls /usr/bin/ld64.lld* | head -1)
  sed -E 's/arm64e?\.x1-(macos|maccatalyst),? ?//g' $(python3 -c "import ziglang, os; print(os.path.dirname(ziglang.__file__))")/lib/libc/darwin/libSystem.tbd > $O/libSystem.tbd
  for a in arm64:aarch64 x86_64:x86_64; do
    CC="python3 -m ziglang cc -target ${a#*:}-macos.11.0 -std=gnu99 -F$FW -I$FW/SDL2.framework/Headers"
    l() { $LLD -arch ${a%:*} -platform_version macos 11.0 11.0 -o $O/$1-${a%:*} $2 -F$FW -framework SDL2 $O/libSystem.tbd -rpath @executable_path/../Frameworks; }
    objects main-${a%:*} "$CC" $MAIN; l ChaosEngine "$OBJ"; objects setup-${a%:*} "$CC" $SETUP; l ChaosEngineSetup "$OBJ"
  done
  app() {  # name, title, icon
    local C="$A/$1.app/Contents"; mkdir -p "$C/MacOS" "$C/Resources" "$C/Frameworks/SDL2.framework/Versions/A/Resources"; $(ls /usr/bin/llvm-lipo* | head -1) -create $O/$1-arm64 $O/$1-x86_64 -output "$C/MacOS/$1"; chmod +x "$C/MacOS/$1"
    local S=$FW/SDL2.framework/Versions/A X="$C/Frameworks/SDL2.framework"; cp $S/SDL2 "$X/Versions/A/"; cp $S/Resources/Info.plist $S/Resources/default.metallib $S/Resources/License.txt "$X/Versions/A/Resources/"
    ln -s A "$X/Versions/Current"; ln -s Versions/Current/SDL2 "$X/SDL2"; ln -s Versions/Current/Resources "$X/Resources"
    python3 -c "from PIL import Image; im=Image.open('$3').convert('RGBA'); im.resize((1024,1024), Image.NEAREST).save('$C/Resources/icon.icns')"
    cat > "$C/Info.plist" <<X
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>$2</string><key>CFBundleDisplayName</key><string>$2</string>
<key>CFBundleExecutable</key><string>$1</string><key>CFBundleIdentifier</key><string>local.chaosengine.$1</string>
<key>CFBundleIconFile</key><string>icon</string><key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$V</string><key>CFBundleVersion</key><string>$V</string>
<key>LSMinimumSystemVersion</key><string>11.0</string><key>LSApplicationCategoryType</key><string>public.app-category.games</string>
<key>NSHighResolutionCapable</key><true/><key>NSPrincipalClass</key><string>NSApplication</string>
</dict></plist>
X
    ${RCODESIGN:-rcodesign} sign "$A/$1.app" > $O/sign-$1.log 2>&1; }
  app ChaosEngine "The Chaos Engine" art/game-icon.png; app ChaosEngineSetup "Chaos Engine Setup" art/setup-icon.png
  mkdir -p "$P/engine/sdl"; python3 tools/sdl_tbd.py $FW "$P/engine/sdl/SDL2.tbd"; SDLH=$FW/SDL2.framework/Versions/A/Headers
  KEEP="any-darwin-any|any-macos-any|aarch64-macos.*|x86_64-macos.*"; LIBC="darwin"; [ $T = mac-arm ] && ZW=macosx_12_0_arm64 || ZW=macosx_12_0_x86_64 ;;
*) echo "windows | linux | mac-arm | mac-intel | all"; exit 1 ;;
esac

# the engine folder: the port's code, what is known about the programs, SDL's headers and the compiler
E="$P/engine"; H=$PWD; mkdir -p "$E/maps" "$E/sdl/include" "$E/ce1/src" "$E/ce1/third_party" "$E/ce2/src" "$E/ce2/gen_ocs"
cp src/combined.h src/game_lib.c src/build.h "$E/"; cp translate/maps/*.map "$E/maps/"
for f in ../recomp/src/*.[ch]; do case $f in *selftest*) ;; *) cp $f "$E/ce1/src/";; esac; done; cp ../recomp/third_party/stb_vorbis.c "$E/ce1/third_party/"; cp ../recomp2/src/*.[ch] "$E/ce2/src/"; cp ../recomp2/gen_ocs/addrmap.h "$E/ce2/gen_ocs/"
(cd "$E/ce1/src"; ls *.c; echo ../third_party/stb_vorbis.c) > "$E/ce1/files.txt"; (cd "$E/ce2/src"; ls *.c) > "$E/ce2/files.txt"
cp $SDLH/*.h "$E/sdl/include/"; case $T in mac-*) mkdir -p "$E/sdl/include/SDL2"; cp $SDLH/*.h "$E/sdl/include/SDL2/";; esac
# the compiler, without the parts that are for other systems and languages
case $T in mac-*) ZV=0.13.0;; *) ZV=0.17.1;; esac    # for Macs the last one that runs on macOS 11; the other is tried on real PCs
WH=$(ls $D/ziglang-$ZV-*$ZW*.whl | head -1);
 ZT=$W/zig-$ZV-$ZW; if [ ! -d $ZT/ziglang ]; then
  mkdir -p $ZT; no=(ziglang/lib/libcxx/\* ziglang/lib/libcxxabi/\* ziglang/lib/libtsan/\* ziglang/lib/docs/\* ziglang/lib/init/\* ziglang/lib/lldb/\*)
  for x in $(unzip -Z1 $WH 'ziglang/lib/libc/include/*' | cut -d/ -f5 | sort -u | grep -vxE "$KEEP"); do no+=("ziglang/lib/libc/include/$x/*"); done
  for x in $(unzip -Z1 $WH 'ziglang/lib/libc/*' | cut -d/ -f4 | sort -u | grep -vxE "include|$LIBC"); do no+=("ziglang/lib/libc/$x/*"); done
  unzip -qo $WH -x "${no[@]}" -d $ZT; fi
mkdir -p "$E/zig"; cp -a $(ls -d $ZT/ziglang/zig $ZT/ziglang/zig.exe 2>/dev/null) $ZT/ziglang/lib "$E/zig/"; chmod +x "$E/zig/"zig*; cp third_party/ZIG-LICENSE.txt "$E/zig/LICENSE"
cp setup/README.txt "$P/README.txt"; [ $T != windows ] || sed -i 's/$/\r/' "$P/README.txt"
python3 tools/licences.py "$P/LICENCES.txt"; python3 tools/check_release.py "$P"
case $T in linux) python3 tools/check_cpu.py "$P/ChaosEngine" "$P/ChaosEngineSetup";; windows) python3 tools/check_cpu.py "$P/ChaosEngine.exe" "$P/ChaosEngineSetup.exe";; esac      # any 64-bit processor will do
case $T in windows) OUT=Windows_x64;; linux) OUT=Linux_x64;; mac-arm) OUT=macOS-AppleSilicon_arm64;; mac-intel) OUT=macOS-Intel_x64;; esac; OUT=BizarreMachine-$TAG-$OUT
case $T in linux) tar -C "$N" -cf - "Chaos Engine" | xz -T0 -6 > $R/$OUT.tar.xz;; *) (cd "$N"; zip -qry9 out.zip "Chaos Engine"; mv out.zip "$H/$R/$OUT.zip");; esac
echo "$N" > $W/last-$T; ls -la $R/$OUT.*
