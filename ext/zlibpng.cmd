: # If you want to use a local build of zlib/libpng, you must clone the repos in this directory first,
: # then set CMake's AVIF_ZLIBPNG=LOCAL.
: # The git tags below are known to work, and will occasionally be updated. Feel free to use a more recent commit.

: # The odd choice of comment style in this file is to try to share this script between *nix and win32.

: # zlib v1.3.2
git init -q zlib
git -C zlib fetch --depth 1 https://github.com/madler/zlib.git da607da739fa6047df13e66a2af6b8bec7c2a498
git -C zlib checkout -q FETCH_HEAD
cd zlib
git apply --ignore-whitespace ../zlib.patch
cd ..
: # libpng v1.6.58
git init -q libpng
git -C libpng fetch --depth 1 https://github.com/pnggroup/libpng.git 3061454d980de7d53608f594194cfac722721d2a
git -C libpng checkout -q FETCH_HEAD
