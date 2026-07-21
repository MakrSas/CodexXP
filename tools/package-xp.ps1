$ErrorActionPreference = 'Stop'

$Root = Split-Path -Parent $PSScriptRoot
$Bin = Join-Path $Root 'build\bin'
$PackageRoot = Join-Path $Root 'build\package\CodexXP-Portable-x86'

if (!(Test-Path -LiteralPath (Join-Path $Bin 'CodexXP.exe'))) {
    throw 'CodexXP.exe not found. Run tools\build.ps1 first.'
}
if (!(Test-Path -LiteralPath (Join-Path $Bin 'codex-core-xp.exe'))) {
    throw 'codex-core-xp.exe not found. Run tools\build.ps1 first.'
}

if (Test-Path -LiteralPath $PackageRoot) {
    Remove-Item -LiteralPath $PackageRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $PackageRoot | Out-Null

Copy-Item -LiteralPath (Join-Path $Bin 'CodexXP.exe') -Destination $PackageRoot
Copy-Item -LiteralPath (Join-Path $Bin 'codex-core-xp.exe') -Destination $PackageRoot

@'
@echo off
echo Codex XP core handshake:
echo {"jsonrpc":"2.0","id":1,"method":"xp.handshake","params":{}} | codex-core-xp.exe
echo.
pause
'@ | Set-Content -LiteralPath (Join-Path $PackageRoot 'smoke-handshake.bat') -Encoding ASCII

@'
@echo off
echo Codex XP command execution smoke:
echo {"jsonrpc":"2.0","id":2,"method":"exec.run","params":{"command":"cmd.exe /c ver","timeoutMs":10000}} | codex-core-xp.exe
echo.
pause
'@ | Set-Content -LiteralPath (Join-Path $PackageRoot 'smoke-command.bat') -Encoding ASCII

@'
@echo off
echo Codex XP file IO smoke:
> smoke-file-requests.jsonl echo {"jsonrpc":"2.0","id":3,"method":"project.writeFile","params":{"path":"codex-xp-smoke.txt","content":"hello from windows xp"}}
>> smoke-file-requests.jsonl echo {"jsonrpc":"2.0","id":4,"method":"project.readFile","params":{"path":"codex-xp-smoke.txt","maxBytes":1024}}
codex-core-xp.exe < smoke-file-requests.jsonl
echo.
echo Created file:
type codex-xp-smoke.txt
echo.
pause
'@ | Set-Content -LiteralPath (Join-Path $PackageRoot 'smoke-file.bat') -Encoding ASCII

@'
Codex XP portable smoke package

Copy this whole folder to Windows XP SP3 x86.

Files:
- CodexXP.exe
- codex-core-xp.exe
- smoke-handshake.bat
- smoke-command.bat
- smoke-file.bat

Quick check:
1. Run smoke-handshake.bat.
2. Run smoke-command.bat.
3. Run smoke-file.bat.
4. Run CodexXP.exe.
5. Run CodexXP.exe and click Core status, then Run smoke test.
6. Use Open file to load a local UTF-8 Markdown/text/source file.
7. In the Codex menu, select Markdown Preview Demo.

Expected:
- JSON response with coreVersion 0.1.0.
- command smoke prints Windows XP version in JSON output.
- file smoke creates codex-xp-smoke.txt and reads it back.
- GUI shows a three-column workspace and renders the Markdown preview.

Do not copy tools/, build/obj/, source files, or the llvm-mingw toolchain to XP
for this first smoke test.

'@ | Set-Content -LiteralPath (Join-Path $PackageRoot 'README-XP-SMOKE.txt') -Encoding ASCII

$Zip = Join-Path $Root 'build\package\CodexXP-Portable-x86.zip'
if (Test-Path -LiteralPath $Zip) {
    Remove-Item -LiteralPath $Zip -Force
}
Compress-Archive -LiteralPath $PackageRoot -DestinationPath $Zip -Force

Write-Host "Package folder: $PackageRoot"
Write-Host "Package zip:    $Zip"
