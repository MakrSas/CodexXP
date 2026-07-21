# Architecture

Codex XP uses two primary processes.

## GUI Process

`CodexXP.exe` is a native Win32 application using ordinary windows, menus,
status text, common controls, and system fonts. It owns user interaction:

- project selection;
- conversation and output panes;
- permission prompts;
- command buttons;
- settings and diagnostics.

The GUI should stay alive if the core process crashes.

## Core Process

`codex-core-xp.exe` is a local console subsystem process. It communicates with
the GUI through JSON-RPC messages over redirected stdio pipes. Named pipes can
be added later without changing the logical protocol.

The core owns local agent capabilities:

- project file access;
- command execution through `CreateProcessW`;
- approvals and permission state;
- Codex protocol integration;
- auth and token storage;
- TLS/network transport;
- Git, MCP, skills, and subagents.

## Current Protocol Shape

Requests are single-line UTF-8 JSON objects:

```json
{"jsonrpc":"2.0","id":1,"method":"xp.handshake","params":{}}
```

Responses are single-line UTF-8 JSON objects:

```json
{"jsonrpc":"2.0","id":1,"result":{"coreVersion":"0.1.0"}}
```

The first implementation is deliberately small, but it is real: the GUI starts
the core process and exchanges an actual handshake through pipes.
