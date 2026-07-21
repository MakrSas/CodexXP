$ErrorActionPreference = 'Stop'

# Proof-of-concept build only: proves the vendored + XP-patched mbedTLS
# (third_party/mbedtls) compiles and links for the same i686-w64-windows-gnu
# / msvcrt / OS-version-5.1 target as the rest of Codex XP, and that the
# resulting exe can complete a real TLS 1.2+ handshake with real certificate
# verification. Not part of the shipped product build (tools/build.ps1).

$Root = Split-Path -Parent $PSScriptRoot
$Toolchain = Join-Path $Root 'tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64'
$Bin = Join-Path $Toolchain 'bin'
$Clang = Join-Path $Bin 'clang.exe'

if (!(Test-Path -LiteralPath $Clang)) {
    throw "clang.exe not found. Expected: $Clang"
}

$MbedtlsRoot = Join-Path $Root 'third_party\mbedtls'
$MbedtlsInclude = Join-Path $MbedtlsRoot 'include'
$MbedtlsLibrary = Join-Path $MbedtlsRoot 'library'
if (!(Test-Path -LiteralPath $MbedtlsLibrary)) {
    throw "mbedTLS not vendored. Expected: $MbedtlsLibrary"
}

$Out = Join-Path $Root 'build\bin'
New-Item -ItemType Directory -Force -Path $Out | Out-Null

function Invoke-Native {
    param(
        [Parameter(Mandatory=$true)][string]$FilePath,
        [Parameter(ValueFromRemainingArguments=$true)][string[]]$Arguments
    )
    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$FilePath failed with exit code $LASTEXITCODE"
    }
}

$CommonFlags = @(
    '--target=i686-w64-windows-gnu',
    '-D_WIN32_WINNT=0x0501',
    '-DWINVER=0x0501',
    '-Os',
    '-ffunction-sections',
    '-fdata-sections',
    '-Wno-unused-parameter',
    "-I$MbedtlsInclude"
)

$LdFlags = @(
    '-fuse-ld=lld',
    '-Wl,--gc-sections',
    '-Wl,--major-os-version,5',
    '-Wl,--minor-os-version,1',
    '-Wl,--major-subsystem-version,5',
    '-Wl,--minor-subsystem-version,1'
)

$MbedtlsSources = Get-ChildItem -LiteralPath $MbedtlsLibrary -Filter '*.c' | ForEach-Object { $_.FullName }
Write-Host "Compiling $($MbedtlsSources.Count) mbedTLS source files for i686-w64-windows-gnu..."

$PocExe = Join-Path $Out 'mbedtls-poc.exe'
if (Test-Path -LiteralPath $PocExe) { Remove-Item -LiteralPath $PocExe -Force }

Invoke-Native $Clang @CommonFlags @LdFlags `
    (Join-Path $Root 'tools\mbedtls-poc\main.c') `
    @MbedtlsSources `
    '-o' $PocExe `
    '-lws2_32' '-ladvapi32' '-lkernel32'

Copy-Item -LiteralPath (Join-Path $Root 'tools\mbedtls-poc\cacert.pem') -Destination $Out -Force

Write-Host "Built: $PocExe"
Write-Host "Run it (needs real internet access): $PocExe"
