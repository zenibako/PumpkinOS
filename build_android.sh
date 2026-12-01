#!/bin/sh
# Builds the PumpkinOS Android app (arm64). See "Building for Android" in README.md.
#
#   ./build_android.sh            build android/app/build/outputs/apk/debug/app-debug.apk
#   ./build_android.sh install    build, then adb install it on the connected device
#   ./build_android.sh clean      remove the Android build output
#
# Needs the Android SDK with an NDK (Android Studio > SDK Manager > SDK Tools
# > NDK), Java 17 or newer, make and curl.
#
# Environment:
#   ANDROID_HOME      Android SDK (default: ~/Library/Android/sdk or ~/Android/Sdk)
#   ANDROID_NDK_HOME  NDK (default: newest one under $ANDROID_HOME/ndk)
#   JAVA_HOME         JDK (default: the one bundled with Android Studio, if found)
#   SDL2_VERSION      SDL2 release to build against (default: 2.32.10)
#   UNICORN_VERSION   Unicorn release for the fast ARM emulator (default: 2.1.4)
#   NO_UNICORN        set to 1 to leave Unicorn out (ARM apps then use the
#                     slower built-in emulator)
#
# The PumpkinOS objects are cross-compiled into the same source tree as a
# desktop build, so switching between this and build_mac.sh cleans first.
set -e
cd "$(dirname "$0")"
ROOT="$PWD"

SDL2_VERSION=${SDL2_VERSION:-2.32.10}
ABI=arm64-v8a
API=26
DEPS="$ROOT/deps"
SDL2="$DEPS/SDL2-$SDL2_VERSION"
UNICORN_VERSION=${UNICORN_VERSION:-2.1.4}
UNICORN_SRC="$DEPS/unicorn-$UNICORN_VERSION"
UNICORN_BUILD="$UNICORN_SRC/build-android-$ABI"
APP="$ROOT/android/app/src/main"
MARK="$ROOT/bin/.platform"

die() { echo "$*" >&2; exit 1; }

# clean needs none of the tools below (build_mac.sh runs it before a desktop
# build). The NDK path only has to be set for make, and UNICORN brings in
# UnicornArm's objects. If make fails, set -e stops here and the marker stays.
if [ "$1" = "clean" ]; then
  make -C src OSNAME=Android MACHINE=aarch64 BITS=64 NDK=none \
    SDL2="$SDL2" SDL2_LIB="$SDL2/libs/$ABI" UNICORN="$UNICORN_SRC" clean
  rm -rf "$SDL2/libs" "$SDL2/obj" "$APP/jniLibs" "$APP/assets" "$APP/java/org/libsdl" "$ROOT/android/app/build" "$MARK"
  exit 0
fi

# ---- tools ---------------------------------------------------------------

if [ -z "$ANDROID_HOME" ]; then
  for d in "$HOME/Library/Android/sdk" "$HOME/Android/Sdk"; do
    [ -d "$d" ] && ANDROID_HOME="$d" && break
  done
fi
[ -d "$ANDROID_HOME" ] || die "Android SDK not found: set ANDROID_HOME"

