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
Copy-Item -LiteralPath (Join-Path $Bin 'cacert.pem') -Destination $PackageRoot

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
- cacert.pem (CA bundle for real sign-in's TLS connections; keep it next to
  codex-core-xp.exe)
- smoke-handshake.bat
- smoke-command.bat
- smoke-file.bat

Quick check:
1. Run smoke-handshake.bat.
2. Run smoke-command.bat.
3. Run smoke-file.bat.
4. Run CodexXP.exe.
5. Confirm the shell looks native for this Windows theme: real menu bar,
   toolbar with distinct icons (page/folder/floppy/play/stop/diff/">_"),
   a status bar at the bottom, and NOT a dark flat "app" skin.
6. Left panel should read, top to bottom: "New Task", "Projects" (with
   "(no project open)" under it), then "Pull Requests" / "Sites" /
   "Scheduled" / "Plugins" / "Skills" shown in GRAYED-OUT text (these are
   honest placeholders, not implemented yet), then "Pinned" (with
   "(none pinned)"), then "Tasks", and a "Not signed in" button pinned at
   the very bottom of the panel. Click it: a small menu should appear above
   it with "Sign in..." and "Settings..." (both show an honest explanation
   dialog that this isn't implemented yet) and a grayed-out "Sign out".
7. Double-click "New Task" in the tree: it should create a new task tab,
   same as File > New Task, and a matching entry appears under "Tasks".
8. Right-click a task under "Tasks": a small "Pin" menu should appear;
   clicking it should move (a copy of) that task under "Pinned" and flip
   the menu to say "Unpin" next time; double-clicking the entry under
   "Pinned" should switch to that task's tab too.
9. Try View > Navigation Panel / Inspector Panel / Output Panel to confirm
   the panels toggle and the three splitters (drag the thin bars between
   panes) resize the tree/inspector/output areas.
10. Codex > Core Handshake: bottom-left status bar segment should switch to
    "Connected" and the active tab's transcript should show the JSON result.
11. Above the composer there should be a small "Ask permission" button (NOT
    a Permissions tab in Inspector — Inspector should only have Changes/
    Agents/Tools now). Codex > Run Command... with the default "Ask
    permission" mode should show a Yes/No confirm dialog with the exact
    command before it runs. Click the button and switch to "Full access":
    Run Command should now execute immediately with no extra confirm.
    Switch to "Auto-confirm": a harmless command (e.g. "dir") should run
    without asking, but one containing "del " should still prompt. "Custom
    (config.toml)" should show an honest "not implemented yet" dialog
    instead of silently doing nothing.
11b. Next to the permission button there should be a "(default model) ·
    Medium" button (or, if this machine already has a real Codex install
    with a config.toml, it should show that install's actual model/effort
    instead, e.g. "GPT-5.5 · High" -- codex-core-xp.exe reads
    $CODEX_HOME/config.toml for real). Click the button: two submenus,
    "Model" (the real bundled catalog: GPT-5.6-Sol/Terra/Luna, GPT-5.5,
    GPT-5.4/GPT-5.4-Mini marked "(deprecated)", GPT-5.2, plus "Other
    model..." for a free-text fallback) and "Reasoning Effort" (only the
    levels that model actually supports -- most show Low/Medium/High/
    XHigh, the GPT-5.6 family also offers Max/Ultra). Picking a model that
    doesn't support the currently-selected effort should snap the effort
    to that model's own default rather than leaving an invalid combination
    selected. This setting is real and remembered but has no visible
    effect elsewhere yet (there is no live model/Codex API call in this
    build to apply it to) — that's expected, not a bug.
12. Project > Open File...: pick a local text/Markdown file; it should appear
    in the active transcript AND set that file as the "active file".
13. Codex > Diff Active File: after editing/re-saving that file once, the
    Inspector "Changes" tab should list the diff lines, AND the transcript
    feed should show a one-line summary like "Changed somefile.txt
    (+2/-1 lines)".
14. Project > Open Project Folder...: pick any folder; the left "Projects"
    tree node should list its real contents, and subfolders should lazily
    expand real children (not just a dummy "...") when clicked open.
15. REAL SIGN-IN (needs internet access on the XP machine and an actual
    ChatGPT account): click the account button at the bottom of the left
    panel ("Not signed in"), then "Sign in...". This makes a real HTTPS
    request to auth.openai.com over the vendored, XP-patched mbedTLS -- the
    button should briefly say "Starting sign-in..." and then a dialog
    should show a real verification URL and a real one-time code (e.g.
    "auth.openai.com/codex/device" and something like "ABCD-1234"). Open
    that URL on any device, sign in, and enter the code. Click OK on the
    Codex XP dialog -- the status bar should say "Waiting for sign-in
    confirmation..." and Codex > Stop should be enabled while it waits (it
    polls for up to ~15 minutes). Once you finish the browser step, Codex
    XP should show "Signed in as <email>" and the account button should
    update to show your email.
    Close and reopen CodexXP.exe while still signed in to confirm it
    remembers you (account/read runs automatically at startup, should show
    your email again without signing in again). THEN try "Sign out" from
    the account menu -- it should go back to "Not signed in".
    If there's no internet on the XP box, this step will fail at "Starting
    sign-in..." -- that's expected and not a bug to report; everything
    else in this list should still work offline.
16. REAL MESSAGE SEND (needs step 15 completed -- a real signed-in
    session): type any message in the composer and click Send. This makes
    a real HTTPS POST to chatgpt.com/backend-api/codex/responses with your
    real access token, using whichever model/reasoning-effort the Model
    button shows. Expected: after up to ~1-3 minutes (no streaming yet, it
    waits for the complete answer), a real answer from the model appears
    in the transcript as "Codex: ...". If something in the request is
    wrong, you'll see "Codex (error)" with the raw HTTP status and the
    server's actual error body in a code block -- please copy that exact
    text back, it's the fastest way to fix a wire-format mismatch. This is
    the very first end-to-end "talk to the real model" test for this
    project, so any failure here is expected to need at least one fix
    round-trip based on what the real error says.

Expected:
- JSON response with coreVersion 0.1.0.
- command smoke prints Windows XP version in JSON output.
- file smoke creates codex-xp-smoke.txt and reads it back.
- The GUI uses real Win32 common controls (toolbar/rebar/status bar/tree/
  tabs/list views) themed by the current Windows theme (Luna/Royale/
  Classic), not a custom dark color scheme.
- The left navigation reads like the real Codex app's sidebar (New Task /
  Projects / Pull Requests / Sites / Scheduled / Plugins / Pinned / Tasks)
  translated into native XP widgets, not a generic file-tree IDE layout.
- Pull Requests/Sites/Scheduled/Plugins are placeholders on purpose: full Git
  integration (so Pull Requests can become real) is planned for later, not
  part of this pass.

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
