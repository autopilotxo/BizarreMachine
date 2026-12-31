#!/bin/bash
# Downloads what tools/release.sh needs into combined/downloads (about 700 MB) and writes downloads/env.sh, which release.sh reads.
# The programs of the system come from apt: see README.md in the repository's main folder.
set -e
cd "$(dirname "$0")/.."; mkdir -p downloads; cd downloads
SDL=2.30.10; SIGN=0.29.0; G=https://github.com
get() { [ -s "$1" ] || { echo "$1"; curl -fL --retry 3 -o "$1.part" "$2"; mv "$1.part" "$1"; }; }
get sdl-mingw.tar.gz $G/libsdl-org/SDL/releases/download/release-$SDL/SDL2-devel-$SDL-mingw.tar.gz
get sdl-source.tar.gz $G/libsdl-org/SDL/releases/download/release-$SDL/SDL2-$SDL.tar.gz
get sdl.dmg $G/libsdl-org/SDL/releases/download/release-$SDL/SDL2-$SDL.dmg
get rcodesign.tar.gz $G/indygreg/apple-platform-rs/releases/download/apple-codesign%2F$SIGN/apple-codesign-$SIGN-x86_64-unknown-linux-musl.tar.gz
[ -d mingw ] || { mkdir mingw; tar -xzf sdl-mingw.tar.gz -C mingw --strip-components=1; }
[ -d source ] || { mkdir source; tar -xzf sdl-source.tar.gz -C source --strip-components=1; }
[ -d mac ] || { 7z x -y -omac sdl.dmg > mac.log || true; [ -e mac/SDL2/SDL2.framework/Versions/A/SDL2 ]; }        # (7z complains about parts that aren't needed)
[ -d sign ] || { mkdir sign; tar -xzf rcodesign.tar.gz -C sign --strip-components=1; }
[ -d python ] || python3 -m venv python
./python/bin/pip -q install ziglang==0.17.1 pillow
mkdir -p wheels
wheel() { ./python/bin/pip -q download --no-deps --only-binary=:all: -d wheels --platform $1 $2; }
wheel win_amd64 ziglang==0.17.1; wheel manylinux_2_12_x86_64 ziglang==0.17.1               # the compiler that goes into each package
wheel macosx_12_0_arm64 ziglang==0.13.0; wheel macosx_12_0_x86_64 ziglang==0.13.0          # (newer ones don't run on macOS 11)
wheel manylinux_2_28_x86_64 pysdl2-dll==2.32.10                                            # SDL2 for Linux
cat > env.sh <<X
export DOWNLOADS="$PWD/wheels" SDL2_MINGW="$PWD/mingw/x86_64-w64-mingw32" SDL2_FRAMEWORK="$PWD/mac/SDL2" SDL2_SOURCE="$PWD/source"
export RCODESIGN="$PWD/sign/rcodesign" PATH="$PWD/python/bin:\$PATH"
X
echo "Ready: tools/release.sh all"
