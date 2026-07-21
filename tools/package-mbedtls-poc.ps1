$ErrorActionPreference = 'Stop'

# Packages the mbedTLS proof-of-concept (tools/build-mbedtls-poc.ps1) for a
# real Windows XP SP3 x86 test. This is a standalone TLS/entropy/PE-import
# check, not the Codex XP product itself -- see PROGRESS.md.

$Root = Split-Path -Parent $PSScriptRoot
$Bin = Join-Path $Root 'build\bin'
$PackageRoot = Join-Path $Root 'build\package\mbedtls-poc-x86'

if (!(Test-Path -LiteralPath (Join-Path $Bin 'mbedtls-poc.exe'))) {
    throw 'mbedtls-poc.exe not found. Run tools\build-mbedtls-poc.ps1 first.'
}

if (Test-Path -LiteralPath $PackageRoot) {
    Remove-Item -LiteralPath $PackageRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $PackageRoot | Out-Null

Copy-Item -LiteralPath (Join-Path $Bin 'mbedtls-poc.exe') -Destination $PackageRoot
Copy-Item -LiteralPath (Join-Path $Bin 'cacert.pem') -Destination $PackageRoot

@'
mbedTLS Windows XP proof-of-concept

Copy this whole folder to Windows XP SP3 x86 and run mbedtls-poc.exe.

This is NOT Codex XP itself -- it is a standalone check that the vendored,
XP-patched mbedTLS (third_party/mbedtls in the repo) can do a real TLS 1.2+
handshake, verify a real certificate chain, and exchange data, using only
Windows XP-era APIs (WS2_32.dll sockets, ADVAPI32.dll CryptoAPI for entropy
-- deliberately NOT bcrypt.dll, which does not exist on XP).

It needs real internet access on the XP machine (connects to
example.com:443). If the machine is offline or behind a proxy this will
fail at the "Connecting to example.com:443..." step, which does not by
itself indicate a Windows-compatibility problem -- proxy/offline support is
separate work tracked in PROGRESS.md.

Expected output ends with:
  PoC completed successfully: real TLS 1.2+ handshake and certificate
  verification work on this toolchain with no post-XP imports.

If it instead fails or crashes on real XP (as opposed to just failing to
reach the network), that is a real bug to report back -- the import table
was already audited on this dev host and contained no post-XP symbols, but
that is necessary, not sufficient, proof.
'@ | Set-Content -LiteralPath (Join-Path $PackageRoot 'README-XP-TEST.txt') -Encoding ASCII

$Zip = Join-Path $Root 'build\package\mbedtls-poc-x86.zip'
if (Test-Path -LiteralPath $Zip) {
    Remove-Item -LiteralPath $Zip -Force
}
Compress-Archive -LiteralPath $PackageRoot -DestinationPath $Zip -Force

Write-Host "Package folder: $PackageRoot"
Write-Host "Package zip:    $Zip"
