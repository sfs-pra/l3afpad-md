/*
 *  L3afpad - GTK+ based simple text editor
 *  Copyright (C) 2026 sfslinux
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/*
 * Syntax highlighting of the text view. The language comes from the file name (or a "#!" line);
 * the work is done by src/highlight/, a standalone module copied unchanged from TermMark (MIT).
 *
 * The module highlights one line at a time and passes a state (open block comment, string...)
 * to the next line. `states` keeps the state at the start of every line, so after an edit only
 * the changed lines are redone, plus following lines while their incoming state changes.
 */

#include <string.h>
#include "l3afpad.h"
#include "highlight/highlight.h"

#define LINES_PER_IDLE 2000 /* keep the UI responsive on big files */

static GtkTextBuffer *buffer;
static GtkTextTag *tags[HL_FUNCTION + 1]; /* indexed by hl_kind */
static hl_lang lang = HL_LANG_NONE;
static GArray *states;                    /* gint per line */
static gint dirty_from = -1, dirty_to = -1; /* lines that must be redone */
static guint idle_id;
static gboolean removing;                 /* our own tag removal in progress */
static gboolean enabled = TRUE;           /* Options -> Syntax Highlight */
static hl_lang chosen = HL_LANG_NONE;     /* detected or picked: `lang` unless switched off */
static gboolean manual;                  /* picked in the language menu */
static gchar *last_filename;
static guint recheck_id;
static gint mc_colors;                    /* Options -> mc Colors: MC_COLORS_* */
static GtkWidget *text_view;

static void remove_our_tags(GtkTextIter *start, GtkTextIter *end)
{
	gint kind;

	removing = TRUE;
	for (kind = HL_KEYWORD; kind <= HL_FUNCTION; kind++)
		gtk_text_buffer_remove_tag(buffer, tags[kind], start, end);
	removing = FALSE;
}

static gboolean cb_idle_highlight(gpointer data)
{
	gint lines = gtk_text_buffer_get_line_count(buffer);
	gint line, done = 0;
	(void)data;

	if (lang == HL_LANG_NONE || dirty_from < 0) {
		idle_id = 0;
		return G_SOURCE_REMOVE;
	}
	if ((gint)states->len < lines) {
		gint old = states->len;
		g_array_set_size(states, lines);
		for (line = old; line < lines; line++)
			g_array_index(states, gint, line) = 0;
	}
	g_array_index(states, gint, 0) = 0;

	for (line = dirty_from; line < lines; line++) {
		GtkTextIter start, end, s, e;
		gint state = g_array_index(states, gint, line);
		hl_span spans[256];
		size_t i, count;
		gchar *text;

		if (done++ == LINES_PER_IDLE) { /* continue in the next idle call */
			dirty_from = line;
			return G_SOURCE_CONTINUE;
		}
		gtk_text_buffer_get_iter_at_line(buffer, &start, line);
		end = start;
		if (!gtk_text_iter_ends_line(&end))
			gtk_text_iter_forward_to_line_end(&end);
		remove_our_tags(&start, &end);
		text = gtk_text_buffer_get_text(buffer, &start, &end, TRUE);
		count = hl_line(lang, text, strlen(text), &state, spans, G_N_ELEMENTS(spans));
		for (i = 0; i < count; i++) {
			s = e = start;
			gtk_text_iter_set_line_index(&s, spans[i].start);
			gtk_text_iter_set_line_index(&e, spans[i].start + spans[i].length);
			gtk_text_buffer_apply_tag(buffer, tags[spans[i].kind], &s, &e);
		}
		g_free(text);

		if (line + 1 < lines) {
			gint *next = &g_array_index(states, gint, line + 1);
			if (line >= dirty_to && *next == state)
				break; /* the rest of the file is still right */
			*next = state;
		}
	}
	dirty_from = dirty_to = -1;
	idle_id = 0;
	return G_SOURCE_REMOVE;
}

static void mark_dirty(gint from, gint to)
{
	if (lang == HL_LANG_NONE)
		return;
	if (dirty_from < 0 || from < dirty_from)
		dirty_from = from;
	if (to > dirty_to)
		dirty_to = to;
	if (!idle_id)
		idle_id = g_idle_add(cb_idle_highlight, NULL);
}

static hl_lang detect(const gchar *filename);
static void apply(void);

/* The first line changed: a "#!" may have been typed or removed. */
static gboolean cb_recheck(gpointer data)
{
	(void)data;
	recheck_id = 0;
	if (!manual) {
		chosen = detect(last_filename);
		apply();
	}
	return G_SOURCE_REMOVE;
}

static void recheck_later(gint first_line)
{
	if (first_line == 0 && !manual && !recheck_id)
		recheck_id = g_idle_add(cb_recheck, NULL);
}

