: # If you want to use a local build of SVT-AV1, you must clone the SVT-AV1 repo in this directory first,
: # then set CMake's AVIF_CODEC_SVT to LOCAL.
: # cmake must be in your PATH.

: # The odd choice of comment style in this file is to try to share this script between *nix and win32.

: # Switch to a sh-like command if not running in windows
: ; $SHELL svt.sh
: ; exit $?

: # If you're running this on Windows, be sure you've already run this (from your VC2019 install dir):
: #    "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat"

: # v4.2.0
git init -q SVT-AV1
git -C SVT-AV1 fetch --depth 1 https://gitlab.com/AOMediaCodec/SVT-AV1.git 9292ec8e32bce26f781f277ec8739b53426c4300
git -C SVT-AV1 checkout -q FETCH_HEAD
: # Tag the shallow SHA-1 checkout so SVT-AV1's build reports "v4.2.0" via `git describe`
: # as expected by avifenc's lossless version check.
git -C SVT-AV1 tag -f v4.2.0 HEAD

cd SVT-AV1
cd Build/windows

call build.bat release static no-apps
cd ../..
mkdir include\svt-av1
copy Source\API\*.h include\svt-av1

cd ..
