# Security

Security goals:

- never store ChatGPT passwords;
- protect tokens with DPAPI (`CryptProtectData`);
- redact API keys, tokens, cookies, and bearer credentials in logs;
- prompt before dangerous commands or writes;
- separate GUI and core processes;
- keep network access explicit.

## Credential Storage (Implemented)

`core/codex-core-xp/src/auth.c` stores real ChatGPT device-code sign-in
credentials at `$CODEX_HOME/auth.json` (same path real Codex uses). The
on-disk bytes are the plaintext JSON run through
`CryptProtectData`/`CryptUnprotectData` (DPAPI, `advapi32`/`crypt32`,
available since Windows 2000) — never written unencrypted. This is a
deliberate divergence from real Codex, whose `auth.json` is plain JSON:
this project prioritizes the ТЗ.md requirement to never store tokens in
the clear over exact file-format compatibility with the Rust CLI (a
different process on a different platform anyway). `CRYPTPROTECT_UI_FORBIDDEN`
is used so a missing/corrupt user profile key fails the read/write instead
of ever popping a credential UI prompt from a background process.

No password is ever requested or stored — device-code sign-in only ever
sees an OAuth token exchange with `auth.openai.com`, never a ChatGPT
password.

## Command Confirmation (Implemented)

The composer's permission-mode button (`PERMISSION_ASK` /
`PERMISSION_AUTO_RISKY` / `PERMISSION_FULL_ACCESS` /
`PERMISSION_CUSTOM_CONFIG` in `gui/win32/src/appstate.h`) actually gates
Codex > Run Command, the one arbitrary-command-execution surface this
build has: `PERMISSION_ASK` (the default) confirms every command,
`PERMISSION_AUTO_RISKY` only confirms commands matching a small
risky-keyword heuristic (`del`, `format`, `shutdown`, `reg delete`, etc. —
see `command_looks_risky` in `gui/win32/src/main.c`), `PERMISSION_FULL_ACCESS`
never confirms, and `PERMISSION_CUSTOM_CONFIG` has no config.toml parser
behind it yet and says so rather than silently behaving like one of the
other three.

## XP Sandbox Direction

Windows XP does not provide the same sandboxing primitives as modern Windows.
The planned XP sandbox combines:

- `CreateRestrictedToken`;
- restricted default DACLs;
- job objects for process lifetime control;
- explicit workspace allowlists;
- separate temporary work directories;
- command deny/allow rules;
- visible UI disclosure of the actual protection level.

The project must not claim modern sandbox equivalence on XP.
