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
#include "highlight/highlight.h"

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
	if (p->heading && !p->heading_seen) { /* the heading's line styled; "## " before its text hidden */
		gsize line_start = at, line_end = at;
		gchar name[8];
		while (line_start > 0 && p->text[line_start - 1] != '\n')
			line_start--;
		while (line_end < p->len && p->text[line_end] != '\n')
			line_end++;
		g_snprintf(name, sizeof name, "live-h%d", p->heading);
		add_styled(p, line_start, line_end, g_intern_string(name));
		if (p->text[line_start + strspn(p->text + line_start, " ")] == '#')
			add_markup(p, line_start, at);
		else if (line_end < p->len) { /* Setext: the "===" or "---" line under it */
			gsize under = line_end + 1, under_end = under;
			while (under_end < p->len && p->text[under_end] != '\n')
				under_end++;
			add_styled(p, under, under_end, "live-marker");
		}
		p->heading_seen = TRUE;
	}
	return 0;
}

/* ---- blocks, line by line ---------------------------------------------------------------- */

static gboolean is_table_separator(const gchar *s, gsize n)
{
	gboolean dash = FALSE, pipe = FALSE;

	for (gsize i = 0; i < n; i++) {
		if (!strchr("|:- \t", s[i]))
			return FALSE;
		dash |= s[i] == '-';
		pipe |= s[i] == '|';
	}
	return dash && pipe;
}

/* Code blocks (monospace, a background, highlighted by language), tables (monospace, pipes
 * dimmed, the header bold), list and quote markers and task boxes dimmed, ticked tasks and quoted
 * text styled, rules and front matter dimmed. */
