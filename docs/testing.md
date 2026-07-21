# Testing

## Local Host Smoke Test

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\smoke.ps1
```

The smoke test starts `codex-core-xp.exe`, sends `xp.handshake`, and verifies a
JSON-RPC response.

## PE Import Audit

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\check-pe-imports.ps1
```

## Required XP Test Matrix

Observed XP smoke on 2026-07-21:

- GUI starts on Windows XP SP3 x86;
- core handshake reports `5.1.2600`;
- `cmd.exe /c ver` runs locally and reports Windows XP.
- file smoke creates and reads `codex-xp-smoke.txt` on XP.

GUI design/Markdown checks to run with the next portable package:

- launch `CodexXP.exe` at 96 DPI and verify the three panes fit without
  overlap;
- select `Codex > Markdown Preview Demo` and verify headings, list, quote,
  bold text, inline code, and the fenced block are readable;
- click `Open file`, choose a UTF-8 `.md` file, and verify it renders in the
  transcript;
- narrow the window below 980 pixels and verify the right context pane hides
  while the chat and composer remain usable.

Pending XP installer smoke:

- run `CodexXP-Setup-x86.exe` from the setup package;
- verify per-user install folder;
- verify Start Menu shortcuts;
- launch installed `CodexXP.exe`;
- run `CodexXP-Updater.exe` with a local manifest;
- uninstall through Add/Remove Programs or the Start Menu shortcut.

Before claiming XP support, test on:

- clean Windows XP SP3 x86;
- Luna and Classic themes;
- 96 DPI and 120 DPI;
- limited user account;
- Russian username and paths;
- NTFS and FAT32;
- no Git installed;
- XP-compatible Git installed;
- slow or interrupted network;
- proxy;
- system without a modern browser.