/* After an insertion: `iter` is at the end of the inserted text. */
static void cb_insert_text(GtkTextBuffer *buf, GtkTextIter *iter, gchar *text, gint len)
{
	gint end_line = gtk_text_iter_get_line(iter);
	gint newlines = 0, i;
	(void)buf;

	for (i = 0; i < len; i++)
		if (text[i] == '\n')
			newlines++;
	if (newlines && end_line - newlines + 1 <= (gint)states->len) {
		gint zero = 0;
		for (i = 0; i < newlines; i++)
			g_array_insert_val(states, end_line - newlines + 1, zero);
	}
	if (dirty_to > end_line - newlines)
		dirty_to += newlines;
	mark_dirty(end_line - newlines, end_line);
	recheck_later(end_line - newlines);
}

/* Before a deletion, while the iters still span the deleted lines. */
static void cb_delete_range(GtkTextBuffer *buf, GtkTextIter *start, GtkTextIter *end)
{
	gint first = gtk_text_iter_get_line(start), last = gtk_text_iter_get_line(end);
	(void)buf;

	if (last > first && last < (gint)states->len)
		g_array_remove_range(states, first + 1, last - first);
	if (dirty_to > first)
		dirty_to = MAX(first, dirty_to - (last - first));
	mark_dirty(first, first);
	recheck_later(first);
}

/* Someone else removed our tags (the search highlight clears all tags on change): redo all. */
static void cb_remove_tag(GtkTextBuffer *buf, GtkTextTag *tag)
{
	gint kind;
	(void)buf;

	if (removing)
		return;
	for (kind = HL_KEYWORD; kind <= HL_FUNCTION; kind++)
		if (tag == tags[kind])
			mark_dirty(0, gtk_text_buffer_get_line_count(buffer) - 1);
}

/* Atom One Light on light themes, base16-ocean (as in TermMark and leaf) on dark ones */
static const gchar *light_colors[] = {NULL, "#a626a4", "#50a14f", "#a0a1a7", "#986801", "#e45649", "#4078f2"};
static const gchar *dark_colors[] = {NULL, "#b48ead", "#a3be8c", "#65737e", "#d08770", "#bf616a", "#8fa1b3"};
/* mc's default skin and syntax files, in the VGA palette */
static const gchar *mc_colors_base[] = {NULL, "#ffff55", "#00aa00", "#aa5500", "#55ff55", "#55ff55", "#00aaaa"};

static gboolean dark_theme(void)
{
	GdkRGBA fg;

	gtk_style_context_get_color(gtk_widget_get_style_context(text_view), GTK_STATE_FLAG_NORMAL, &fg);
	return 0.299 * fg.red + 0.587 * fg.green + 0.114 * fg.blue > 0.5;
}

/* The color of a kind of code (HL_KEYWORD ...) in the current color scheme, without any
 * language's own changes: for code blocks inside Markdown (View -> Formatted Editing). */
const gchar *syntax_code_color(gint kind)
{
	if (kind < HL_KEYWORD || kind > HL_FUNCTION)
		return NULL;
	return mc_colors ? mc_colors_base[kind] : dark_theme() ? dark_colors[kind] : light_colors[kind];
}

/* Colors of the tags for the current language and color scheme. */
static void apply_palette(void)
{
	const gchar **light = light_colors, **dark = dark_colors;
	const gchar *mc[G_N_ELEMENTS(mc_colors_base)];
	const gchar **colors;
	gint kind;

	memcpy(mc, mc_colors_base, sizeof mc);
	if (mc_colors) {
		colors = mc;
		if (lang == HL_LANG_C)
			mc[HL_NUMBER] = NULL;          /* mc leaves C numbers in the text color */
		if (lang == HL_LANG_YAML || lang == HL_LANG_INI)
			mc[HL_NAME] = "#ffff55";       /* keys and sections are yellow */
		if (lang == HL_LANG_JSON)
			mc[HL_NAME] = "#00aa00";       /* keys are strings */
		if (lang != HL_LANG_SH && lang != HL_LANG_MARKDOWN && lang != HL_LANG_DIFF)
			mc[HL_FUNCTION] = NULL;        /* only shell commands are colored */
		if (lang == HL_LANG_DIFF) {        /* as mc's diff.syntax */
			mc[HL_KEYWORD] = "#ff55ff";    /* file headers */
			mc[HL_FUNCTION] = "#55ffff";   /* hunks */
			mc[HL_STRING] = "#55ff55";     /* added */
			mc[HL_NAME] = "#ff5555";       /* removed */
			mc[HL_NUMBER] = mc[HL_COMMENT] = "#ffff55"; /* changed, notes */
		}
		if (lang == HL_LANG_MAKE) {        /* as mc's makefile.syntax */
			mc[HL_KEYWORD] = "#aa00aa";    /* directives */
			mc[HL_NAME] = "#ffff55";       /* variables */
		}
		if (lang == HL_LANG_MARKDOWN) {    /* as mc's markdown.syntax */
			mc[HL_KEYWORD] = "#ff5555";    /* headings */
			mc[HL_STRING] = "#00aaaa";     /* code */
			mc[HL_NAME] = "#ffffff";       /* emphasis */
			mc[HL_FUNCTION] = mc[HL_COMMENT] = "#ffff55"; /* links */
			mc[HL_NUMBER] = "#00aa00";     /* quote and list markers */
		}
	} else {
		colors = dark_theme() ? dark : light;
	}
	for (kind = HL_KEYWORD; kind <= HL_FUNCTION; kind++)
		g_object_set(G_OBJECT(tags[kind]), "foreground", colors[kind],
			"style", kind == HL_COMMENT && !mc_colors ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL,
			"weight", kind == HL_KEYWORD && lang == HL_LANG_MARKDOWN ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL, NULL);
}

