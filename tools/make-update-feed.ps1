param(
    [string]$Version = '0.1.0'
)

$ErrorActionPreference = 'Stop'

$Root = Split-Path -Parent $PSScriptRoot
$Bin = Join-Path $Root 'build\bin'
$FeedRoot = Join-Path $Root "build\update-feed\$Version"
$Manifest = Join-Path $FeedRoot 'codexxp-update.txt'

foreach ($name in @('CodexXP.exe', 'codex-core-xp.exe')) {
    if (!(Test-Path -LiteralPath (Join-Path $Bin $name))) {
        throw "$name not found. Run tools\build.ps1 first."
    }
}

if (Test-Path -LiteralPath $FeedRoot) {
    Remove-Item -LiteralPath $FeedRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $FeedRoot | Out-Null

Copy-Item -LiteralPath (Join-Path $Bin 'CodexXP.exe') -Destination $FeedRoot
Copy-Item -LiteralPath (Join-Path $Bin 'codex-core-xp.exe') -Destination $FeedRoot

$basePath = $FeedRoot
@"
version=$Version
basePath=$basePath
files=CodexXP.exe;codex-core-xp.exe
"@ | Set-Content -LiteralPath $Manifest -Encoding ASCII

Write-Host "Update feed: $FeedRoot"
Write-Host "Manifest:    $Manifest"
