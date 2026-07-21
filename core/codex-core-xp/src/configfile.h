#ifndef CODEXXP_CORE_CONFIGFILE_H
#define CODEXXP_CORE_CONFIGFILE_H

#include <windows.h>
#include <stddef.h>

/* Shallow-reads $CODEX_HOME/config.toml (real Codex's own config file, same
   directory as auth.json -- see docs/protocol.md) for the top-level "model"
   and "model_reasoning_effort" string keys, so Codex XP can start with
   whatever the user's real Codex install is already configured to use
   instead of an arbitrary default. This is deliberately not a TOML parser:
   it recognizes simple `key = "value"` lines before the first `[table]`
   section, which is how Codex itself writes these two keys, and gives up
   rather than mis-parsing anything more complex.

   Always writes a JSON object to out_json and returns TRUE -- a missing
   config.toml, or one that doesn't set these keys, is a normal outcome
   (empty/partial object), not an error. Fields are only present in the
   output when actually found; nothing is ever fabricated. */
BOOL config_read_model_defaults(char *out_json, size_t cap);

#endif