void syntax_init(GtkWidget *view)
{
	gint kind;

	text_view = view;
	buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
	states = g_array_new(FALSE, TRUE, sizeof(gint));
	for (kind = HL_KEYWORD; kind <= HL_FUNCTION; kind++)
		tags[kind] = gtk_text_buffer_create_tag(buffer, NULL, NULL);
	syntax_set_mc_colors(mc_colors); /* the option may have been read before */

	g_signal_connect_after(G_OBJECT(buffer), "insert-text", G_CALLBACK(cb_insert_text), NULL);
	g_signal_connect(G_OBJECT(buffer), "delete-range", G_CALLBACK(cb_delete_range), NULL);
	g_signal_connect(G_OBJECT(buffer), "remove-tag", G_CALLBACK(cb_remove_tag), NULL);
}

/* The CSS for a text view in an mc skin's editor colors: default (blue) or darkfar (black). */
const gchar *syntax_mc_css(gint scheme)
{
	return scheme == MC_COLORS_DARKFAR ?
		"textview text, textview border { background-color: #000000; color: #aaaaaa; caret-color: #ffffff; }"
		"textview text selection { background-color: #aaaaaa; color: #000000; }" :
		"textview text, textview border { background-color: #0000aa; color: #aaaaaa; caret-color: #ffffff; }"
		"textview text selection { background-color: #00aaaa; color: #000000; }";
}

/* Options -> mc Colors: the text area in Midnight Commander's editor colors, whatever the theme. */
void syntax_set_mc_colors(gint scheme)
{
	static GtkCssProvider *css;
	GtkStyleContext *context;

	mc_colors = scheme;
	if (!text_view)
		return;
	if (!css)
		css = gtk_css_provider_new();
	context = gtk_widget_get_style_context(text_view);
	if (scheme) {
		gtk_css_provider_load_from_data(css, syntax_mc_css(scheme), -1, NULL);
		gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	} else
		gtk_style_context_remove_provider(context, GTK_STYLE_PROVIDER(css));
	apply_palette();
}

/* Language from the file name, else from a "#!" first line. */
static hl_lang detect(const gchar *filename)
{
	hl_lang found = filename ? hl_lang_from_filename(filename) : HL_LANG_NONE;
	GtkTextIter start, end;
	gchar *first;

	if (found != HL_LANG_NONE)
		return found;
	gtk_text_buffer_get_start_iter(buffer, &start);
	end = start;
	if (!gtk_text_iter_ends_line(&end))
		gtk_text_iter_forward_to_line_end(&end);
	first = gtk_text_buffer_get_text(buffer, &start, &end, TRUE);
	if (g_str_has_prefix(first, "#!"))
		found = strstr(first, "python") ? HL_LANG_PYTHON
			: strstr(first, "node") ? HL_LANG_JS
			: strstr(first, "sh") ? HL_LANG_SH : HL_LANG_NONE;
	g_free(first);
	return found;
}

/* Highlights in `chosen` unless switched off. Redoes everything when the language changes. */
static void apply(void)
{
	hl_lang new_lang = enabled ? chosen : HL_LANG_NONE;
	GtkTextIter start, end;

	menu_set_language(new_lang);
	if (new_lang == lang)
		return;
	lang = new_lang;
	apply_palette(); /* the mc colors differ a little per language */
	gtk_text_buffer_get_bounds(buffer, &start, &end);
	remove_our_tags(&start, &end);
	g_array_set_size(states, 0);
	dirty_from = dirty_to = -1;
	mark_dirty(0, gtk_text_buffer_get_line_count(buffer) - 1);
}

/* Called on opening, saving and the first change: a new name drops a language picked by hand. */
void syntax_set_filename(const gchar *filename)
{
	if (!buffer)
		return;
	if (g_strcmp0(filename, last_filename)) {
		g_free(last_filename);
		last_filename = g_strdup(filename);
		manual = FALSE;
	}
	if (!manual)
		chosen = detect(filename);
	apply();
}

/* The language menu: kept until the file gets another name. */
void syntax_set_language(hl_lang l)
{
	chosen = l;
	manual = TRUE;
	apply();
}

/* What the file is, highlighted or not (Markdown tools go by it). */
hl_lang syntax_get_language(void)
{
	return chosen;
}

/* Options -> Syntax Highlight. */
void syntax_set_enabled(gboolean on)
{
	enabled = on;
	syntax_set_filename(pub->fi->filename);
}
