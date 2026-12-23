#!/bin/bash

# Tests build.sh's checks of the Android libraries (16 KB page alignment, missing or invalid
# files, incomplete SDK caches) with small ELF fixtures. Nothing is compiled.
#
# Requires: python3 and the Android NDK (ANDROID_NDK_ROOT or ANDROID_NDK_HOME), for its llvm-readelf.
#
# Usage: ./test_build.sh

set -u

RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m' # No Color

BUILD_SH="$(cd "$(dirname "$0")" && pwd)/build.sh"
NDK="${ANDROID_NDK_ROOT:-${ANDROID_NDK_HOME:-}}"
if ! ls "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-readelf >/dev/null 2>&1; then
    echo -e "${RED}ANDROID_NDK_ROOT or ANDROID_NDK_HOME must point to an Android NDK.${NC}"
    exit 1
fi

WORK_DIR=$(mktemp -d)
trap 'rm -rf "$WORK_DIR"' EXIT

passed=0
failed=0
SDK_LIB="livekit-sdk-android-arm64/lib"
BIN="addons/godot-livekit/bin"

# Writes an arm64 shared library that is only headers: one LOAD segment per alignment given.
elf() {
    python3 - "$@" <<'PY'
import struct, sys
path, aligns = sys.argv[1], [int(a, 0) for a in sys.argv[2:]]
header = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 3, 183, 1, 0, 64, 0, 0, 64, 56, len(aligns), 64, 0, 0)
# PT_LOAD, readable and executable, empty.
segments = b"".join(struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 0, 0, a) for a in aligns)
with open(path, "wb") as f:
    f.write(header + segments)
PY
}

# Starts each case in an empty project whose SDK is complete, and whose extension (which the stubbed
# scons "links") is aligned.
setup_case() {
    PROJECT="$WORK_DIR/project"
    rm -rf "$PROJECT"
    mkdir -p "$PROJECT/$SDK_LIB" "$PROJECT/livekit-sdk-android-arm64/java" \
        "$PROJECT/livekit-sdk-android-arm64/include/livekit" "$PROJECT/$BIN" "$PROJECT/patches"
    cd "$PROJECT" || exit 1
    export ANDROID_NDK_ROOT="$NDK"
    echo patch > patches/client-sdk-cpp-mobile.patch
    echo jar > livekit-sdk-android-arm64/java/libwebrtc.jar
    elf "$SDK_LIB/liblivekit.so" 0x4000 0x4000
    elf "$SDK_LIB/liblivekit_ffi.so" 0x4000 0x4000
    elf extension.so 0x4000 0x4000
    in_build_sh 'livekit_version_key > "$LIVEKIT_SDK_DIR/.version"' >/dev/null
}

# Runs a command with build.sh's functions and options (set -e), set up for Android arm64.
in_build_sh() {
    bash -c 'source "$1"
        setup_android arm64
        BUILD_TARGET=template_release
        scons() { [ ! -f extension.so ] || command cp extension.so "addons/godot-livekit/bin/libgodot-livekit.android.arm64.so"; }
        eval "$2"' bash "$BUILD_SH" "$1" 2>&1
}

report() {
    local name="$1" ok="$2" output="$3"
    if [ "$ok" = true ]; then
        passed=$((passed + 1))
        echo -e "${GREEN}ok${NC}   $name"
    else
        failed=$((failed + 1))
        echo -e "${RED}FAIL${NC} $name"
        echo "$output" | sed 's/^/       /'
    fi
}

# The build must succeed.
expect_build() {
    local output status=0
    output=$(in_build_sh build_main_project) || status=$?
    report "$1" "$([ $status -eq 0 ] && echo true)" "$output"
}

# The build must fail, and say why (a pattern that its output must match).
expect_build_failure() {
    local output status=0
    output=$(in_build_sh "${3:-build_main_project}") || status=$?
    report "$1" "$([ $status -ne 0 ] && echo "$output" | grep -Eq "$2" && echo true)" "$output"
}

