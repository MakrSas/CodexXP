#ifndef CODEXXP_TRANSCRIPT_H
#define CODEXXP_TRANSCRIPT_H

#include <windows.h>

/* Creates a read-only RichEdit20W transcript control as a child of parent
   and applies system-color backgrounds/fonts. Riched20.dll must already be
   loaded (transcript_load_richedit does this once at startup). */
HWND transcript_create(HWND parent, int width_hint);
HWND composer_create(HWND parent);

BOOL transcript_load_richedit(void);
void transcript_unload_richedit(void);

/* Renders a small readable Markdown subset (headings, "- " lists, "> "
   quotes, fenced ``` blocks, **bold**, `inline code`) into a transcript
   RichEdit control using system colors, appending to any existing content. */
void transcript_append_markdown(HWND transcript, const wchar_t *markdown);

/* Appends an author line followed by rendered Markdown body. */
void transcript_append_message(HWND transcript, const wchar_t *author, const wchar_t *body, BOOL user);

/* Appends a fenced-code-styled block, used for raw core/tool output. */
void transcript_append_result(HWND transcript, const wchar_t *title, const char *utf8_response);

/* Carries the small amount of state needed for a live-streamed answer.
   Zeroed/initialized by transcript_begin_stream; the caller owns storage
   for this (no heap allocation) since only one stream is ever in flight for
   a given thread tab at a time. */
typedef struct TranscriptStreamState {
    /* Real character offset right after the author header, captured via an
       actual GetWindowTextW fetch (not the WM_GETTEXTLENGTH estimate, and
       not our own wcslen-based counting of what we think we inserted --
       both of those can disagree with RichEdit's own internal position
       accounting, e.g. around CRLF pairs, corrupting the transcript). */
    LONG body_start_pos;
} TranscriptStreamState;

/* Writes the author header line and resets state for a new live-streamed
   message. Call once before the first transcript_append_stream_delta. */
void transcript_begin_stream(HWND transcript, const wchar_t *author, BOOL user,
                              TranscriptStreamState *state);

/* Feeds one more fragment of live text into the stream, appended
   immediately as plain default-styled text (not run through
   transcript_append_markdown's heading/list/quote/code-fence/bold rules --
   which rule applies to a line isn't known until the line is complete, and
   this is the fast/live path). Superseded by transcript_end_stream once the
   full answer is known. */
void transcript_append_stream_delta(HWND transcript, const wchar_t *delta_text,
                                     TranscriptStreamState *state);

/* Finalizes a live stream. If full_text is non-NULL (the answer completed
   successfully), deletes everything streamed since transcript_begin_stream
   and re-renders full_text through transcript_append_markdown, so the
   finished message looks exactly like a non-streamed one -- plain text was
   only ever a placeholder while the answer was still arriving. If full_text
   is NULL (the call ended in an error, possibly after some real partial
   text already streamed), leaves whatever was already shown as plain text
   in place instead of discarding it, and the caller is expected to append
   the error separately. Either way, adds the same closing spacing
   transcript_append_message does. */
void transcript_end_stream(HWND transcript, TranscriptStreamState *state, const wchar_t *full_text);

#endif
