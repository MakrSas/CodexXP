# Security

Security goals:

- never store ChatGPT passwords;
- protect tokens with DPAPI (`CryptProtectData`);
- redact API keys, tokens, cookies, and bearer credentials in logs;
- prompt before dangerous commands or writes;
- separate GUI and core processes;
- keep network access explicit.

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
