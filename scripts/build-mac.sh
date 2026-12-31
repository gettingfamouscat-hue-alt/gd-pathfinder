#!/bin/bash
# Native Apple Silicon build for Geometry Dash 2.2091.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ "$(uname -s)" = Darwin && "$(uname -m)" = arm64 ]] || { echo "Run from an arm64 macOS shell"; exit 1; }

tools="$PWD/build-tools"
mkdir -p "$tools/cli"
checkout() {
    local name="$1" revision="$2" dir="$tools/$1"
    if [[ ! -d "$dir/.git" ]]; then
        git init -q "$dir"
        git -C "$dir" fetch -q --depth=1 "https://github.com/geode-sdk/$name.git" "$revision"
        git -C "$dir" checkout --quiet --detach FETCH_HEAD
    fi
    [[ "$(git -C "$dir" rev-parse HEAD)" = "$revision" ]] || { echo "Wrong revision in $dir"; exit 1; }
}
download() {
    local file="$tools/$1" digest="$2" url="$3"
    if [[ ! -f "$file" ]]; then
        curl --retry 3 -fsSL "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    echo "$digest  $file" | shasum -a 256 -c -
}

checkout geode 2c0cff17d903d2dff7e416e63a009e7cd6f9039a
checkout bindings c6ebc0888048bebfb55dabb91b9676604317208e
download cli-mac.zip a13a7873e73657bbd9222bc68f36b5edd99079ad1e3ce336ddd0319ff3e7a177 \
    https://github.com/geode-sdk/cli/releases/download/v4.0.2/geode-cli-v4.0.2-mac.zip
download sdk-mac.zip e3a50087cec0cc29621a0e5c198e623b039f4d70f03b9aa043516a8a0f17d608 \
    https://github.com/geode-sdk/geode/releases/download/v6.1.0/geode-v6.1.0-mac.zip
unzip -oqj "$tools/cli-mac.zip" -d "$tools/cli"
cli="$(find "$tools/cli" -type f \( -name geode -o -name geode-cli \) -print -quit)"
chmod +x "$cli"
mkdir -p "$tools/geode/bin/6.1.0"
unzip -oqj "$tools/sdk-mac.zip" '*Geode.dylib' -d "$tools/geode/bin/6.1.0"
export PATH="$tools/cli:$PATH"
# Build Codegen from the pinned bindings. The rolling download can generate
# includes for SDK headers that Geode 6.1 does not provide.
cmake -S . -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSKIP_BUILDING_CODEGEN=OFF \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3 \
    -DGEODE_CLI="$cli" -DGEODE_TARGET_PLATFORM=MacOS
cmake --build build-mac --parallel "${JOBS:-3}" -- -k 0
ctest --test-dir build-mac --output-on-failure
python3 tests/classic.py build-mac/dp/leveldp
bash scripts/verify-mac.sh build-mac/damia.dapath.geode
