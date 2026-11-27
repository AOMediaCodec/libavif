#!/bin/bash
#
# Local build of MP4Box (part of the gpac project) for tests.

set -e

# GPAC 2.4.0
git init -q gpac
git -C gpac fetch --depth 1 https://github.com/gpac/gpac.git 5d70253ac94e5840be7b86054131dd753af63cc7
git -C gpac checkout -q FETCH_HEAD

cd gpac

./configure --static-bin
make -j
# MP4Box is in ext/gpac/bin/gcc/MP4Box

cd ..