static void scan_lines(Parse *p)
{
	const gchar *t = p->text;
	gsize at = 0;
	gchar fence = 0;
	gsize fence_len = 0;
	hl_lang lang = HL_LANG_NONE;
	gint hl_state = 0, table_row = -1;
	gboolean prev_blank = TRUE;

	if (g_str_has_prefix(t, "---\n")) { /* front matter */
		const gchar *end = strstr(t + 4, "\n---");
		if (end && (!end[4] || end[4] == '\n')) {
			add_styled(p, 0, end + 4 - t, "live-marker");
			at = end + 4 - t + (end[4] ? 1 : 0);
		}
	}
	while (at < p->len) {
		gsize end = at, n, lead;
		const gchar *s;
		while (end < p->len && t[end] != '\n')
			end++;
		s = t + at;
		n = end - at;
		lead = strspn(s, " ");
		if (lead > n)
			lead = n;
		if (fence) { /* inside a code block */
			if (lead < 4 && n - lead >= fence_len && s[lead] == fence && strspn(s + lead, fence == '`' ? "`" : "~") >= fence_len) {
				add_styled(p, at, end, "live-fence");
				fence = 0;
			} else {
				hl_span spans[128];
				size_t count = hl_line(lang, s, n, &hl_state, spans, G_N_ELEMENTS(spans));
				add_styled(p, at, end < p->len ? end + 1 : end, "live-codeblock");
				for (size_t i = 0; i < count; i++) {
					gchar name[12];
					g_snprintf(name, sizeof name, "live-hl%d", spans[i].kind);
					add_styled(p, at + spans[i].start, at + spans[i].start + spans[i].length, g_intern_string(name));
				}
			}
		} else if (lead < 4 && n - lead >= 3 && (s[lead] == '`' || s[lead] == '~') && strspn(s + lead, s[lead] == '`' ? "`" : "~") >= 3) {
			gchar *info;
			fence = s[lead];
			fence_len = strspn(s + lead, fence == '`' ? "`" : "~");
			info = g_strndup(s + lead + fence_len, n - lead - fence_len);
			lang = *g_strstrip(info) ? hl_lang_from_name(info) /* none named: a "$ " session? */
				: hl_lang_guess(t + MIN(end + 1, p->len), p->len - MIN(end + 1, p->len));
			hl_state = 0;
			g_free(info);
			add_styled(p, at, end, "live-fence");
		} else if (n && memchr(s, '|', n)) { /* a table: a run of lines with pipes, the second a |---| */
			if (table_row < 0) {
				gsize next = end + 1, next_end = next;
				while (next_end < p->len && t[next_end] != '\n')
					next_end++;
				if (end < p->len && is_table_separator(t + next, next_end - next))
					table_row = 0;
			}
			if (table_row >= 0) {
				add_styled(p, at, end, table_row == 0 ? "live-table-head" : "live-table");
				for (gsize i = 0; i < n; i++)
					if (s[i] == '|' && (i == 0 || s[i - 1] != '\\'))
						add_styled(p, at + i, at + i + 1, "live-marker");
				if (table_row == 1)
					add_styled(p, at, end, "live-marker");
				table_row++;
			}
		} else {
			gsize i = lead;
			table_row = -1;
			if (n - lead >= 3 && strchr("-*_", s[lead]) && prev_blank) { /* a rule */
				gsize k = lead;
				while (k < n && (s[k] == s[lead] || s[k] == ' '))
					k++;
				if (k == n) {
					add_styled(p, at, end, "live-marker");
					i = n;
				}
			}
			while (i < n && s[i] == '>') { /* quote markers, nested too */
				gsize from = i++;
				while (i < n && s[i] == ' ')
					i++;
				add_styled(p, at + from, at + i, "live-marker");
				if (i == n || s[i] != '>')
					add_styled(p, at + i, end, "live-quote");
			}
			if (i < n) { /* a list marker, and a task's box */
				gsize m = i, digits = strspn(s + i, "0123456789");
				if (strchr("-*+", s[i]) && i + 1 < n && s[i + 1] == ' ')
					m = i + 2;
				else if (digits && digits < 10 && i + digits + 1 < n && (s[i + digits] == '.' || s[i + digits] == ')') && s[i + digits + 1] == ' ')
					m = i + digits + 2;
				if (m > i) {
					if (i >= 2) { /* nested: proportional spaces are narrow, so a margin as well */
						gchar name[16];
						g_snprintf(name, sizeof name, "live-indent%d", (gint)MIN(i / 2, 6));
						add_styled(p, at, end, g_intern_string(name));
					}
					add_styled(p, at + i, at + m, "live-marker");
					if (m + 3 <= n && s[m] == '[' && strchr(" xX", s[m + 1]) && s[m + 2] == ']') {
						add_styled(p, at + m, at + m + 3, "live-marker");
						if (s[m + 1] != ' ')
							add_styled(p, at + m + 3, end, "live-done");
					}
				}
			}
		}
		prev_blank = n == lead;
		at = end + 1;
	}
}

static const gchar *tag_names[] = {"live-h1", "live-h2", "live-h3", "live-h4", "live-h5", "live-h6",
	"live-bold", "live-italic", "live-strike", "live-code", "live-link", "live-marker", "live-quote",
	"live-done", "live-fence", "live-codeblock", "live-table", "live-table-head",
	"live-hl1", "live-hl2", "live-hl3", "live-hl4", "live-hl5", "live-hl6",
	"live-indent1", "live-indent2", "live-indent3", "live-indent4", "live-indent5", "live-indent6", "live-hidden"};

