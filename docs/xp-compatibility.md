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

## TLS Stack

Windows XP's SChannel is not used. `third_party/mbedtls` vendors mbedTLS
3.6.7 (Apache-2.0 OR GPL-2.0-or-later; this project uses it under
Apache-2.0), chosen over BearSSL/wolfSSL/OpenSSL after a survey (see
PROGRESS.md's 2026-07-21 "auth/TLS research findings" entry) because it is
the only option with a documented working build on real Windows XP via
mingw, and its known XP blockers are small and well-understood.

Two upstream behaviors had to be patched for XP; both are marked with
`CODEX XP PATCH` comments in the vendored source and must be re-derived
(not silently dropped) on any mbedTLS version upgrade:

1. **`library/platform.c`** — mingw-w64 headers define `_TRUNCATE`
   unconditionally, which makes upstream's `__MINGW32__` code path call
   `vsnprintf_s()`. mingw-w64's `vsnprintf_s()` inline wrapper forwards to
   `__stdio_common_vsnprintf_s()`, a UCRT (Windows 10+) entry point that does
   not exist in Windows XP's `msvcrt.dll`. Patched to always take the
   portable `vsnprintf()` + manual-truncate fallback instead (mingw
   implements plain `vsnprintf()` itself, no extra DLL import).
2. **`library/entropy_poll.c`** — upstream's Windows entropy source is
   `BCryptGenRandom()` from `bcrypt.dll` (CNG, Vista+ only). Patched to use
   the legacy CryptoAPI instead: `CryptAcquireContextW` /
   `CryptGenRandom` / `CryptReleaseContext`, exported from `advapi32.dll`
   since Windows 2000.

Everything else in the default `include/mbedtls/mbedtls_config.h` was left
as-is; no other post-XP dependency was found in the modules needed for a
TLS 1.2+ client (`MBEDTLS_NET_C`, `MBEDTLS_SSL_CLI_C`, `MBEDTLS_SSL_TLS_C`,
`MBEDTLS_X509_CRT_PARSE_C`, `MBEDTLS_ENTROPY_C`, `MBEDTLS_CTR_DRBG_C`, all
enabled by default).

`tools/build-mbedtls-poc.ps1` builds `tools/mbedtls-poc/main.c` (not part of
the shipped product) against the vendored, patched library with the same
`i686-w64-windows-gnu` / `_WIN32_WINNT=0x0501` / OS-version-5.1 flags as
everything else in this repo. On the Windows 10/11 dev host it completed a
real TLS 1.3 handshake to `example.com:443`, verified the certificate chain
against a bundled `cacert.pem` (Mozilla's set via curl.se's build), and
exchanged an HTTP request/response over the encrypted channel. Its PE
import table (`tools/check-pe-imports.ps1`) contains only `WS2_32.dll`
(sockets), `ADVAPI32.dll` (the patched CryptoAPI entropy source — no
`bcrypt.dll`), `KERNEL32.dll`, and `msvcrt.dll` — no denylisted symbols.
This is necessary but not sufficient proof: it has not yet been run on real
Windows XP hardware (see PROGRESS.md for status), only proven not to import
anything that couldn't exist there.

The CA bundle (`tools/mbedtls-poc/cacert.pem`) is shipped as a versioned
resource refreshed per release, not fetched live, avoiding a
chicken-and-egg "need TLS to fetch your trust store" problem on first run.

## Import Audit

`tools/check-pe-imports.ps1` checks the PE import table with `llvm-objdump`.
This is not proof of runtime compatibility, but it catches direct imports of
known post-XP functions.
