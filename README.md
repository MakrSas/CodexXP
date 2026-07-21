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
- native Win32 shell built from real Common Controls v6 (menu, rebar+toolbar
  with original GDI-drawn icons, status bar, tree view, tab controls, list
  views, draggable splitters), themed via system colors instead of a custom
  palette;
- left navigation shaped like the real Codex app (New Task / Projects /
  Pull Requests / Sites / Scheduled / Plugins / Pinned / Tasks) rather than
  a generic IDE file tree; the four features without a backend yet
  (Pull Requests/Sites/Scheduled/Plugins) are rendered grayed-out via
  `NM_CUSTOMDRAW`, not hidden or faked;
- real Pin/Unpin on tasks (right-click a task, matches ТЗ.md 8.1/8.2);
- an account-area button (bottom of the sidebar) and a permission-mode
  button (above the composer, "Ask permission" / "Auto-confirm" /
  "Full access" / "Custom (config.toml)") that actually gates whether
  Codex > Run Command asks for confirmation before executing — see
  "Not yet complete" below for what's still a placeholder behind each;
- a Model & Reasoning button next to it, backed by a real bundled model
  catalog (GPT-5.6-Sol/Terra/Luna, GPT-5.5, GPT-5.4/GPT-5.4-Mini
  (deprecated), GPT-5.2 — pulled directly from a real Codex install's own
  `debug models` output, not guessed) with per-model reasoning-effort
  options and a free-text fallback for models not in the list yet.
  `config/read` seeds it from the user's own real `$CODEX_HOME/config.toml`
  at startup if one exists. This setting now actually drives real requests
  (see `codex/sendMessage` below);
- native core process with JSON-RPC over stdio, called from a worker thread
  so the UI never blocks on a request, with a real Stop that terminates the
  in-flight core process;
- real `project.readFile`, `project.writeFile`, `project.diffFile`, and
  `exec.run` core methods;
- real multi-tab threads (File > New Task), a real lazily-expanded
  filesystem tree under an opened project folder, a real Output panel fed by
  command/handshake stdout, and a real diff listing (plus an inline summary
  in the transcript) in the Inspector "Changes" tab;
- initial native Markdown rendering in the transcript: headings, lists,
  quotes, fenced code blocks, bold text, and inline code;
- a vendored, XP-patched TLS stack (`third_party/mbedtls`, mbedTLS 3.6.7)
  linked into `codex-core-xp.exe` itself, built with the same toolchain/
  flags as the rest of this repo and audited to import nothing post-XP
  (see `docs/xp-compatibility.md`);
- real ChatGPT device-code sign-in (`account/login/start`/`/complete`/
  `account/read`/`account/logout` — see `docs/protocol.md`): a real HTTPS
  request to `auth.openai.com` returns a real verification URL/code, and
  completing it in a browser exchanges real OAuth tokens, stored
  DPAPI-encrypted at `$CODEX_HOME/auth.json` (`docs/security.md`). Proven
  against the live endpoint (getting a real code, reading "not
  authenticated", logging out) **and confirmed end-to-end on real Windows
  XP hardware** — the account button shows the real signed-in email/plan
  after completing the browser step;
- real message sending (`codex/sendMessage`, see `docs/protocol.md`): the
  composer's Send button now makes a real, non-streaming HTTPS `POST` to
  `https://chatgpt.com/backend-api/codex/responses` (the same endpoint/
  request shape the real client uses) with the stored sign-in's OAuth
  token and the currently selected model/reasoning-effort, and prints a
  real model answer into the transcript. Any failure (not signed in,
  network/TLS error, non-2xx HTTP status) surfaces as an honest error with
  the real raw status/body rather than a fabricated response. Verified
  locally (correct `not_signed_in` rejection with no network call
  attempted); the actual authenticated round trip against the live
  endpoint still needs confirmation on the user's signed-in XP machine;
- XP subsystem version linker flags;
- PE import audit script;
- initial architecture and compatibility notes.

Not yet complete:

- token refresh and wiring the stored ChatGPT token into actual Codex/model
  API calls (sign-in itself is confirmed working end-to-end on real XP);
- official Codex App Server protocol port (the real endpoints/flow have
  been researched; see PROGRESS.md);
- a config.toml parser (so the permission-mode button's "Custom" option can
  do something other than explain that it isn't implemented yet);
- complete CommonMark renderer (the current renderer intentionally covers the
  readable chat and source-file subset only);
- Git, MCP, skills, subagents, worktree, and Codex Cloud;
- persisted panel layout/splitter positions (in-memory only for now);
- Inspector "Agents"/"Tools" and the tree's "Skills" node are intentionally
  left empty, not faked, until those features exist.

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

## mbedTLS Proof-of-Concept

Standalone check that the vendored `third_party/mbedtls` (with its two
XP compatibility patches, see `docs/xp-compatibility.md`) does a real TLS
1.2+ handshake — not part of the shipped product yet.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build-mbedtls-poc.ps1
powershell -ExecutionPolicy Bypass -File tools\package-mbedtls-poc.ps1
```

`build\bin\mbedtls-poc.exe` connects to `example.com:443` and needs real
internet access. The packaged zip under `build\package\mbedtls-poc-x86.zip`
is meant to be run the same way on real Windows XP hardware.