expect_cache() {
    local output status=0 wanted="$2"
    output=$(in_build_sh 'if check_livekit_cache; then echo RESULT-hit; else echo RESULT-miss; fi') || status=$?
    report "$1" "$([ $status -eq 0 ] && echo "$output" | grep -q "RESULT-$wanted" && echo true)" "$output"
}

echo "Build:"

setup_case
expect_build "aligned libraries pass"

setup_case
elf "$SDK_LIB/liblivekit.so" 0x10000
expect_build "a larger alignment passes"

setup_case
rm extension.so
expect_build_failure "a missing extension fails" 'libgodot-livekit\.android\.arm64\.so.*(missing|not found)'

for lib in liblivekit.so liblivekit_ffi.so; do
    setup_case
    rm "$SDK_LIB/$lib"
    expect_build_failure "a missing $lib fails" "$lib.*(missing|not found)"

    setup_case
    mkdir -p "$BIN/android-arm64"
    elf "$BIN/android-arm64/$lib" 0x4000
    rm "$SDK_LIB/$lib"
    expect_build_failure "a stale $lib doesn't stand in for a missing one" "$lib.*(missing|not found)"
done

setup_case
rm "$SDK_LIB"/*.so
expect_build_failure "an SDK without libraries fails" '\.so'

setup_case
expect_build_failure "a failed copy fails" 'copy refused' \
    'cp() { case "$*" in *liblivekit*) echo "copy refused"; return 1 ;; *) command cp "$@" ;; esac; }; build_main_project'

for lib in extension.so "$SDK_LIB/liblivekit.so" "$SDK_LIB/liblivekit_ffi.so"; do
    name=$(basename "$lib")
    reported="${name/extension/libgodot-livekit.android.arm64}"

    setup_case
    elf "$lib" 0x1000
    expect_build_failure "a 4 KB $name fails" "$reported.*0x1000"

    setup_case
    elf "$lib" 0x4000 0x1000
    expect_build_failure "one 4 KB segment in $name fails" "$reported.*0x1000"

    setup_case
    elf "$lib"
    expect_build_failure "$name without LOAD segments fails" "$reported.*no LOAD segments"

    setup_case
    echo "not a library" > "$lib"
    expect_build_failure "an invalid $name fails" "$reported.*(llvm-readelf|no LOAD segments)"

    setup_case
    : > "$lib"
    expect_build_failure "an empty $name fails" "$reported.*(llvm-readelf|no LOAD segments)"
done

setup_case
mkdir -p ndk/toolchains/llvm/prebuilt/host/bin
# Prints an aligned segment before failing: its output must not count.
printf '#!/bin/sh\necho "  LOAD 0x0 0x0 0x0 0x0 0x0 R E 0x4000"\nexit 1\n' > ndk/toolchains/llvm/prebuilt/host/bin/llvm-readelf
chmod +x ndk/toolchains/llvm/prebuilt/host/bin/llvm-readelf
export ANDROID_NDK_ROOT="$PROJECT/ndk"
expect_build_failure "a failing llvm-readelf fails" "llvm-readelf"

rm ndk/toolchains/llvm/prebuilt/host/bin/llvm-readelf
expect_build_failure "an NDK without llvm-readelf fails" "llvm-readelf not found"

echo "SDK cache:"

setup_case
expect_cache "a complete SDK is used" hit

for file in lib/liblivekit.so lib/liblivekit_ffi.so java/libwebrtc.jar; do
    setup_case
    rm "livekit-sdk-android-arm64/$file"
    expect_cache "an SDK without $file is rebuilt" miss
done

setup_case
elf "$SDK_LIB/liblivekit_ffi.so" 0x4000 0x1000
expect_cache "an SDK with a 4 KB library is rebuilt" miss

setup_case
echo "not a library" > "$SDK_LIB/liblivekit.so"
expect_cache "an SDK with an invalid library is rebuilt" miss

setup_case
sed -i.bak 's/-16k//' livekit-sdk-android-arm64/.version
expect_cache "an SDK from before 16 KB alignment is rebuilt" miss

echo ""
if [ $failed -ne 0 ]; then
    echo -e "${RED}${failed} of $((passed + failed)) build checks failed.${NC}"
    exit 1
fi
echo -e "${GREEN}All ${passed} build checks passed!${NC}"