if [ -z "$ANDROID_NDK_HOME" ]; then
  ANDROID_NDK_HOME=$(ls -d "$ANDROID_HOME"/ndk/* 2>/dev/null | sort -V | tail -1)
fi
[ -x "$ANDROID_NDK_HOME/ndk-build" ] || die "Android NDK not found: install it with the SDK Manager or set ANDROID_NDK_HOME"

case "$(uname -s)" in
  Darwin) HOST=darwin-x86_64 ;;   # also the host tag on Apple silicon
  Linux)  HOST=linux-x86_64 ;;
  *) die "unsupported host $(uname -s)" ;;
esac
TOOLCHAIN="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/$HOST"
[ -x "$TOOLCHAIN/bin/clang" ] || die "NDK toolchain not found at $TOOLCHAIN"

if [ -z "$JAVA_HOME" ]; then
  for d in "/Applications/Android Studio.app/Contents/jbr/Contents/Home" "/opt/android-studio/jbr"; do
    [ -d "$d" ] && JAVA_HOME="$d" && break
  done
fi
[ -n "$JAVA_HOME" ] && export JAVA_HOME

MAKEVARS="OSNAME=Android MACHINE=aarch64 BITS=64 NDK=$TOOLCHAIN SDL2=$SDL2 SDL2_LIB=$SDL2/libs/$ABI"

# ---- SDL2 ----------------------------------------------------------------

mkdir -p "$DEPS"
if [ ! -d "$SDL2" ]; then
  echo "Downloading SDL2 $SDL2_VERSION"
  curl -fL -o "$DEPS/SDL2-$SDL2_VERSION.tar.gz" \
    "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-$SDL2_VERSION.tar.gz"
  tar -xzf "$DEPS/SDL2-$SDL2_VERSION.tar.gz" -C "$DEPS"
fi

# liblsdl2.c includes <SDL2/SDL.h>, the source tree keeps the headers in include/
mkdir -p "$SDL2/android-include"
[ -e "$SDL2/android-include/SDL2" ] || ln -s ../include "$SDL2/android-include/SDL2"

if [ ! -f "$SDL2/libs/$ABI/libSDL2.so" ]; then
  echo "Building SDL2 $SDL2_VERSION for $ABI"
  "$ANDROID_NDK_HOME/ndk-build" -C "$SDL2" -j4 \
    NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=./Android.mk \
    APP_ABI=$ABI APP_PLATFORM=android-$API APP_STL=c++_static
fi

# ---- Unicorn (ARM emulator for Palm OS 5 ARM code) ----------------------

if [ "$NO_UNICORN" != "1" ]; then
  if [ ! -d "$UNICORN_SRC" ]; then
    echo "Downloading Unicorn $UNICORN_VERSION"
    curl -fL -o "$DEPS/unicorn-$UNICORN_VERSION.tar.gz" \
      "https://github.com/unicorn-engine/unicorn/archive/refs/tags/$UNICORN_VERSION.tar.gz"
    tar -xzf "$DEPS/unicorn-$UNICORN_VERSION.tar.gz" -C "$DEPS"
  fi
  if [ ! -f "$UNICORN_BUILD/libunicorn.a" ]; then
    CMAKE=$(command -v cmake || ls -d "$ANDROID_HOME"/cmake/*/bin/cmake 2>/dev/null | sort -V | tail -1)
    [ -x "$CMAKE" ] || die "cmake not found: install it (brew install cmake, or the SDK Manager's CMake), or set NO_UNICORN=1"
    echo "Building Unicorn $UNICORN_VERSION (ARM only) for $ABI"
    "$CMAKE" -S "$UNICORN_SRC" -B "$UNICORN_BUILD" -G "Unix Makefiles" \
      -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
      -DANDROID_ABI=$ABI -DANDROID_PLATFORM=android-$API \
      -DCMAKE_BUILD_TYPE=Release -DUNICORN_ARCH=arm \
      -DUNICORN_BUILD_TESTS=OFF -DUNICORN_INSTALL=OFF
    "$CMAKE" --build "$UNICORN_BUILD" -j4
  fi
  # the Android library is passed by path: $UNICORN/build is the desktop
  # build's (build_mac.sh), and an old link here to the Android one goes
  if [ -L "$UNICORN_SRC/build" ] && [ "$(readlink "$UNICORN_SRC/build")" = "$UNICORN_BUILD" ]; then
    rm "$UNICORN_SRC/build"
  fi
  MAKEVARS="$MAKEVARS UNICORN=$UNICORN_SRC UNICORN_LIB=$UNICORN_BUILD/libunicorn.a"
fi

# ---- PumpkinOS -----------------------------------------------------------

# no marker but libraries in bin: those come from a desktop build
if [ ! -f "$MARK" ] && ls bin/*.so >/dev/null 2>&1; then
  echo "Cleaning the previous desktop build"
  make -C src clean || true
fi

echo "Building PumpkinOS for Android ($ABI)"
# marker first, so that a failed build is still cleaned before a desktop one
mkdir -p bin && echo android > "$MARK"
make -C src $MAKEVARS

# ---- Android project -----------------------------------------------------

echo "Staging native libraries and files"
rm -rf "$APP/jniLibs" "$APP/assets"
mkdir -p "$APP/jniLibs/$ABI" "$APP/assets/pumpkin/script" "$APP/assets/pumpkin/vfs"
cp "$SDL2/libs/$ABI/libSDL2.so" "$APP/jniLibs/$ABI/"
for lib in libpit libscriptlua libpumpkin libos liblsdl2 libmain; do
  cp "bin/$lib.so" "$APP/jniLibs/$ABI/"
done
cp script/pumpkin_android.lua "$APP/assets/pumpkin/script/"
cp -R vfs/app_install "$APP/assets/pumpkin/vfs/"
cp -R vfs/app_card "$APP/assets/pumpkin/vfs/"
# leave out anything a desktop run installed on the card
rm -rf "$APP/assets/pumpkin/vfs/app_card/PALM/Programs"

# SDL2's Java side must match the native library
rm -rf "$APP/java/org/libsdl"
mkdir -p "$APP/java/org/libsdl"
cp -R "$SDL2/android-project/app/src/main/java/org/libsdl/app" "$APP/java/org/libsdl/"

echo "sdk.dir=$ANDROID_HOME" > android/local.properties

echo "Building the APK"
(cd android && ./gradlew --no-daemon -q assembleDebug)
APK="$ROOT/android/app/build/outputs/apk/debug/app-debug.apk"
echo "Built $APK"

if [ "$1" = "install" ]; then
  ADB="$ANDROID_HOME/platform-tools/adb"
  [ -x "$ADB" ] || ADB=adb
  "$ADB" install -r "$APK"
fi
