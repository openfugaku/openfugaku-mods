#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C LANG=C
script_dir=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$script_dir/../../.." && pwd)
component=${1:-4.6.4}
if test "$#" -gt 1; then
    printf 'usage: bash %s [all|binutils|4.6.4|4.6.3|4.5.4|4.4.7|4.7.4]\n' "$0" >&2
    exit 2
fi
case "$component" in
    all|binutils) attribute=$component ;;
    4.6.4|4.6.3|4.5.4|4.4.7|4.7.4) attribute=toolchain-${component//./_} ;;
    *) printf 'unsupported toolchain component: %s\n' "$component" >&2; exit 2 ;;
esac
case "$(uname -s):$(uname -m)" in
    Linux:x86_64|Linux:aarch64) ;;
    *) printf 'this pinned recipe supports x86_64 and aarch64 Linux hosts\n' >&2; exit 2 ;;
esac
prefix=${X70_NATIVE_TOOLCHAIN:-"$repo/.tools/camera-native-toolchain-linux"}
if test -e "$prefix" || test -L "$prefix"; then
    printf 'toolchain prefix already exists: %s\nSet X70_NATIVE_TOOLCHAIN to a fresh prefix.\n' "$prefix" >&2
    exit 2
fi
mkdir -p "$(dirname "$prefix")"
prefix=$(cd "$(dirname "$prefix")" && pwd)/$(basename "$prefix")
nix --extra-experimental-features 'nix-command flakes' build \
    --file "$script_dir/default.nix" "$attribute" --out-link "$prefix" --print-build-logs \
    --max-jobs 1 --cores "${X70_TOOLCHAIN_JOBS:-6}"
python3 "$script_dir/../../../toolchains/arm_runtime.py"
printf 'Toolchain: %s\nexport X70_NATIVE_TOOLCHAIN=%q\nexport PATH=%q/bin:$PATH\n' \
    "$prefix" "$prefix" "$prefix"
