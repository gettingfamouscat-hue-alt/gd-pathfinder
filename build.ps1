# Windows x64, PowerShell 7, Visual Studio 2022 C++ build tools, CMake and Git.
# Dependencies stay in DaPath. No global Geode install is modified.
param([int]$Jobs = 2)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location $PSScriptRoot
try {
    $toolsDir = Join-Path $PSScriptRoot 'build-tools'
    New-Item -ItemType Directory -Force -Path $toolsDir | Out-Null

    function Get-DaPathDependency([string]$Uri, [string]$File, [string]$Sha256) {
        if (!(Test-Path -LiteralPath $File)) {
            Invoke-WebRequest -Uri $Uri -OutFile $File
        }
        if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Sha256) {
            throw "Unexpected SHA256 digest in $File"
        }
    }

    if (!(Test-Path -LiteralPath 'build-tools/geode/VERSION')) {
        git clone --depth 1 --branch v6.1.0 https://github.com/geode-sdk/geode.git build-tools/geode
    }
    if ((git -C build-tools/geode rev-parse HEAD) -ne '2c0cff17d903d2dff7e416e63a009e7cd6f9039a') {
        throw 'Expected the Geode 6.1.0 SDK in build-tools/geode'
    }
    if (!(Test-Path -LiteralPath 'build-tools/bindings/CMakeLists.txt')) {
        git clone --filter=blob:none --no-checkout https://github.com/geode-sdk/bindings.git build-tools/bindings
        git -C build-tools/bindings checkout c6ebc0888048bebfb55dabb91b9676604317208e
    }
    if ((git -C build-tools/bindings rev-parse HEAD) -ne 'c6ebc0888048bebfb55dabb91b9676604317208e') {
        throw 'Expected the 2.2091 bindings in build-tools/bindings'
    }
    if (!(Test-Path -LiteralPath 'build-tools/cli/geode.exe')) {
        Get-DaPathDependency 'https://github.com/geode-sdk/cli/releases/download/v4.0.2/geode-cli-v4.0.2-win.zip' 'build-tools/cli.zip' '65f022dad7aa827ec9c52dd851fb4d30392a5b77c0a0740890bc8c5620709fec'
        Expand-Archive -LiteralPath build-tools/cli.zip -DestinationPath build-tools/cli
    }
    if (!(Test-Path -LiteralPath 'build-tools/geode/bin/6.1.0/Geode.lib')) {
        Get-DaPathDependency 'https://github.com/geode-sdk/geode/releases/download/v6.1.0/geode-v6.1.0-win.zip' 'build-tools/sdk.zip' '12004e235b88a04c48b1c6d79c29e98225be97e01440194f4724e4ec8142bf1d'
        New-Item -ItemType Directory -Force -Path build-tools/geode/bin/6.1.0 | Out-Null
        tar.exe -xf build-tools/sdk.zip -C build-tools/geode/bin/6.1.0 Geode.lib
    }

    # MSVC 19.44 rejects the SDK's constexpr constructors because asp::fs::Error
    # has a runtime constructor. Keep signatures and the library ABI unchanged.
    $header = Join-Path $toolsDir 'geode/loader/include/Geode/utils/file.hpp'
    $source = [IO.File]::ReadAllText($header)
    if ($source.Contains('constexpr FileError(')) {
        [IO.File]::WriteAllText($header, $source.Replace('constexpr FileError(', 'FileError('))
    }
    cmake -S . -B build -G 'Visual Studio 17 2022' -A x64
    cmake --build build --config Release --parallel $Jobs
    ctest --test-dir build -C Release --output-on-failure
    if (Get-Command python -ErrorAction SilentlyContinue) {
        python tests/classic.py build/dp/Release/leveldp.exe
    }
    Copy-Item -LiteralPath 'build/damia.dapath.geode' -Destination 'damia.dapath.geode'
    Get-Item -LiteralPath 'damia.dapath.geode'
} finally {
    Pop-Location
}
