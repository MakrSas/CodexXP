# Installer And Updater

Codex XP now ships a native Win32 setup program:

- `CodexXP-Setup-x86.exe`;
- no .NET, MSI, Electron, or WebView dependency;
- per-user install by default;
- no administrator rights required;
- Start Menu shortcuts;
- HKCU uninstall entry.

## Install Location

The installer uses:

```text
%LOCALAPPDATA%\Codex XP
```

On Windows XP this normally resolves to:

```text
C:\Documents and Settings\<User>\Local Settings\Application Data\Codex XP
```

## Updater

`CodexXP-Updater.exe` applies update manifests. This is intentionally separate
from the GUI so a running GUI does not replace itself.

Create a local test feed from the current build:

```powershell
powershell -ExecutionPolicy Bypass -File tools\make-update-feed.ps1 -Version 0.1.1
```

Manifest format:

```ini
version=0.1.1
basePath=D:\CodexXP-Next
files=CodexXP.exe;codex-core-xp.exe
```

or:

```ini
version=0.1.1
baseUrl=http://example.test/codex-xp/0.1.1
files=CodexXP.exe;codex-core-xp.exe
```

The updater can copy from a local path or download through `URLDownloadToFileW`.
On stock XP, modern HTTPS is not guaranteed; official network updating must wait
for the bundled modern TLS stage. Local, UNC, `file://`, and plain HTTP update
paths are the intended early-test route.

Before replacing files, the updater stores previous copies in:

```text
backup
```

inside the install folder.
