#!/usr/bin/env bash
# Runs the upstream Mach-O loader / Darwin / ObjC tests (tests/test_*) against the glibc build of the runtime.
# On an x86-64 host they run under qemu-aarch64; on the Odin itself they run natively (QEMU= to skip qemu).
# Needs the build directory (for the generated libcxx_bridge.cpp): run CMake first.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${BUILD:-$ROOT/build}"
WORK="${WORK:-$ROOT/build/linux_tests}"
RT="$ROOT/runtime"
T="$ROOT/tests"
if [ "$(uname -m)" = "aarch64" ]; then QEMU="${QEMU-}"; TARGET=""; else QEMU="${QEMU-qemu-aarch64 -L /}"; TARGET="--target=aarch64-linux-gnu"; fi
# Cross builds use the copied SDL2 config header; a native ARM64 build has the system's.
SDL_INC=()
[ -n "$TARGET" ] && SDL_INC=(-I"$ROOT/linux/cmake/sdl2-config-aarch64" -I/usr/include/SDL2)
CXX=(clang++ $TARGET -fuse-ld=lld -stdlib=libc++ -std=c++20 -O2 -march=armv8.2-a+lse+rcpc -DCYP_LINUX=1 -DNDEBUG
     -I"$RT" -I"$ROOT/linux" -I"$ROOT/linux/compat" "${SDL_INC[@]}" -w)
LINK=(-nostdlib++ --unwindlib=none -Wl,-Bstatic -lc++ -lc++abi -lunwind -Wl,-Bdynamic -ldl -lpthread -lm)
SDL_LIB="$(ls /usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0 2>/dev/null || echo -lSDL2-2.0)"
MACHO=(clang --target=arm64-apple-macos15 -O2 -fPIC -ffreestanding)
LD64=(ld64.lld -arch arm64 -platform_version macos 15.0 15.0)
command -v ld64.lld >/dev/null || LD64=(ld64.lld-18 -arch arm64 -platform_version macos 15.0 15.0)

rm -rf "$WORK"; mkdir -p "$WORK"
LOADER=("$RT/core/logger.cpp" "$RT/loader/macho_parser.cpp" "$RT/loader/symbol_resolver.cpp" "$RT/loader/tls_manager.cpp"
        "$RT/loader/macho_mapper.cpp" "$RT/loader/macho_unwind.cpp" "$RT/loader/dyld_compat.cpp")
DARWIN=("$RT/core/device_info.cpp" "$RT/darwin/darwin_errno_fs.cpp" "$RT/darwin/darwin_memory.cpp" "$RT/darwin/darwin_threads.cpp"
        "$RT/darwin/darwin_dispatch.cpp" "$RT/darwin/darwin_sysctl_env.cpp" "$RT/darwin/darwin_crt.cpp"
        "$RT/darwin/darwin_signals.cpp" "$RT/darwin/darwin_sync.cpp" "$BUILD/gen/libcxx_bridge.cpp"
        "$RT/objc/objc_runtime.cpp" "$RT/frameworks/frameworks_core.cpp" "$RT/audio/audio_shim.cpp"
        "$ROOT/linux/platform/aaudio_sdl.cpp")
status=0

echo "== loader test"
"${MACHO[@]}" -c "$T/test_loader/guest_dep.c" -o "$WORK/guest_dep.o"
"${LD64[@]}" -dylib -install_name @rpath/libguest_dep.dylib -undefined dynamic_lookup -o "$WORK/libguest_dep.dylib" "$WORK/guest_dep.o"
"${MACHO[@]}" -c "$T/test_loader/guest_main.c" -o "$WORK/guest_main.o"
"${LD64[@]}" -e _main -rpath @executable_path/../Frameworks -undefined dynamic_lookup -o "$WORK/guest_main" "$WORK/guest_main.o" "$WORK/libguest_dep.dylib"
mkdir -p "$WORK/loader/MacOS" "$WORK/loader/Frameworks"
cp "$WORK/guest_main" "$WORK/loader/MacOS/"; cp "$WORK/libguest_dep.dylib" "$WORK/loader/Frameworks/"
"${CXX[@]}" "$T/test_loader/loader_device_test.cpp" "${LOADER[@]}" "${LINK[@]}" -o "$WORK/loader_test"
$QEMU "$WORK/loader_test" "$WORK/loader/MacOS/guest_main" || status=1

echo "== darwin test"
"${MACHO[@]}" -fblocks -c "$T/test_darwin/darwin_guest.c" -o "$WORK/darwin_guest.o"
"${LD64[@]}" -e _main -undefined dynamic_lookup -o "$WORK/darwin_guest" "$WORK/darwin_guest.o"
"${CXX[@]}" "$T/test_darwin/darwin_device_test.cpp" "${LOADER[@]}" "${DARWIN[@]}" "$SDL_LIB" "${LINK[@]}" -o "$WORK/darwin_test"
$QEMU "$WORK/darwin_test" "$WORK/darwin_guest" || status=1

echo "== objc test"
# The guest expects the 8 cores of the phone the test was written on; any count is fine here.
sed 's/if (ncpu != 8) return -5;/if (ncpu < 1) return -5;/' "$T/test_objc/objc_guest.c" > "$WORK/objc_guest.c"
"${MACHO[@]}" -c "$WORK/objc_guest.c" -o "$WORK/objc_guest.o"
"${LD64[@]}" -e _main -undefined dynamic_lookup -o "$WORK/objc_guest" "$WORK/objc_guest.o"
"${CXX[@]}" "$T/test_objc/objc_device_test.cpp" "${LOADER[@]}" "${DARWIN[@]}" "$SDL_LIB" "${LINK[@]}" -o "$WORK/objc_test"
$QEMU "$WORK/objc_test" "$WORK/objc_guest" || status=1

exit $status
