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
 * View -> Formatted Editing (draft): the Markdown text itself shown formatted in the editor,
 * headings large, emphasis, code and links styled, with their markup ("## ", "**", "`",
 * "[", "](address)") hidden on every line but the cursor's, which shows its source for editing.
 * The text is not changed: tags only. md4c finds the spans; the markup is what lies between a
 * span's edges and its text.
 */

#include <string.h>
#include "l3afpad.h"
#include "md4c/md4c.h"

typedef struct {
	gsize start, end;        /* bytes in the document */
	gint line;               /* the line it is on, for showing the cursor's line raw */
} Markup;

typedef struct {
	MD_SPANTYPE type;
	gssize text_start, text_end; /* the span's text, -1 until some arrives */
} OpenSpan;

typedef struct {
	const gchar *text;
	gsize len;
	GArray *open;            /* OpenSpan */
	gint heading;            /* level of the heading being read, 0 outside one */
	gboolean heading_seen;   /* its first text has been placed */
	GArray *styled;          /* Styled */
} Parse;

typedef struct {
	gsize start, end;
	const gchar *tag;
} Styled;

static gboolean enabled, active;
static GArray *markup;           /* Markup, hidden off the cursor's line */
static GtkTextTag *hidden;
static guint parse_id;
static gint shown_line = -1;     /* the line whose markup is shown */

static GtkTextBuffer *buffer(void) { return pub->mw->buffer; }

static void add_markup(Parse *p, gsize start, gsize end)
{
	Markup m = {start, end, 0};
	if (end > start && end <= p->len)
		g_array_append_val(markup, m);
}

static void add_styled(Parse *p, gsize start, gsize end, const gchar *tag)
{
	Styled s = {start, end, tag};
	if (end > start && end <= p->len)
		g_array_append_val(p->styled, s);
}

static int enter_block(MD_BLOCKTYPE type, void *detail, void *data)
{
	Parse *p = data;

	if (type == MD_BLOCK_H) {
		p->heading = ((MD_BLOCK_H_DETAIL *)detail)->level;
		p->heading_seen = FALSE;
	}
	return 0;
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *data)
{
	Parse *p = data;

	(void)detail;
	if (type == MD_BLOCK_H)
		p->heading = 0;
	return 0;
}

static int enter_span(MD_SPANTYPE type, void *detail, void *data)
{
	Parse *p = data;
	OpenSpan s = {type, -1, -1};

	(void)detail;
	g_array_append_val(p->open, s);
	return 0;
}

/* The markup around a span's text: the run of marker characters before and after it. */
static int leave_span(MD_SPANTYPE type, void *detail, void *data)
{
	Parse *p = data;
	OpenSpan s = g_array_index(p->open, OpenSpan, p->open->len - 1);
	const gchar *t = p->text;
	gsize a, b;
	static const gchar *tags[] = {
		[MD_SPAN_EM] = "live-italic", [MD_SPAN_STRONG] = "live-bold", [MD_SPAN_DEL] = "live-strike",
		[MD_SPAN_CODE] = "live-code", [MD_SPAN_A] = "live-link",
	};

	(void)detail;
	g_array_set_size(p->open, p->open->len - 1);
	if (s.text_start < 0 || (guint)type >= G_N_ELEMENTS(tags) || !tags[type])
		return 0;
	a = s.text_start;
	b = s.text_end;
	if (p->open->len) { /* the outer span's text covers this one's markup too */
		OpenSpan *outer = &g_array_index(p->open, OpenSpan, p->open->len - 1);
		if (outer->text_start < 0)
			outer->text_start = s.text_start;
	}
	switch (type) {
	case MD_SPAN_EM:
	case MD_SPAN_STRONG:
	case MD_SPAN_DEL:
	case MD_SPAN_CODE: {
		gchar mark = type == MD_SPAN_CODE ? '`' : 0;
		gsize open = a, close = b;
		if (!mark && a > 0)
			mark = t[a - 1]; /* '*', '_' or '~' */
		while (open > 0 && (t[open - 1] == mark || (type == MD_SPAN_CODE && t[open - 1] == ' ' && open > 1 && t[open - 2] == '`')))
			open--;
		while (close < p->len && (t[close] == mark || (type == MD_SPAN_CODE && t[close] == ' ' && close + 1 < p->len && t[close + 1] == '`')))
			close++;
		add_markup(p, open, a);
		add_markup(p, b, close);
		add_styled(p, a, b, tags[type]);
		break;
	}
	case MD_SPAN_A:
		if (a > 0 && t[a - 1] == '[') { /* [text](address) or [text][label] */
			gsize close = b;
			add_markup(p, a - 1, a);
			if (close < p->len && t[close] == ']') {
				close++;
				if (close < p->len && (t[close] == '(' || t[close] == '[')) {
					gchar end = t[close] == '(' ? ')' : ']';
					gint depth = 0;
					for (; close < p->len && t[close] != '\n'; close++) {
						if (t[close] == '(' && end == ')')
							depth++;
						else if (t[close] == end && (end == ']' || --depth == 0)) {
							close++;
							break;
						}
					}
				}
				add_markup(p, b, close);
			}
		} else if (a > 0 && t[a - 1] == '<' && b < p->len && t[b] == '>') { /* <address> */
			add_markup(p, a - 1, a);
			add_markup(p, b, b + 1);
		}
		add_styled(p, a, b, tags[type]);
		break;
	default:
		break;
	}
	if (p->open->len) {
		OpenSpan *outer = &g_array_index(p->open, OpenSpan, p->open->len - 1);
		outer->text_end = MAX(outer->text_end, (gssize)b);
	}
	return 0;
}

