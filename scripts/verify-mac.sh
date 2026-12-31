#!/bin/bash
# Check the shipped library directly, including its ad hoc signature.
set -euo pipefail
pkg="${1:-build-mac/damia.dapath.geode}"
unzip -tq "$pkg"
lib=$(mktemp)
trap 'rm -f "$lib"' EXIT
unzip -p "$pkg" damia.dapath.dylib > "$lib"
xcrun lipo "$lib" -verify_arch arm64
xcrun vtool -show-build "$lib"
otool -L "$lib"
codesign --verify --verbose "$lib"
shasum -a 256 "$pkg" "$lib"
