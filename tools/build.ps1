$ErrorActionPreference = 'Stop'

$Root = Split-Path -Parent $PSScriptRoot
$Toolchain = Join-Path $Root 'tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64'
$Bin = Join-Path $Toolchain 'bin'
$Clang = Join-Path $Bin 'clang.exe'
$Windres = Join-Path $Bin 'i686-w64-mingw32-windres.exe'

if (!(Test-Path -LiteralPath $Clang)) {
    throw "clang.exe not found. Expected: $Clang"
}

$Build = Join-Path $Root 'build'
$Obj = Join-Path $Build 'obj'
$Out = Join-Path $Build 'bin'
New-Item -ItemType Directory -Force -Path $Obj | Out-Null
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
    '-Wall',
    '-Wextra',
    '-Wno-unused-parameter'
)

$LdFlags = @(
    '-fuse-ld=lld',
    '-Wl,--gc-sections',
    '-Wl,--major-os-version,5',
    '-Wl,--minor-os-version,1',
    '-Wl,--major-subsystem-version,5',
    '-Wl,--minor-subsystem-version,1'
)

$CoreExe = Join-Path $Out 'codex-core-xp.exe'
$GuiExe = Join-Path $Out 'CodexXP.exe'
if (Test-Path -LiteralPath $CoreExe) { Remove-Item -LiteralPath $CoreExe -Force }
if (Test-Path -LiteralPath $GuiExe) { Remove-Item -LiteralPath $GuiExe -Force }
foreach ($StaleExe in @('CodexXP-Updater.exe', 'CodexXP-Setup-x86.exe')) {
    $StalePath = Join-Path $Out $StaleExe
    if (Test-Path -LiteralPath $StalePath) {
        Remove-Item -LiteralPath $StalePath -Force
    }
}

$MbedtlsInclude = Join-Path $Root 'third_party\mbedtls\include'
$MbedtlsLibrary = Join-Path $Root 'third_party\mbedtls\library'
$MbedtlsSources = Get-ChildItem -LiteralPath $MbedtlsLibrary -Filter '*.c' | ForEach-Object { $_.FullName }

$CoreSources = @(
    'main.c',
    'jsonutil.c',
    'winutil.c',
    'https.c',
    'auth.c',
    'configfile.c',
    'turn.c'
) | ForEach-Object { Join-Path $Root "core\codex-core-xp\src\$_" }

Invoke-Native $Clang @CommonFlags @LdFlags `
    "-I$MbedtlsInclude" `
    @CoreSources `
    @MbedtlsSources `
    '-o' $CoreExe `
    '-lws2_32' '-lcrypt32' '-ladvapi32' '-lkernel32'

Copy-Item -LiteralPath (Join-Path $Root 'tools\mbedtls-poc\cacert.pem') -Destination $Out -Force

$Rc = Join-Path $Root 'gui\resources\codexxp.rc'
$Res = Join-Path $Obj 'codexxp.res'
Invoke-Native $Windres $Rc $Res

$GuiSources = @(
    'main.c',
    'shell.c',
    'icons.c',
    'splitter.c',
    'transcript.c',
    'corebridge.c',
    'project_tree.c'
) | ForEach-Object { Join-Path $Root "gui\win32\src\$_" }

Invoke-Native $Clang @CommonFlags @LdFlags `
    '-mwindows' `
    '-municode' `
    @GuiSources `
    $Res `
    '-o' $GuiExe `
    '-lcomctl32' '-lshell32' '-lole32' '-luser32' '-lgdi32' '-lkernel32'

Write-Host "Built:"
Get-ChildItem -LiteralPath $Out -Filter '*.exe' | Select-Object FullName,Length | Format-Table -AutoSize
