# Windows XP Compatibility

Target:

- Windows XP Professional SP3;
- x86, 32-bit;
- PE subsystem version 5.01;
- no dependency on UCRT, .NET, Electron, WebView, CEF, Direct2D, DirectWrite, or
  DWM.

## Toolchain

The current local bootstrap uses `llvm-mingw-20260616-msvcrt-x86_64` as the
host toolchain and targets `i686-w64-windows-gnu`.

Why this toolchain:

- produces 32-bit Windows binaries when invoked with
  `--target=i686-w64-windows-gnu`;
- links against `msvcrt.dll` instead of UCRT;
- provides `clang`, `lld`, `windres`, `llvm-objdump`, and `llvm-readobj`;
- can be kept portable inside the project.

Build flags set:

- `_WIN32_WINNT=0x0501`;
- `WINVER=0x0501`;
- linker subsystem version `5.01`;
- static runtime support where available.

## Official Codex Audit Snapshot

As of 2026-07-21, `openai/codex` is an active Rust repository. Its `codex-rs`
workspace includes crates/directories for:

- `app-server`;
- `app-server-client`;
- `app-server-daemon`;
- `app-server-protocol`;
- `app-server-transport`;
- `chatgpt`;
- `protocol`;
- `mcp-client`;
- `skills`;
- `thread-store`;
- `windows-sandbox-rs`;
- `shell-command`;
- `sandboxing`;
- `cloud-tasks-client`;
- `tools`;
- `tui`.

The XP port must not invent a private OpenAI protocol. It should reuse official
protocol definitions where possible and document every divergence.

## Known Risk Areas

- Current Rust standard library and dependencies may import post-XP Windows APIs.
- Async/network crates may assume Vista+ or Windows 7+ behavior.
- TLS cannot rely on XP SChannel; a bundled OpenSSL/BoringSSL/rustls-compatible
  route must be proven.
- Modern sandboxing primitives do not map cleanly to XP. A weaker but explicit
  XP sandbox based on restricted tokens, ACLs, job objects, and allowlisted paths
  is required.
- ConPTY is unavailable on XP; command execution must use pipes or a custom
  fallback terminal layer.

## Import Audit

`tools/check-pe-imports.ps1` checks the PE import table with `llvm-objdump`.
This is not proof of runtime compatibility, but it catches direct imports of
known post-XP functions.
