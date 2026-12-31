#!/bin/bash
# The Mac program: see build.sh
set -e
cd "$(dirname "$0")/.."; O=out-mac; V=1.0; mkdir -p $O; FW=${SDL2_FRAMEWORK:?set SDL2_FRAMEWORK to the folder that has SDL2.framework}
find $O -name "*.o" -size 0 -delete; MF=$O/Makefile; : > $MF; exes=
one() {   # arch, compiler
  local A=$1 CC=$2 D=$O/$1 all= n d f o x; mkdir -p $D
  local F="-std=gnu99 -O3 -g0 -DNDEBUG -fno-common -fno-strict-aliasing -F$FW -I$FW/SDL2.framework/Headers"
  for n in 1 2; do
    d=../recomp; [ $n = 2 ] && d=../recomp2; mkdir -p $D/g$n
    for f in $(ls $d/src/*.c | grep -v selftest) $(ls -d $d/gen/*.c $d/gen_ocs/*.c $d/third_party/stb_vorbis.c 2>/dev/null); do
      o=$D/g$n/$(echo ${f#../} | tr / _ | sed 's/\.c$/.o/'); all="$all $o"
      case $f in */gen*/*) x="-w" ;; *third_party*) x="-w -DCOMBINED -include src/combined.h" ;;
        *) x="-Wall -Wno-unused -DCOMBINED -DCOMBINED_MAIN=ce${n}_main -include src/combined.h" ;; esac
      printf '%s: %s\n\t%s %s -DGAME=%s -include tools/apart.h %s -I%s/src -I%s/gen -MMD -c %s -o %s\n' $o $f "$CC" "$F" $n "$x" $d $d $f $o >> $MF
    done
  done
  for x in shell paths; do printf '%s/%s.o: src/%s.c src/combined.h src/art.h src/paths.h\n\t%s %s -Wall -c src/%s.c -o %s/%s.o\n' $D $x $x "$CC" "$F" $x $D $x >> $MF; done
  if [ "$(uname)" = Darwin ]; then ld="$CC -o \$@ \$^ -F$FW -framework SDL2 -Wl,-rpath,@executable_path/../Frameworks"
  else ld="$LLD -arch $A -platform_version macos 11.0 11.0 -o \$@ \$^ -F$FW -framework SDL2 $O/libSystem.tbd -rpath @executable_path/../Frameworks"; fi
  printf '%s/ChaosEngine: %s/shell.o %s/paths.o %s\n\t%s\n' $D $D $D "$all" "$ld" >> $MF
  printf -- '-include %s/g1/*.d %s/g2/*.d\n' $D $D >> $MF
  exes="$exes $D/ChaosEngine"
}
if [ "$(uname)" = Darwin ]; then
  one arm64 "clang -arch arm64 -mmacosx-version-min=11.0"; one x86_64 "clang -arch x86_64 -mmacosx-version-min=10.13"; LIPO=lipo
else
  LLD=$(ls /usr/bin/ld64.lld* | head -1)     # (reads zig's list of macOS' library once the newest architectures are taken out of it)
  sed -E 's/arm64e?\.x1-(macos|maccatalyst),? ?//g' $(python3 -c "import ziglang, os; print(os.path.dirname(ziglang.__file__))")/lib/libc/darwin/libSystem.tbd > $O/libSystem.tbd
  one arm64 "python3 -m ziglang cc -target aarch64-macos.11.0"; one x86_64 "python3 -m ziglang cc -target x86_64-macos.11.0"; LIPO=$(ls /usr/bin/llvm-lipo* | head -1); fi
printf 'everything: %s\n.DEFAULT_GOAL := everything\n' "$exes" >> $MF
make -f $MF -j${JOBS:-2}
APP=$O/ChaosEngine.app; C=$APP/Contents; rm -rf $APP; mkdir -p $C/MacOS $C/Resources $C/Frameworks
for x in $exes; do [ -s $x ]; done
$LIPO -create $exes -output $C/MacOS/ChaosEngine; chmod +x $C/MacOS/ChaosEngine
cp -a $FW/SDL2.framework $C/Frameworks/; rm -rf $C/Frameworks/SDL2.framework/Headers $C/Frameworks/SDL2.framework/Versions/A/Headers
cp art/ChaosEngine.icns $C/Resources/
cat > $C/Info.plist <<X
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>The Chaos Engine</string>
<key>CFBundleDisplayName</key><string>The Chaos Engine</string>
<key>CFBundleExecutable</key><string>ChaosEngine</string>
<key>CFBundleIdentifier</key><string>local.chaosengine.port</string>
<key>CFBundleIconFile</key><string>ChaosEngine</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$V</string>
<key>CFBundleVersion</key><string>$V</string>
<key>LSMinimumSystemVersion</key><string>11.0</string>
<key>LSApplicationCategoryType</key><string>public.app-category.games</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSPrincipalClass</key><string>NSApplication</string>
</dict></plist>
X
# Apple silicon only runs signed programs: a signature without an identity ("ad hoc")
if [ "$(uname)" = Darwin ]; then codesign --force --deep -s - $APP; else ${RCODESIGN:-rcodesign} sign $APP; fi
(cd $O; rm -f ChaosEngine-mac.zip; zip -qry ChaosEngine-mac.zip ChaosEngine.app); ls -la $O/ChaosEngine-mac.zip
