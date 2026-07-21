$ErrorActionPreference = 'Stop'

$Root = Split-Path -Parent $PSScriptRoot
$Objdump = Join-Path $Root 'tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64\bin\llvm-objdump.exe'
$ReadObj = Join-Path $Root 'tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64\bin\llvm-readobj.exe'
$Bin = Join-Path $Root 'build\bin'

if (!(Test-Path -LiteralPath $Objdump)) {
    throw "llvm-objdump.exe not found. Expected: $Objdump"
}
if (!(Test-Path -LiteralPath $ReadObj)) {
    throw "llvm-readobj.exe not found. Expected: $ReadObj"
}

$Denied = @(
    'InitializeCriticalSectionEx',
    'InitializeConditionVariable',
    'SleepConditionVariableCS',
    'SleepConditionVariableSRW',
    'WakeConditionVariable',
    'WakeAllConditionVariable',
    'InitializeSRWLock',
    'AcquireSRWLockExclusive',
    'AcquireSRWLockShared',
    'ReleaseSRWLockExclusive',
    'ReleaseSRWLockShared',
    'CancelIoEx',
    'GetTickCount64',
    'CreateThreadpool',
    'SetThreadpoolCallbackPool',
    'CreateFile2',
    'GetFileInformationByHandleEx',
    'SetFileInformationByHandle',
    'GetFinalPathNameByHandleW',
    'InitializeProcThreadAttributeList',
    'UpdateProcThreadAttribute',
    'DeleteProcThreadAttributeList',
    'CreateSymbolicLinkW',
    'SetDefaultDllDirectories',
    'AddDllDirectory',
    'RemoveDllDirectory'
)

$Failed = $false
Get-ChildItem -LiteralPath $Bin -Filter '*.exe' | ForEach-Object {
    Write-Host "== $($_.Name) =="
    $headers = & $ReadObj --file-headers $_.FullName
    $majorOs = ($headers | Select-String 'MajorOperatingSystemVersion:').ToString().Split(':')[1].Trim()
    $minorOs = ($headers | Select-String 'MinorOperatingSystemVersion:').ToString().Split(':')[1].Trim()
    $majorSub = ($headers | Select-String 'MajorSubsystemVersion:').ToString().Split(':')[1].Trim()
    $minorSub = ($headers | Select-String 'MinorSubsystemVersion:').ToString().Split(':')[1].Trim()
    Write-Host "OS version: $majorOs.$minorOs; subsystem version: $majorSub.$minorSub"
    if ($majorOs -ne '5' -or $minorOs -ne '1' -or $majorSub -ne '5' -or $minorSub -ne '1') {
        Write-Host "DENIED non-XP PE version" -ForegroundColor Red
        $Failed = $true
    }
    $dump = & $Objdump -p $_.FullName
    $imports = @()
    foreach ($line in $dump) {
        if ($line -match '^\s+\d+\s+([A-Za-z_][A-Za-z0-9_@]*)$') {
            $imports += $Matches[1]
        }
    }
    foreach ($name in $imports) {
        if ($Denied -contains $name) {
            Write-Host "DENIED post-XP import: $name" -ForegroundColor Red
            $Failed = $true
        }
    }
    $dump | Select-String 'DLL Name:|^\s+\d+\s+[A-Za-z_][A-Za-z0-9_@]*$'
}

if ($Failed) {
    throw 'PE import audit failed.'
}

Write-Host 'PE import audit passed for configured denylist.'
