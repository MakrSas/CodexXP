# Building

## Local Build

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

The script locates the portable llvm-mingw toolchain under
`tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64`.

Outputs:

- `build\bin\codex-core-xp.exe`;
- `build\bin\CodexXP.exe`.

## Toolchain Install

The expected toolchain archive is:

```text
llvm-mingw-20260616-msvcrt-x86_64.zip
```

It is extracted to:

```text
tools\toolchains\llvm-mingw-20260616-msvcrt-x86_64
```

The archive cache in `tools\.cache` can be removed after extraction if disk
space is tight.
