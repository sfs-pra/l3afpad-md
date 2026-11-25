/* SPDX-License-Identifier: MIT (from TermMark, https://github.com/ishanawal/TermMark)
 *
 * highlight: a small syntax highlighter for one line at a time. C99, no dependencies.
 *
 * Finds keywords, strings, comments, numbers, names (keys, shell variables, sections) and
 * commands/functions in sh, C/C++, Python, JavaScript, JSON, YAML, INI, Markdown, diff and
 * Makefiles. It only
 * reports spans; the caller decides
 * how they look: TermMark turns them into ANSI colors, an editor can turn them into text tags
 * (for example GtkTextTag in l3afpad).
 *
 *     int state = 0;              // 0 before the first line; afterwards what the previous line left
 *     hl_span spans[64];
 *     size_t n = hl_line(HL_LANG_C, text, len, &state, spans, 64);
 *     for (size_t i = 0; i < n; ++i) paint(spans[i].start, spans[i].length, spans[i].kind);
 *
 * `state` carries constructs that span lines (C block comments, Python triple-quoted strings,
 * JavaScript template strings). An editor keeps one state per line and re-highlights the
 * following lines while their incoming state changes.
 *
 * To reuse: copy highlight.h and highlight.c into the other project.
 */
#ifndef HIGHLIGHT_H
#define HIGHLIGHT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HL_LANG_NONE,
    HL_LANG_SH,
    HL_LANG_C,      /* C and C++ */
    HL_LANG_PYTHON,
    HL_LANG_JS,     /* JavaScript and TypeScript */
    HL_LANG_JSON,
    HL_LANG_YAML,
    HL_LANG_INI,    /* also .conf, .desktop, TOML */
    HL_LANG_MARKDOWN, /* headings = keyword, code = string, emphasis = name, links = function
                        (their URL = comment), list/quote/table markers = number */
    HL_LANG_DIFF,   /* file headers = keyword, hunks = function, added = string, removed = name */
    HL_LANG_MAKE,   /* directives = keyword, variables = name, targets and recipe commands = function */
    HL_LANG_CONSOLE /* a shell session: "$ command" (or "# command") lines as sh, the prompt = comment;
                       output lines left plain */
} hl_lang;

typedef enum {
    HL_KEYWORD = 1,
    HL_STRING,
    HL_COMMENT,
    HL_NUMBER,
    HL_NAME,        /* JSON/YAML/INI keys, INI sections, shell variables */
    HL_FUNCTION     /* shell commands ("git" in "git clone"), function names before "(" */
} hl_kind;

typedef struct {
    size_t start;   /* byte offset in the line */
    size_t length;  /* in bytes */
    hl_kind kind;
} hl_span;

/* Language from a name such as a Markdown fence ("sh", "bash", "cpp", "py", "yml", ...),
 * case-insensitive; text after the first space is ignored. HL_LANG_NONE if unknown. */
hl_lang hl_lang_from_name(const char *name);

/* Language of a code block that names none, from its text (`len` bytes): HL_LANG_CONSOLE if
 * its first non-blank line starts with a "$ " prompt, else HL_LANG_NONE. */
hl_lang hl_lang_guess(const char *code, size_t len);

/* Language from a file name by its extension ("x.c", "conf.ini", ".bashrc"), and Makefiles
 * by name ("Makefile", "Makefile.am", "GNUmakefile", "Kbuild"). */
hl_lang hl_lang_from_filename(const char *path);

/* Highlights `line` (`len` bytes, without the newline). Writes at most `max_spans` spans in
 * order and returns how many were written. Updates `*state` for the next line. */
size_t hl_line(hl_lang lang, const char *line, size_t len, int *state, hl_span *spans, size_t max_spans);

#ifdef __cplusplus
}
#endif

#endif
