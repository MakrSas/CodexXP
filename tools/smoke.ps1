$ErrorActionPreference = 'Stop'

$Root = Split-Path -Parent $PSScriptRoot
$Core = Join-Path $Root 'build\bin\codex-core-xp.exe'

if (!(Test-Path -LiteralPath $Core)) {
    throw "Core binary not found. Run tools\build.ps1 first."
}

function Invoke-CoreLines {
    param([string[]]$Lines)

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Core
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true

    $p = New-Object System.Diagnostics.Process
    $p.StartInfo = $psi
    [void]$p.Start()
    foreach ($line in $Lines) {
        $p.StandardInput.WriteLine($line)
    }
    $p.StandardInput.Close()
    $out = @()
    while (!$p.StandardOutput.EndOfStream) {
        $out += $p.StandardOutput.ReadLine()
    }
    $p.WaitForExit(5000) | Out-Null
    return $out
}

$handshake = @(Invoke-CoreLines @('{"jsonrpc":"2.0","id":1,"method":"xp.handshake","params":{}}'))
if ($handshake[0] -notmatch '"result"') {
    throw "Handshake failed: $($handshake[0])"
}
Write-Host $handshake[0]

$exec = @(Invoke-CoreLines @('{"jsonrpc":"2.0","id":2,"method":"exec.run","params":{"command":"cmd.exe /c ver","timeoutMs":10000}}'))
if ($exec[0] -notmatch '"exitCode":0') {
    throw "exec.run failed: $($exec[0])"
}
Write-Host $exec[0]

$file = Join-Path $Root 'build\codex-xp-file-smoke.txt'
$jsonPath = $file.Replace('\','\\')
$write1 = '{"jsonrpc":"2.0","id":3,"method":"project.writeFile","params":{"path":"' + $jsonPath + '","content":"hello from codex xp"}}'
$read = '{"jsonrpc":"2.0","id":4,"method":"project.readFile","params":{"path":"' + $jsonPath + '","maxBytes":1024}}'
$write2 = '{"jsonrpc":"2.0","id":5,"method":"project.writeFile","params":{"path":"' + $jsonPath + '","content":"hello from codex xp\nsecond version"}}'
$diff = '{"jsonrpc":"2.0","id":6,"method":"project.diffFile","params":{"path":"' + $jsonPath + '"}}'
$fileResult = @(Invoke-CoreLines @($write1, $read, $write2, $diff))
if ($fileResult[0] -notmatch '"result"' -or $fileResult[1] -notmatch 'hello from codex xp' -or $fileResult[3] -notmatch 'second version') {
    throw "file IO failed: $($fileResult -join ' ')"
}
Write-Host $fileResult[0]
Write-Host $fileResult[1]
Write-Host $fileResult[2]
Write-Host $fileResult[3]

Write-Host 'Smoke test passed.'
