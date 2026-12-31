# Release artifact verification

On macOS, check the signatures of the tools in a release ZIP with Python 3
and the macOS command-line developer tools:

```sh
python3 .github/scripts/verify-macos-release.py build/macOS-artifacts.zip "$DEVELOPER_ID_TEAM"
```

Set `DEVELOPER_ID_TEAM` to the expected Apple Developer ID team identifier from the release
configuration. The check verifies the signature, signing team, hardened runtime, and timestamp
for every architecture of `avifenc`, `avifdec`, and `avifgainmaputil`. The command does not
run the binaries.

Run this on the final signed ZIP. Confirm Apple's notarization result for that same ZIP
before attesting and publishing it. The signature check does not contact the notary service.
