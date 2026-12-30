#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C LANG=C
if test "$#" -ne 2; then
    printf 'usage: bash %s GCC BINUTILS_TARGET_PREFIX\n' "$0" >&2
    exit 2
fi
cc=$1
tools=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cd "$scratch"
test "$("$cc" -dumpmachine)" = arm-linux-gnueabi
"$cc" --version
cat > smoke.c <<'C'
int integer(int x) { return x + 1; }
long long wide(long long x, long long y) { return x * y + (x >> 33); }
double floating(double x) { return x * 1.25 + 0.5; }
extern int callee(int);
int branch(int x) { return x < 0 ? callee(-x) : callee(x + 3); }
C
"$cc" -O1 -fno-omit-frame-pointer -marm -march=armv7-a -mfloat-abi=soft \
    -fno-common -ffunction-sections -c smoke.c -o smoke.o
case "$("${tools}objdump" -f smoke.o)" in
    *elf32-littlearm*architecture:\ arm*) ;;
    *) printf 'compiler did not emit little-endian ARM ELF\n' >&2; exit 1 ;;
esac
"${tools}ld" -r smoke.o -o linked.o
"${tools}objcopy" -O binary -j .text.integer smoke.o integer.bin
test -s integer.bin
"${tools}readelf" -h -A linked.o
"${tools}objdump" -dr linked.o