static int text_cb(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *data)
{
	Parse *p = data;
	gsize at = text - p->text;

	(void)type;
	if (text < p->text || at >= p->len)
		return 0;
	for (guint i = 0; i < p->open->len; i++) {
		OpenSpan *s = &g_array_index(p->open, OpenSpan, i);
		if (s->text_start < 0)
			s->text_start = at;
		s->text_end = at + size;
	}
	if (p->heading && !p->heading_seen) { /* "## " before the heading's text, and the line styled */
		gsize line_start = at, line_end = at;
		gchar name[8];
		while (line_start > 0 && p->text[line_start - 1] != '\n')
			line_start--;
		while (line_end < p->len && p->text[line_end] != '\n')
			line_end++;
		if (p->text[line_start + strspn(p->text + line_start, " ")] == '#') {
			add_markup(p, line_start, at);
			g_snprintf(name, sizeof name, "live-h%d", p->heading);
			add_styled(p, line_start, line_end, g_intern_string(name));
		}
		p->heading_seen = TRUE;
	}
	return 0;
}

static void create_tags(void)
{
	static const gdouble scale[] = {1.6, 1.4, 1.2, 1.1, 1.0, 1.0};
	GtkTextTagTable *table = gtk_text_buffer_get_tag_table(buffer());
	GdkRGBA code_bg;

	if (hidden)
		return;
	for (gint level = 1; level <= 6; level++) {
		gchar name[8];
		g_snprintf(name, sizeof name, "live-h%d", level);
		gtk_text_buffer_create_tag(buffer(), name, "weight", PANGO_WEIGHT_BOLD, "scale", scale[level - 1], NULL);
	}
	gtk_text_buffer_create_tag(buffer(), "live-bold", "weight", PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-italic", "style", PANGO_STYLE_ITALIC, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-strike", "strikethrough", TRUE, NULL);
	gdk_rgba_parse(&code_bg, "rgba(127,127,127,0.18)");
	gtk_text_buffer_create_tag(buffer(), "live-code", "background-rgba", &code_bg, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-link", "underline", PANGO_UNDERLINE_SINGLE, NULL);
	/* not "invisible": GTK leaves invisible text out of gtk_text_buffer_get_text(), and so out of
	 * the saved file; tiny and transparent instead, still there for saving, search and copying */
	{
		GdkRGBA none = {0, 0, 0, 0};
		hidden = gtk_text_buffer_create_tag(buffer(), "live-hidden", "scale", 0.04, "foreground-rgba", &none,
			"background-rgba", &none, NULL);
	}
	(void)table;
}

static void remove_tags(void)
{
	static const gchar *names[] = {"live-h1", "live-h2", "live-h3", "live-h4", "live-h5", "live-h6",
		"live-bold", "live-italic", "live-strike", "live-code", "live-link", "live-hidden"};
	GtkTextIter start, end;

	if (!hidden)
		return;
	gtk_text_buffer_get_bounds(buffer(), &start, &end);
	for (guint i = 0; i < G_N_ELEMENTS(names); i++)
		gtk_text_buffer_remove_tag_by_name(buffer(), names[i], &start, &end);
}

static gint cursor_line(void)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_mark(buffer(), &iter, gtk_text_buffer_get_insert(buffer()));
	return gtk_text_iter_get_line(&iter);
}

/* The markup hidden everywhere but on the cursor's line. */
static void apply_hidden(void)
{
	GtkTextIter start, end;
	gint line = cursor_line();

	gtk_text_buffer_get_bounds(buffer(), &start, &end);
	gtk_text_buffer_remove_tag(buffer(), hidden, &start, &end);
	for (guint i = 0; markup && i < markup->len; i++) {
		Markup *m = &g_array_index(markup, Markup, i);
		if (m->line == line)
			continue;
		gtk_text_buffer_get_iter_at_offset(buffer(), &start, m->start);
		gtk_text_buffer_get_iter_at_offset(buffer(), &end, m->end);
		gtk_text_buffer_apply_tag(buffer(), hidden, &start, &end);
	}
	shown_line = line;
}

