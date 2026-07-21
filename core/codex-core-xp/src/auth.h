#ifndef CODEXXP_CORE_AUTH_H
#define CODEXXP_CORE_AUTH_H

#include <windows.h>
#include <stddef.h>

/* Every function writes a JSON result into out_json (cap bytes, always
   NUL-terminated) and returns TRUE/FALSE for whether it completed without
   error. None of these ever fabricate a signed-in state or plan info --
   failures are reported as {"status":"error",...} / {"authenticated":false}
   JSON, never silently swallowed. */

/* Starts the real OpenAI device-code flow (POST to auth.openai.com) and
   returns {"verificationUrl","userCode","deviceAuthId","interval"} for the
   GUI to show the user and round-trip into auth_login_complete. This call
   is fast (<1s) and does not require the user to have done anything yet. */
BOOL auth_login_start(char *out_json, size_t cap);

/* Blocks, polling the token endpoint every interval_seconds, until the
   user finishes the browser step, the ~15-minute device-code window
   expires, or the process is killed (Codex > Stop in the GUI, which
   terminates this whole process). On success, exchanges the resulting
   authorization code for real tokens, saves them DPAPI-encrypted under
   $CODEX_HOME/auth.json, and returns {"status":"success","email",
   "planType"}. */
BOOL auth_login_complete(const char *device_auth_id, const char *user_code,
                          int interval_seconds, char *out_json, size_t cap);

/* Reads and DPAPI-decrypts the stored credentials, if any, and returns
   {"authenticated":bool,"email"?,"planType"?}. Not being signed in is a
   normal, successful result (authenticated:false), not an error. */
BOOL auth_read(char *out_json, size_t cap);

/* Deletes the stored credentials. */
BOOL auth_logout(char *out_json, size_t cap);

/* Not a JSON-returning method like the others -- used internally by
   turn.c to authenticate real Codex/model API calls. Returns FALSE (both
   outputs left empty) if there is no stored access token, i.e. not signed
   in. account_id may come back empty even when the access token is
   present, if the id_token JWT doesn't carry a chatgpt_account_id claim
   (e.g. API-key-only auth, not implemented as a login mode yet anyway). */
BOOL auth_get_credentials_for_api(char *access_token_out, size_t token_cap,
                                   char *account_id_out, size_t account_cap);

#endif
