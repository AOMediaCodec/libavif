#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# add_cmd_test prepends the configuration and the build directory.
set -euo pipefail
input="$3"
dec="$4"
probe="$5"
tmp="$(mktemp -d "$PWD/avifdec-cli-XXXXXX")"
cleanup() {
  rm -f -- "$tmp"/{normal,restricted}.{png,jpg,y4m,txt} "$tmp"/{existing,link,blocked,failed}.png \
    "$tmp"/{error,invalid.avif,blocked.avif}
  rmdir -- "$tmp"
}
trap cleanup EXIT
cd "$tmp"
# Paths provided by CTest are absolute. Keep test output in a private directory.
trap 'cd - >/dev/null && cleanup' EXIT

reject() {
  local expected="$1" status=0
  shift
  "$dec" --landlock "$@" 2>error || status=$?
  [[ $status == 1 ]] && grep -Fq -- "$expected" error || { cat error >&2; exit 1; }
}

reject 'cannot be combined with --icc' --info --icc "$input" "$input"
reject 'requires a single output file' --index all "$input" blocked.png
reject 'expects a PNG' "$input" blocked.avif
[[ ! -e blocked.png && ! -e blocked.avif ]]

# Only the independent policy probe can mark the runtime unsupported.
if [[ "$probe" == unsupported ]]; then
  "$dec" -j 1 --info "$input" >normal.txt
  reject 'Landlock unavailable' --info "$input"
  reject 'Landlock unavailable' "$input" blocked.png
  [[ ! -e blocked.png ]]
  exit 0
fi
status=0
"$probe" || status=$?
if [[ $status == 77 ]]; then
  status=0
  "$dec" --landlock --info "$input" 2>error || status=$?
  [[ $status == 1 ]] && grep -q Landlock error || exit 1
  exit 77
fi
[[ $status == 0 ]]
"$dec" -j 1 --info "$input" >normal.txt
"$dec" -j 1 --landlock --info "$input" >restricted.txt
cmp normal.txt restricted.txt
for ext in png jpg y4m; do
  "$dec" -j 2 "$input" "normal.$ext"
  "$dec" -j 2 --landlock "$input" "restricted.$ext"
  [[ -s "normal.$ext" ]]
  cmp "normal.$ext" "restricted.$ext"
done

printf KEEP >existing.png
ln -s existing.png link.png
reject 'requires a new output file' "$input" existing.png
reject 'requires a new output file' "$input" link.png
[[ -L link.png && "$(readlink link.png)" == existing.png ]]
printf KEEP | cmp - existing.png
