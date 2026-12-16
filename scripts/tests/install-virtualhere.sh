#!/usr/bin/env bash
# Hardware- and network-free check of the VirtualHere checksum gate.
set -euo pipefail
source "$(dirname "$0")/../install-virtualhere"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
printf 'test binary\n' > "$work/vhusbdx86_64"
good="$(sha1sum "$work/vhusbdx86_64" | awk '{print $1}')"
other=6ccf4b19ae993f4dcb231f9a5ba1556256ed12f9

expect_ok()   { ( verify_checksum "$work/vhusbdx86_64" "$1" vhusbdx86_64 ) >/dev/null 2>&1 || { echo "FAIL: rejected $2" >&2; exit 1; }; }
expect_fail() { if ( verify_checksum "$work/vhusbdx86_64" "$1" vhusbdx86_64 ) >/dev/null 2>&1; then echo "FAIL: accepted $2" >&2; exit 1; fi; }

printf '%s  vhusbdx86_64al\n%s  vhusbdx86_64\n%s  vhusbdarm\n' "$other" "$good" "$other" > "$work/ok"
expect_ok "$work/ok" "matching entry among similar names"
printf '%s  vhusbdx86_64\n' "${good^^}" > "$work/upper"
expect_ok "$work/upper" "uppercase hex"
printf '%s  vhusbdx86_64\n' "$other" > "$work/bad"
expect_fail "$work/bad" "wrong checksum"
printf '%s  vhusbdx86_64al\n' "$good" > "$work/missing"
expect_fail "$work/missing" "no exact entry"
printf '%s  vhusbdx86_64\n%s  vhusbdx86_64\n' "$good" "$good" > "$work/dup"
expect_fail "$work/dup" "duplicate entries"
printf 'zz  vhusbdx86_64\n' > "$work/junk"
expect_fail "$work/junk" "malformed entry"
: > "$work/empty"
expect_fail "$work/empty" "empty SHA1SUM"
echo 'install-virtualhere checksum gate passed'
