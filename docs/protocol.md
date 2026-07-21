# Core Protocol

The local GUI/core protocol is JSON-RPC 2.0 over newline-delimited UTF-8 JSON.

## Methods

### `xp.handshake`

Returns core version, protocol version, process id, Windows version, and code
page diagnostics.

### `project.readFile`

Parameters:

```json
{"path":"C:\\path\\file.txt","maxBytes":65536}
```

Reads a local file and returns text. This method is intended to be guarded by
project trust and permissions in the GUI.

### `project.writeFile`

Parameters:

```json
{"path":"C:\\path\\file.txt","content":"new text"}
```

Writes content through a temporary file and replaces the target. If the target
already exists, a `.bak` backup is created first. If the host blocks the atomic
rename, the current implementation falls back to a direct `CreateFileW` rewrite
and reports an error only if that also fails.

### `exec.run`

Parameters:

```json
{"command":"cmd.exe /c ver","cwd":"C:\\project","timeoutMs":30000}
```

Runs a command locally with redirected stdout and stderr. The current
implementation captures output after process completion; streaming events are a
near-term protocol extension.

### `project.diffFile`

Parameters:

```json
{"path":"C:\\path\\file.txt"}
```

Compares the current file with the `.bak` created by `project.writeFile` and
returns a simple line diff. This is a first local-agent diff primitive, not a
replacement for a full patch viewer.