/* Later tags win: the code colors over the code block, the hidden markup over everything. */
static void create_tags(void)
{
	static const gdouble scale[] = {1.6, 1.4, 1.2, 1.1, 1.0, 1.0};
	GdkRGBA code_bg, dim, none = {0, 0, 0, 0};

	if (hidden)
		return;
	gdk_rgba_parse(&code_bg, "rgba(127,127,127,0.15)");
	gdk_rgba_parse(&dim, "rgba(127,127,127,0.85)");
	for (gint level = 1; level <= 6; level++) {
		gchar name[8];
		g_snprintf(name, sizeof name, "live-h%d", level);
		gtk_text_buffer_create_tag(buffer(), name, "weight", PANGO_WEIGHT_BOLD, "scale", scale[level - 1],
			"pixels-above-lines", level <= 2 ? 8 : 4, NULL);
	}
	gtk_text_buffer_create_tag(buffer(), "live-bold", "weight", PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-italic", "style", PANGO_STYLE_ITALIC, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-strike", "strikethrough", TRUE, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-code", "family", "Monospace", "background-rgba", &code_bg, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-link", "underline", PANGO_UNDERLINE_SINGLE, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-marker", "foreground-rgba", &dim, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-quote", "style", PANGO_STYLE_ITALIC, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-done", "strikethrough", TRUE, "foreground-rgba", &dim, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-fence", "family", "Monospace", "foreground-rgba", &dim,
		"paragraph-background-rgba", &code_bg, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-codeblock", "family", "Monospace", "paragraph-background-rgba", &code_bg,
		"wrap-mode", GTK_WRAP_NONE, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-table", "family", "Monospace", "wrap-mode", GTK_WRAP_NONE, NULL);
	gtk_text_buffer_create_tag(buffer(), "live-table-head", "family", "Monospace", "weight", PANGO_WEIGHT_BOLD,
		"wrap-mode", GTK_WRAP_NONE, NULL);
	for (gint kind = 1; kind <= 6; kind++) {
		gchar name[16];
		g_snprintf(name, sizeof name, "live-hl%d", kind);
		gtk_text_buffer_create_tag(buffer(), name, NULL);
		g_snprintf(name, sizeof name, "live-indent%d", kind);
		gtk_text_buffer_create_tag(buffer(), name, "left-margin", TEXT_PADDING + kind * 14, NULL); /* replaces the view's */
	}
	/* not "invisible": GTK leaves invisible text out of gtk_text_buffer_get_text(), and so out of
	 * the saved file; tiny and transparent instead, still there for saving, search and copying */
	hidden = gtk_text_buffer_create_tag(buffer(), "live-hidden", "scale", 0.04, "foreground-rgba", &none,
		"background-rgba", &none, NULL);
}

/* The code colors of the current color scheme (light, dark, mc), as the editor's. */
static void color_code_tags(void)
{
	GdkRGBA fg;

	for (gint kind = 1; kind <= 6; kind++) {
		gchar name[12];
		g_snprintf(name, sizeof name, "live-hl%d", kind);
		g_object_set(G_OBJECT(gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(buffer()), name)),
			"foreground", syntax_code_color(kind), NULL);
	}
	/* the rest of a code block in the text color, not the Markdown highlighting's code color */
	gtk_style_context_get_color(gtk_widget_get_style_context(pub->mw->view), GTK_STATE_FLAG_NORMAL, &fg);
	g_object_set(G_OBJECT(gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(buffer()), "live-codeblock")),
		"foreground-rgba", &fg, NULL);
}

static void remove_tags(void)
{
	GtkTextIter start, end;

	if (!hidden)
		return;
	gtk_text_buffer_get_bounds(buffer(), &start, &end);
	for (guint i = 0; i < G_N_ELEMENTS(tag_names); i++)
		gtk_text_buffer_remove_tag_by_name(buffer(), tag_names[i], &start, &end);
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
	{ /* front matter is not Markdown ("title: x" over "---" would be a heading) */
		const gchar *fm_end = g_str_has_prefix(text, "---\n") ? strstr(text + 4, "\n---") : NULL;
		gsize skip = fm_end && (!fm_end[4] || fm_end[4] == '\n') ? (gsize)(fm_end + 4 - text) : 0;
		md_parse(text + skip, p.len - skip, &parser, &p);
	}
	scan_lines(&p);
	color_code_tags();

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

/* Whether the editor shows its text in the interface's (proportional) font. */
gboolean mdlive_proportional(void)
{
	return enabled && active;
}

static void update(void)
{
	static gboolean connected, proportional;

	if (!connected) {
		g_signal_connect(G_OBJECT(buffer()), "changed", G_CALLBACK(cb_changed), NULL);
		g_signal_connect_after(G_OBJECT(buffer()), "mark-set", G_CALLBACK(cb_mark_set), NULL);
		connected = TRUE;
	}
	if (proportional != mdlive_proportional()) { /* code and tables keep a monospace font by tags */
		proportional = mdlive_proportional();
		set_text_font_by_name(pub->mw->view, (gchar *)font_get_editor());
		indent_refresh_tab_width(pub->mw->view);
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
