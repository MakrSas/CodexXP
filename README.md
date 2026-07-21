# Codex XP

Native Windows XP client for OpenAI Codex.

This repository is intentionally split into a Win32 GUI process and a local
core process:

```text
CodexXP.exe          Native Win32 UI
        |
        | JSON-RPC over redirected stdio pipes
        v
codex-core-xp.exe    Local agent/core process
```

The first milestone is an XP-compatible executable pair that starts on Windows
XP SP3 x86, performs a JSON-RPC handshake, and exposes real local primitives
for file access and command execution. The full port of the official Rust Codex
core is tracked separately because current `openai/codex` is a large Rust
workspace with app-server, protocol, auth, sandbox, MCP, skills, thread store,
and cloud-task crates.

## Current Status

Implemented:

- local llvm-mingw `msvcrt-x86_64` host toolchain targeting `i686`;
- native Win32 workspace with a three-column Codex-style layout, message
  composer, project context, and local core-process actions;
- native core process with JSON-RPC over stdio;
- real `project.readFile`, `project.writeFile`, and `exec.run` core methods;
- first `project.diffFile` line-diff primitive;
- GUI command for opening a local file through the core and rendering it;
- initial native Markdown rendering in the transcript: headings, lists,
  quotes, fenced code blocks, bold text, and inline code;
- XP subsystem version linker flags;
- PE import audit script;
- initial architecture and compatibility notes.

Not yet complete:

- ChatGPT device-code login;
- official Codex App Server protocol port;
- bundled modern TLS stack;
- complete CommonMark renderer (the current renderer intentionally covers the
  readable chat and source-file subset only);
- Git, MCP, skills, subagents, worktree, and Codex Cloud.

## Build

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

Artifacts are written to `build\bin`:

- `codex-core-xp.exe`;
- `CodexXP.exe`.

## Verify Imports

```powershell
powershell -ExecutionPolicy Bypass -File tools\check-pe-imports.ps1
```

This is a static import check only. Real Windows XP SP3 testing is still
required before any compatibility claim.

## Package

```powershell
powershell -ExecutionPolicy Bypass -File tools\package-xp.ps1
```

Packages are written under `build\package`.
