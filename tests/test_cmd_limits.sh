#!/bin/bash
# SPDX-License-Identifier: Apache-2.0

source "$(dirname "$0")/cmd_test_common.sh" || exit

SEQUENCE="${TESTDATA_DIR}/colors-animated-8bpc.avif"
PROGRESSIVE="${TESTDATA_DIR}/draw_points_idat_progressive.avif"

# Verify the reason for rejection as well as the exit status.
expect_failure() {
  local expected="$1"
  shift
  local output
  if output=$("${AVIFDEC}" --info "$@" 2>&1); then
    echo "Expected avifdec to reject $*"
    exit 1
  fi
  grep -F "${expected}" <<< "${output}"
}

# The limit applies to all five frames, even when selecting the first.
expect_failure "imageCountLimit" --count-limit 4 --index 0 "${SEQUENCE}"
"${AVIFDEC}" --info --count-limit 5 "${SEQUENCE}"
"${AVIFDEC}" --info --count-limit 0 "${SEQUENCE}"

# Count both layers only when progressive decoding is enabled.
"${AVIFDEC}" --info --count-limit 1 "${PROGRESSIVE}"
expect_failure "imageCountLimit" --progressive --count-limit 1 "${PROGRESSIVE}"
"${AVIFDEC}" --info --progressive --count-limit 2 "${PROGRESSIVE}"

# Never interpret an invalid limit as zero (unlimited) or just its numeric prefix.
for option in --size-limit --dimension-limit --count-limit; do
  for value in "" abc 0x10 1x 4294967296; do
    expect_failure "ERROR: invalid image" "${option}" "${value}" "${SEQUENCE}"
  done
done
"${AVIFDEC}" --info --size-limit 0 --dimension-limit 0 --count-limit 4294967295 "${SEQUENCE}"
