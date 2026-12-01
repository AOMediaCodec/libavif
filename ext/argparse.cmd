: # Script to get a local copy of argparse (https://github.com/p-ranav/argparse)
: # needed by some of the command line tools in the apps/ directory e.g. avifgainmaputil.

: # The odd choice of comment style in this file is to try to share this script between *nix and win32.

: # argparse is a header-only library released under the MIT License.

: # v3.2
git init -q argparse
git -C argparse fetch --depth 1 https://github.com/p-ranav/argparse.git 3eda91b2e1ce7d569f84ba295507c4cd8fd96910
git -C argparse checkout -q FETCH_HEAD