/* Byte offsets turned into character offsets and lines (they come in about document order). */
static void to_chars(const gchar *text, gsize byte, gsize *at_byte, gint *at_char, gint *at_line, gint *chars, gint *line)
{
	if (byte < *at_byte)
		*at_byte = 0, *at_char = 0, *at_line = 0;
	for (const gchar *q = text + *at_byte; q < text + byte; q = g_utf8_next_char(q)) {
		if (*q == '\n')
			(*at_line)++;
		(*at_char)++;
	}
	*at_byte = byte;
	*chars = *at_char;
	*line = *at_line;
}

static void parse(void)
{
	GtkTextIter start, end;
	MD_PARSER parser = {0};
	Parse p = {0};
	gchar *text;
	gsize at_byte = 0;
	gint at_char = 0, at_line = 0;

	remove_tags();
	if (!markup)
		markup = g_array_new(FALSE, FALSE, sizeof(Markup));
	g_array_set_size(markup, 0);
	if (!enabled || !active)
		return;
	create_tags();
	gtk_text_buffer_get_bounds(buffer(), &start, &end);
	text = gtk_text_buffer_get_text(buffer(), &start, &end, FALSE);
	p.text = text;
	p.len = strlen(text);
	p.open = g_array_new(FALSE, FALSE, sizeof(OpenSpan));
	p.styled = g_array_new(FALSE, FALSE, sizeof(Styled));
	parser.flags = MD_DIALECT_GITHUB | MD_FLAG_HIGHLIGHT | MD_FLAG_LATEXMATHSPANS | MD_FLAG_WIKILINKS;
	parser.enter_block = enter_block;
	parser.leave_block = leave_block;
	parser.enter_span = enter_span;
	parser.leave_span = leave_span;
	parser.text = text_cb;
	md_parse(text, p.len, &parser, &p);

	for (guint i = 0; i < p.styled->len; i++) {
		Styled *s = &g_array_index(p.styled, Styled, i);
		gint a, b, line;
		to_chars(text, s->start, &at_byte, &at_char, &at_line, &a, &line);
		to_chars(text, s->end, &at_byte, &at_char, &at_line, &b, &line);
		gtk_text_buffer_get_iter_at_offset(buffer(), &start, a);
		gtk_text_buffer_get_iter_at_offset(buffer(), &end, b);
		gtk_text_buffer_apply_tag_by_name(buffer(), s->tag, &start, &end);
	}
	at_byte = 0, at_char = 0, at_line = 0;
	for (guint i = 0; i < markup->len; i++) { /* now in characters, with their lines */
		Markup *m = &g_array_index(markup, Markup, i);
		gint a, b, line;
		to_chars(text, m->start, &at_byte, &at_char, &at_line, &a, &m->line);
		to_chars(text, m->end, &at_byte, &at_char, &at_line, &b, &line);
		m->start = a;
		m->end = b;
	}
	apply_hidden();
	g_array_free(p.open, TRUE);
	g_array_free(p.styled, TRUE);
	g_free(text);
}

static gboolean cb_parse(gpointer data)
{
	(void)data;
	parse_id = 0;
	parse();
	return G_SOURCE_REMOVE;
}

static void cb_changed(GtkTextBuffer *b)
{
	(void)b;
	if (!enabled || !active)
		return;
	if (parse_id)
		g_source_remove(parse_id);
	parse_id = g_timeout_add(200, cb_parse, NULL);
}

/* The cursor went to another line: that line shows its markup, the one it left hides it. */
static void cb_mark_set(GtkTextBuffer *b, GtkTextIter *iter, GtkTextMark *mark)
{
	(void)iter;
	if (!enabled || !active || mark != gtk_text_buffer_get_insert(b) || cursor_line() == shown_line)
		return;
	if (parse_id) { /* edited since the last look: the places are out of date */
		g_source_remove(parse_id);
		parse_id = 0;
		parse();
	} else
		apply_hidden();
}

static void update(void)
{
	static gboolean connected;

	if (!connected) {
		g_signal_connect(G_OBJECT(buffer()), "changed", G_CALLBACK(cb_changed), NULL);
		g_signal_connect_after(G_OBJECT(buffer()), "mark-set", G_CALLBACK(cb_mark_set), NULL);
		connected = TRUE;
	}
	parse();
}

void mdlive_set_active(gboolean markdown)
{
	active = markdown;
	update();
}

void on_md_live(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	enabled = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdLive")));
	G_GNUC_END_IGNORE_DEPRECATIONS
	update();
}
