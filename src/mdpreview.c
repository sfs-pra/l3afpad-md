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
 * Format -> Preview: the Markdown document rendered into a read-only text view that takes the
 * place of the editor. Parsing is done by md4c (src/md4c, MIT) with GitHub extensions plus
 * footnotes, admonitions and ==highlight==; the callbacks below turn it into GtkTextTags.
 * Code blocks are colored by src/highlight. The preview follows edits after a short pause.
 */

#include <string.h>
#include <stdlib.h>
#include "l3afpad.h"
#include "md4c/md4c.h"
#include "highlight/highlight.h"

static GtkWidget *preview_sw, *preview_view;
static GtkTextBuffer *pbuf;
static gboolean shown;
static guint update_id;

/* ---- rendering state -------------------------------------------------------------------- */

typedef struct {
	gboolean ordered;
	guint number;
} ListLevel;

typedef struct {
	GSList *tags;            /* tags applied to inserted text, innermost first */
	GArray *lists;           /* ListLevel per open list */
	gint quote_depth;
	gboolean after_marker;   /* a list marker was just written: the item's first paragraph goes on its line */
	gboolean in_table, in_code;
	GPtrArray *table;        /* rows: GPtrArray of gchar* cells */
	GString *cell;
	GArray *aligns;          /* MD_ALIGN per column */
	gint header_rows;
	GString *code;
	gchar *code_lang;
	gint links;              /* for unique link tag names */
	gchar *dir;              /* directory of the file, for relative links */
} Render;

static GtkTextTag *tag(const gchar *name)
{
	return gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(pbuf), name);
}

static void insert(Render *r, const gchar *text, gssize len)
{
	GtkTextIter end, start;
	gint offset;

	if (r->in_table) {
		g_string_append_len(r->cell, text, len);
		return;
	}
	if (r->in_code) {
		g_string_append_len(r->code, text, len);
		return;
	}
	gtk_text_buffer_get_end_iter(pbuf, &end);
	offset = gtk_text_iter_get_offset(&end);
	gtk_text_buffer_insert(pbuf, &end, text, len);
	gtk_text_buffer_get_iter_at_offset(pbuf, &start, offset);
	gtk_text_buffer_get_end_iter(pbuf, &end);
	for (GSList *l = r->tags; l; l = l->next)
		gtk_text_buffer_apply_tag(pbuf, l->data, &start, &end);
}

static void insert_tagged(Render *r, const gchar *text, GtkTextTag *extra)
{
	r->tags = g_slist_prepend(r->tags, extra);
	insert(r, text, -1);
	r->tags = g_slist_remove(r->tags, extra);
}

static void push(Render *r, GtkTextTag *t) { r->tags = g_slist_prepend(r->tags, t); }
static void pop(Render *r, GtkTextTag *t) { r->tags = g_slist_remove(r->tags, t); }

/* Exactly one blank line before a block (nothing at the top of the document). */
static void block_gap(Render *r)
{
	GtkTextIter end, prev;
	gint newlines = 0;

	gtk_text_buffer_get_end_iter(pbuf, &end);
	if (gtk_text_iter_is_start(&end))
		return;
	prev = end;
	while (newlines < 2 && gtk_text_iter_backward_char(&prev) && gtk_text_iter_get_char(&prev) == '\n')
		newlines++;
	for (; newlines < 2; newlines++)
		insert(r, "\n", 1);
}

static void new_line(Render *r)
{
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(pbuf, &end);
	if (gtk_text_iter_get_line_offset(&end) != 0)
		insert(r, "\n", 1);
}

static GtkTextTag *indent_tag(gint depth)
{
	gchar name[16];
	GtkTextTag *t;

	g_snprintf(name, sizeof name, "indent%d", depth);
	if (!(t = tag(name)))
		t = gtk_text_buffer_create_tag(pbuf, name, "left-margin", 12 + depth * 24, "indent", depth ? -14 : 0, NULL);
	return t;
}

/* ---- tables and code ---------------------------------------------------------------------- */

static gint text_width(const gchar *s)
{
	gint width = 0;
	for (; *s; s = g_utf8_next_char(s)) {
		gunichar c = g_utf8_get_char(s);
		if (!g_unichar_iszerowidth(c))
			width += g_unichar_iswide(c) ? 2 : 1;
	}
	return width;
}

static void rule_line(GString *out, const gint *widths, gint cols, const gchar *l, const gchar *m, const gchar *x, const gchar *rgt)
{
	g_string_append(out, l);
	for (gint c = 0; c < cols; c++) {
		for (gint i = 0; i < widths[c] + 2; i++)
			g_string_append(out, m);
		g_string_append(out, c + 1 < cols ? x : rgt);
	}
	g_string_append_c(out, '\n');
}

/* The collected table as box-drawing text in a monospace font, like TermMark and leaf. */
static void render_table(Render *r)
{
	GPtrArray *rows = r->table;
	gint cols = 0, *widths;
	GString *out = g_string_new(NULL);

	for (guint i = 0; i < rows->len; i++)
		cols = MAX(cols, (gint)((GPtrArray *)rows->pdata[i])->len);
	if (!cols)
		return;
	widths = g_new0(gint, cols);
	for (guint i = 0; i < rows->len; i++) {
		GPtrArray *row = rows->pdata[i];
		for (guint c = 0; c < row->len; c++)
			widths[c] = MAX(widths[c], text_width(row->pdata[c]));
	}
	block_gap(r);
	push(r, tag("table")); /* monospace, so the box lines up */
	rule_line(out, widths, cols, "┌", "─", "┬", "┐");
	insert_tagged(r, out->str, tag("table-border"));
	for (guint i = 0; i < rows->len; i++) {
		GPtrArray *row = rows->pdata[i];
		gboolean head = (gint)i < r->header_rows;
		insert_tagged(r, "│", tag("table-border"));
		for (gint c = 0; c < cols; c++) {
			const gchar *cell = (guint)c < row->len ? row->pdata[c] : "";
			gint align = c < (gint)r->aligns->len ? g_array_index(r->aligns, gint, c) : MD_ALIGN_DEFAULT;
			gint pad = widths[c] - text_width(cell);
			gint left = align == MD_ALIGN_RIGHT ? pad : align == MD_ALIGN_CENTER ? pad / 2 : 0;
			gchar *text = g_strdup_printf(" %*s%s%*s ", left, "", cell, pad - left, "");
			if (head)
				insert_tagged(r, text, tag("bold"));
			else
				insert(r, text, -1);
			g_free(text);
			insert_tagged(r, "│", tag("table-border"));
		}
		insert(r, "\n", 1);
		g_string_truncate(out, 0);
		if ((gint)i + 1 == r->header_rows)
			rule_line(out, widths, cols, "╞", "═", "╪", "╡");
		else if (i + 1 < rows->len)
			rule_line(out, widths, cols, "├", "─", "┼", "┤");
		else
			rule_line(out, widths, cols, "└", "─", "┴", "┘");
		insert_tagged(r, out->str, tag("table-border"));
	}
	pop(r, tag("table"));
	g_free(widths);
	g_string_free(out, TRUE);
}

/* The collected code block, colored by the highlight module. */
static void render_code(Render *r)
{
	hl_lang lang = r->code_lang ? hl_lang_from_name(r->code_lang) : HL_LANG_NONE;
	gchar **lines;
	gint state = 0;
	gsize n;

	if (r->code->len && r->code->str[r->code->len - 1] == '\n')
		g_string_truncate(r->code, r->code->len - 1);
	lines = g_strsplit(r->code->str, "\n", -1);
	n = g_strv_length(lines);
	push(r, tag("code-block"));
	for (gsize i = 0; i < n; i++) {
		hl_span spans[256];
		size_t count = hl_line(lang, lines[i], strlen(lines[i]), &state, spans, G_N_ELEMENTS(spans));
		size_t at = 0;
		for (size_t s = 0; s < count; s++) {
			gchar name[8];
			insert(r, lines[i] + at, spans[s].start - at);
			g_snprintf(name, sizeof name, "hl%d", spans[s].kind);
			r->tags = g_slist_prepend(r->tags, tag(name));
			insert(r, lines[i] + spans[s].start, spans[s].length);
			r->tags = g_slist_remove(r->tags, tag(name));
			at = spans[s].start + spans[s].length;
		}
		insert(r, lines[i] + at, -1);
		if (i + 1 < n)
			insert(r, "\n", 1);
	}
	pop(r, tag("code-block"));
	g_strfreev(lines);
}

/* ---- md4c callbacks ------------------------------------------------------------------------ */

static gchar *attr(const MD_ATTRIBUTE *a)
{
	return g_strndup(a->text, a->size);
}

static int enter_block(MD_BLOCKTYPE type, void *detail, void *data)
{
	Render *r = data;
	static const gchar *admonitions[][2] = {
		{"note", "ℹ Note"}, {"tip", "💡 Tip"}, {"important", "❗ Important"},
		{"warning", "⚠ Warning"}, {"caution", "⛔ Caution"}};

	switch (type) {
	case MD_BLOCK_H: {
		gchar name[4];
		g_snprintf(name, sizeof name, "h%u", ((MD_BLOCK_H_DETAIL *)detail)->level);
		block_gap(r);
		push(r, tag(name));
		break;
	}
	case MD_BLOCK_P:
		if (r->after_marker) { /* "• text" on one line */
			r->after_marker = FALSE;
			break;
		}
		block_gap(r);
		break;
	case MD_BLOCK_QUOTE:
		block_gap(r);
		r->quote_depth++;
		push(r, tag("quote"));
		push(r, indent_tag(r->lists->len + r->quote_depth));
		break;
	case MD_BLOCK_UL:
	case MD_BLOCK_OL: {
		ListLevel level = {type == MD_BLOCK_OL, type == MD_BLOCK_OL ? ((MD_BLOCK_OL_DETAIL *)detail)->start : 0};
		if (!r->lists->len)
			block_gap(r);
		g_array_append_val(r->lists, level);
		push(r, indent_tag(r->lists->len + r->quote_depth));
		break;
	}
	case MD_BLOCK_LI: {
		MD_BLOCK_LI_DETAIL *li = detail;
		ListLevel *level = &g_array_index(r->lists, ListLevel, r->lists->len - 1);
		gchar *marker;
		new_line(r);
		r->after_marker = TRUE;
		if (li->is_task)
			marker = g_strdup(li->task_mark == ' ' ? "☐ " : "☑ ");
		else if (level->ordered)
			marker = g_strdup_printf("%u. ", level->number++);
		else
			marker = g_strdup(r->lists->len % 2 ? "• " : "◦ ");
		insert_tagged(r, marker, tag("marker"));
		g_free(marker);
		break;
	}
	case MD_BLOCK_HR:
		block_gap(r);
		insert_tagged(r, "────────────────────────────────────────", tag("rule"));
		break;
	case MD_BLOCK_CODE: {
		MD_BLOCK_CODE_DETAIL *code = detail;
		block_gap(r);
		r->in_code = TRUE;
		r->code = g_string_new(NULL);
		r->code_lang = code->lang.size ? attr(&code->lang) : NULL;
		break;
	}
	case MD_BLOCK_HTML:
		block_gap(r);
		push(r, tag("html"));
		break;
	case MD_BLOCK_TABLE:
		r->in_table = TRUE;
		r->table = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
		r->aligns = g_array_new(FALSE, TRUE, sizeof(gint));
		r->header_rows = ((MD_BLOCK_TABLE_DETAIL *)detail)->head_row_count;
		break;
	case MD_BLOCK_TR:
		g_ptr_array_add(r->table, g_ptr_array_new_with_free_func(g_free));
		break;
	case MD_BLOCK_TH:
	case MD_BLOCK_TD: {
		GPtrArray *row = r->table->pdata[r->table->len - 1];
		gint align = ((MD_BLOCK_TD_DETAIL *)detail)->align;
		if (r->aligns->len < row->len + 1)
			g_array_append_val(r->aligns, align);
		r->cell = g_string_new(NULL);
		break;
	}
	case MD_BLOCK_FOOTNOTE_DEF_SECTION:
		block_gap(r);
		insert_tagged(r, "────────────────────────────────────────\n", tag("rule"));
		insert_tagged(r, _("Notes"), tag("h4"));
		break;
	case MD_BLOCK_FOOTNOTE_DEF: {
		gchar *mark = g_strdup_printf("%u. ", ((MD_BLOCK_FOOTNOTE_DEF_DETAIL *)detail)->id);
		new_line(r);
		insert_tagged(r, mark, tag("marker"));
		g_free(mark);
		r->after_marker = TRUE;
		g_array_append_val(r->lists, ((ListLevel){FALSE, 0})); /* indented like a list item */
		break;
	}
	case MD_BLOCK_ADMONITION: {
		gchar *type_name = attr(&((MD_BLOCK_ADMONITION_DETAIL *)detail)->type);
		const gchar *title = type_name;
		for (guint i = 0; i < G_N_ELEMENTS(admonitions); i++)
			if (g_ascii_strcasecmp(type_name, admonitions[i][0]) == 0)
				title = admonitions[i][1];
		block_gap(r);
		r->quote_depth++;
		push(r, indent_tag(r->lists->len + r->quote_depth));
		insert_tagged(r, title, tag("admonition"));
		insert(r, "\n", 1);
		r->after_marker = TRUE; /* the text follows on the next line, without a gap */
		g_free(type_name);
		break;
	}
	default:
		break;
	}
	return 0;
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *data)
{
	Render *r = data;
	(void)detail;

	switch (type) {
	case MD_BLOCK_H: {
		gchar name[4];
		g_snprintf(name, sizeof name, "h%u", ((MD_BLOCK_H_DETAIL *)detail)->level);
		pop(r, tag(name));
		break;
	}
	case MD_BLOCK_QUOTE:
		pop(r, indent_tag(r->lists->len + r->quote_depth));
		pop(r, tag("quote"));
		r->quote_depth--;
		break;
	case MD_BLOCK_UL:
	case MD_BLOCK_OL:
		pop(r, indent_tag(r->lists->len + r->quote_depth));
		g_array_set_size(r->lists, r->lists->len - 1);
		break;
	case MD_BLOCK_LI:
		r->after_marker = FALSE;
		break;
	case MD_BLOCK_CODE:
		r->in_code = FALSE;
		render_code(r);
		g_string_free(r->code, TRUE);
		g_free(r->code_lang);
		r->code_lang = NULL;
		break;
	case MD_BLOCK_HTML:
		pop(r, tag("html"));
		break;
	case MD_BLOCK_TH:
	case MD_BLOCK_TD:
		g_ptr_array_add(r->table->pdata[r->table->len - 1], g_strstrip(g_string_free(r->cell, FALSE)));
		r->cell = NULL;
		break;
	case MD_BLOCK_TABLE:
		r->in_table = FALSE;
		render_table(r);
		g_ptr_array_unref(r->table);
		g_array_free(r->aligns, TRUE);
		break;
	case MD_BLOCK_FOOTNOTE_DEF:
		g_array_set_size(r->lists, r->lists->len - 1);
		break;
	case MD_BLOCK_ADMONITION:
		pop(r, indent_tag(r->lists->len + r->quote_depth));
		r->quote_depth--;
		break;
	default:
		break;
	}
	return 0;
}

/* A tag for one link, carrying its target ("href" data) for clicks. */
static GtkTextTag *link_tag(Render *r, const MD_ATTRIBUTE *href)
{
	gchar name[24];
	gchar *target = attr(href);
	GtkTextTag *t;

	g_snprintf(name, sizeof name, "link%d", r->links++);
	t = gtk_text_buffer_create_tag(pbuf, name, NULL);
	if (!strstr(target, "://") && !g_str_has_prefix(target, "mailto:") && target[0] != '#' && r->dir) {
		gchar *path = g_build_filename(r->dir, target, NULL); /* relative to the Markdown file */
		g_free(target);
		target = g_filename_to_uri(path, NULL, NULL);
		g_free(path);
	}
	g_object_set_data_full(G_OBJECT(t), "href", target, g_free);
	return t;
}

static int enter_span(MD_SPANTYPE type, void *detail, void *data)
{
	Render *r = data;

	switch (type) {
	case MD_SPAN_EM: push(r, tag("italic")); break;
	case MD_SPAN_STRONG: push(r, tag("bold")); break;
	case MD_SPAN_DEL: push(r, tag("strike")); break;
	case MD_SPAN_U:
	case MD_SPAN_INS: push(r, tag("underline")); break;
	case MD_SPAN_CODE:
	case MD_SPAN_LATEXMATH:
	case MD_SPAN_LATEXMATH_DISPLAY: push(r, tag("code")); break;
	case MD_SPAN_MARK: push(r, tag("mark")); break;
	case MD_SPAN_SUPERSCRIPT: push(r, tag("sup")); break;
	case MD_SPAN_SUBSCRIPT: push(r, tag("sub")); break;
	case MD_SPAN_WIKILINK: push(r, tag("link")); break;
	case MD_SPAN_A:
		push(r, tag("link"));
		push(r, link_tag(r, &((MD_SPAN_A_DETAIL *)detail)->href));
		break;
	case MD_SPAN_IMG:
		push(r, tag("link"));
		push(r, link_tag(r, &((MD_SPAN_IMG_DETAIL *)detail)->src));
		insert(r, "🖼 ", -1);
		break;
	case MD_SPAN_FOOTNOTE_REF: {
		gchar *ref = g_strdup_printf("[%u]", ((MD_SPAN_FOOTNOTE_REF_DETAIL *)detail)->id);
		insert_tagged(r, ref, tag("sup"));
		g_free(ref);
		break;
	}
	default:
		break;
	}
	return 0;
}

static int leave_span(MD_SPANTYPE type, void *detail, void *data)
{
	Render *r = data;
	(void)detail;

	switch (type) {
	case MD_SPAN_EM: pop(r, tag("italic")); break;
	case MD_SPAN_STRONG: pop(r, tag("bold")); break;
	case MD_SPAN_DEL: pop(r, tag("strike")); break;
	case MD_SPAN_U:
	case MD_SPAN_INS: pop(r, tag("underline")); break;
	case MD_SPAN_CODE:
	case MD_SPAN_LATEXMATH:
	case MD_SPAN_LATEXMATH_DISPLAY: pop(r, tag("code")); break;
	case MD_SPAN_MARK: pop(r, tag("mark")); break;
	case MD_SPAN_SUPERSCRIPT: pop(r, tag("sup")); break;
	case MD_SPAN_SUBSCRIPT: pop(r, tag("sub")); break;
	case MD_SPAN_WIKILINK: pop(r, tag("link")); break;
	case MD_SPAN_A:
	case MD_SPAN_IMG:
		r->tags = g_slist_delete_link(r->tags, r->tags); /* the link's own tag */
		pop(r, tag("link"));
		break;
	default:
		break;
	}
	return 0;
}

/* &amp; and friends; md4c passes entities through verbatim. */
static void insert_entity(Render *r, const gchar *text, gsize size)
{
	static const gchar *named[][2] = {
		{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"},
		{"&nbsp;", "\xc2\xa0"}, {"&copy;", "©"}, {"&reg;", "®"}, {"&trade;", "™"}, {"&mdash;", "—"},
		{"&ndash;", "–"}, {"&hellip;", "…"}, {"&laquo;", "«"}, {"&raquo;", "»"}, {"&deg;", "°"},
		{"&times;", "×"}, {"&middot;", "·"}, {"&bull;", "•"}, {"&euro;", "€"}, {"&rarr;", "→"}};
	gchar buf[8];

	if (size > 3 && text[1] == '#') {
		gunichar c = text[2] == 'x' || text[2] == 'X' ? strtoul(text + 3, NULL, 16) : strtoul(text + 2, NULL, 10);
		if (g_unichar_validate(c) && c) {
			insert(r, buf, g_unichar_to_utf8(c, buf));
			return;
		}
	}
	for (guint i = 0; i < G_N_ELEMENTS(named); i++)
		if (strlen(named[i][0]) == size && strncmp(text, named[i][0], size) == 0) {
			insert(r, named[i][1], -1);
			return;
		}
	insert(r, text, size);
}

static int text_cb(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *data)
{
	Render *r = data;

	switch (type) {
	case MD_TEXT_NULLCHAR: insert(r, "\xef\xbf\xbd", -1); break;
	case MD_TEXT_BR: insert(r, r->in_table ? " " : "\n", 1); break;
	case MD_TEXT_SOFTBR: insert(r, " ", 1); break;
	case MD_TEXT_ENTITY: insert_entity(r, text, size); break;
	case MD_TEXT_HTML:
		if (g_ascii_strncasecmp(text, "<br", 3) == 0)
			insert(r, "\n", 1);
		else if (!r->in_table && g_slist_find(r->tags, tag("html")))
			insert(r, text, size); /* raw HTML blocks are shown dimmed; inline tags are dropped */
		break;
	default: insert(r, text, size); break;
	}
	return 0;
}

/* "---" ... "---" at the very top: shown as a key/value table, like TermMark; returns its length. */
static gsize front_matter(Render *r, const gchar *text)
{
	const gchar *end;
	gchar **lines, *block;

	if (!g_str_has_prefix(text, "---\n") || !(end = strstr(text + 4, "\n---")) || (end[4] && end[4] != '\n'))
		return 0;
	block = g_strndup(text + 4, end - text - 4);
	lines = g_strsplit(block, "\n", -1);
	g_free(block);
	r->in_table = TRUE;
	r->table = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
	r->aligns = g_array_new(FALSE, TRUE, sizeof(gint));
	r->header_rows = 0;
	for (gchar **l = lines; *l; l++) {
		gchar *colon = strchr(*l, ':');
		GPtrArray *row;
		if (!colon || **l == ' ' || **l == '#')
			continue;
		row = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(row, g_strstrip(g_strndup(*l, colon - *l)));
		g_ptr_array_add(row, g_strstrip(g_strdup(colon + 1)));
		g_ptr_array_add(r->table, row);
	}
	r->in_table = FALSE;
	if (r->table->len)
		render_table(r);
	g_ptr_array_unref(r->table);
	g_array_free(r->aligns, TRUE);
	g_strfreev(lines);
	return end + 4 - text;
}

static void collect_link_tags(GtkTextTag *t, gpointer data)
{
	if (g_object_get_data(G_OBJECT(t), "href"))
		*(GSList **)data = g_slist_prepend(*(GSList **)data, t);
}

static void render(void)
{
	GtkTextIter start, end;
	GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(preview_sw));
	gdouble position = gtk_adjustment_get_value(adj);
	Render r = {0};
	MD_PARSER parser = {0};
	gchar *text;
	gsize skip;
	GSList *old_links = NULL;

	gtk_text_buffer_get_bounds(pub->mw->buffer, &start, &end);
	text = gtk_text_buffer_get_text(pub->mw->buffer, &start, &end, FALSE);
	gtk_text_buffer_set_text(pbuf, "", 0);
	r.lists = g_array_new(FALSE, TRUE, sizeof(ListLevel));
	r.dir = pub->fi->filename ? g_path_get_dirname(pub->fi->filename) : NULL;
	gtk_text_tag_table_foreach(gtk_text_buffer_get_tag_table(pbuf), collect_link_tags, &old_links);
	for (GSList *l = old_links; l; l = l->next) /* the links of the previous rendering */
		gtk_text_tag_table_remove(gtk_text_buffer_get_tag_table(pbuf), l->data);
	g_slist_free(old_links);
	skip = front_matter(&r, text);

	parser.flags = MD_DIALECT_GITHUB | MD_FLAG_HIGHLIGHT | MD_FLAG_LATEXMATHSPANS | MD_FLAG_WIKILINKS;
	parser.enter_block = enter_block;
	parser.leave_block = leave_block;
	parser.enter_span = enter_span;
	parser.leave_span = leave_span;
	parser.text = text_cb;
	md_parse(text + skip, strlen(text + skip), &parser, &r);

	g_array_free(r.lists, TRUE);
	g_slist_free(r.tags);
	g_free(r.dir);
	g_free(text);
	gtk_adjustment_set_value(adj, position); /* keep the place after an edit */
}

/* ---- view -------------------------------------------------------------------------------- */

/* Opens a clicked link in the default application. */
static gboolean cb_tag_event(GtkTextTag *t, GObject *object, GdkEvent *event, GtkTextIter *iter)
{
	const gchar *href = g_object_get_data(G_OBJECT(t), "href");
	(void)object, (void)iter;

	if (!href || event->type != GDK_BUTTON_RELEASE || event->button.button != 1 || href[0] == '#')
		return FALSE;
	if (gtk_text_buffer_get_has_selection(pbuf))
		return FALSE; /* the click ended a selection */
	gtk_show_uri_on_window(GTK_WINDOW(pub->mw->window), href, GDK_CURRENT_TIME, NULL);
	return TRUE;
}

static void cb_tag_added(GtkTextTagTable *table, GtkTextTag *t)
{
	(void)table;
	g_signal_connect(G_OBJECT(t), "event", G_CALLBACK(cb_tag_event), NULL);
}

static void create_tags(void)
{
	GdkRGBA fg;
	gboolean dark;
	/* code colors as in the editor: Atom One Light, or base16-ocean on dark themes */
	static const gchar *light[] = {NULL, "#a626a4", "#50a14f", "#a0a1a7", "#986801", "#e45649", "#4078f2"};
	static const gchar *darkc[] = {NULL, "#b48ead", "#a3be8c", "#65737e", "#d08770", "#bf616a", "#8fa1b3"};
	static const gdouble scale[] = {1.8, 1.5, 1.3, 1.15, 1.0, 1.0};

	gtk_style_context_get_color(gtk_widget_get_style_context(preview_view), GTK_STATE_FLAG_NORMAL, &fg);
	dark = 0.299 * fg.red + 0.587 * fg.green + 0.114 * fg.blue > 0.5;
	for (gint level = 1; level <= 6; level++) {
		gchar name[4];
		g_snprintf(name, sizeof name, "h%d", level);
		gtk_text_buffer_create_tag(pbuf, name, "weight", PANGO_WEIGHT_BOLD, "scale", scale[level - 1],
			"pixels-below-lines", level <= 2 ? 6 : 2, NULL);
	}
	gtk_text_buffer_create_tag(pbuf, "bold", "weight", PANGO_WEIGHT_BOLD, NULL);
	gtk_text_buffer_create_tag(pbuf, "italic", "style", PANGO_STYLE_ITALIC, NULL);
	gtk_text_buffer_create_tag(pbuf, "strike", "strikethrough", TRUE, NULL);
	gtk_text_buffer_create_tag(pbuf, "underline", "underline", PANGO_UNDERLINE_SINGLE, NULL);
	gtk_text_buffer_create_tag(pbuf, "code", "family", "Monospace",
		"background", dark ? "#3a3a3a" : "#ececec", NULL);
	gtk_text_buffer_create_tag(pbuf, "code-block", "family", "Monospace", "wrap-mode", GTK_WRAP_NONE,
		"paragraph-background", dark ? "#2b303b" : "#f4f4f4", "left-margin", 20, NULL);
	gtk_text_buffer_create_tag(pbuf, "html", "family", "Monospace", "foreground", dark ? "#8a8a8a" : "#777777", NULL);
	gtk_text_buffer_create_tag(pbuf, "mark", "background", dark ? "#6b5a10" : "#fff59d", NULL);
	gtk_text_buffer_create_tag(pbuf, "sup", "rise", 4 * PANGO_SCALE, "scale", PANGO_SCALE_SMALL, NULL);
	gtk_text_buffer_create_tag(pbuf, "sub", "rise", -3 * PANGO_SCALE, "scale", PANGO_SCALE_SMALL, NULL);
	gtk_text_buffer_create_tag(pbuf, "link", "foreground", dark ? "#8ab4f8" : "#1a5fb4",
		"underline", PANGO_UNDERLINE_SINGLE, NULL);
	gtk_text_buffer_create_tag(pbuf, "quote", "style", PANGO_STYLE_ITALIC, "foreground", dark ? "#a0a0b8" : "#5e5e78", NULL);
	gtk_text_buffer_create_tag(pbuf, "marker", "foreground", dark ? "#5fc894" : "#2e8b57", NULL);
	gtk_text_buffer_create_tag(pbuf, "rule", "foreground", dark ? "#555555" : "#bbbbbb", NULL);
	gtk_text_buffer_create_tag(pbuf, "admonition", "weight", PANGO_WEIGHT_BOLD, "foreground", dark ? "#8ab4f8" : "#1a5fb4", NULL);
	gtk_text_buffer_create_tag(pbuf, "table", "family", "Monospace", "wrap-mode", GTK_WRAP_NONE,
		"pixels-below-lines", 0, "pixels-above-lines", 0, NULL);
	gtk_text_buffer_create_tag(pbuf, "table-border", "foreground", dark ? "#6b7394" : "#9aa0b4", NULL);
	for (gint kind = HL_KEYWORD; kind <= HL_FUNCTION; kind++) {
		gchar name[8];
		g_snprintf(name, sizeof name, "hl%d", kind);
		gtk_text_buffer_create_tag(pbuf, name, "foreground", dark ? darkc[kind] : light[kind], NULL);
	}
}

/* Builds the hidden preview next to the editor's scrolled window. */
GtkWidget *mdpreview_create(void)
{
	preview_view = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(preview_view), FALSE);
	gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(preview_view), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(preview_view), GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(preview_view), 16);
	gtk_text_view_set_right_margin(GTK_TEXT_VIEW(preview_view), 16);
	gtk_text_view_set_top_margin(GTK_TEXT_VIEW(preview_view), 12);
	gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(preview_view), 12);
	gtk_text_view_set_pixels_below_lines(GTK_TEXT_VIEW(preview_view), 2);
	pbuf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(preview_view));
	g_signal_connect(G_OBJECT(gtk_text_buffer_get_tag_table(pbuf)), "tag-added", G_CALLBACK(cb_tag_added), NULL);

	preview_sw = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_hexpand(preview_sw, TRUE);
	gtk_widget_set_vexpand(preview_sw, TRUE);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(preview_sw), GTK_SHADOW_IN);
	gtk_container_add(GTK_CONTAINER(preview_sw), preview_view);
	gtk_widget_show(preview_view);
	gtk_widget_set_no_show_all(preview_sw, TRUE);
	return preview_sw;
}

static gboolean cb_update(gpointer data)
{
	(void)data;
	update_id = 0;
	if (shown)
		render();
	return G_SOURCE_REMOVE;
}

static void cb_changed(GtkTextBuffer *buffer)
{
	(void)buffer;
	if (shown) {
		if (update_id)
			g_source_remove(update_id);
		update_id = g_timeout_add(300, cb_update, NULL);
	}
}

/* Shows the preview instead of the editor, or back. Keeps the Format -> Preview toggle in step. */
void mdpreview_show(gboolean on)
{
	static gboolean connected;
	GtkWidget *editor_sw = gtk_widget_get_parent(pub->mw->view);
	GtkToggleAction *action;

	if (!connected) {
		g_signal_connect(G_OBJECT(pub->mw->buffer), "changed", G_CALLBACK(cb_changed), NULL);
		create_tags();
		connected = TRUE;
	}
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	action = GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Format/MdPreview"));
	if (gtk_toggle_action_get_active(action) != on) {
		gtk_toggle_action_set_active(action, on); /* comes back here through on_md_preview */
		return;
	}
	G_GNUC_END_IGNORE_DEPRECATIONS
	if (on == shown)
		return;
	shown = on;
	if (on) {
		render();
		gtk_widget_hide(editor_sw);
		gtk_widget_show(preview_sw);
		gtk_widget_grab_focus(preview_view);
	} else {
		gtk_widget_hide(preview_sw);
		gtk_widget_show(editor_sw);
		gtk_widget_grab_focus(pub->mw->view);
	}
}

void on_md_preview(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	mdpreview_show(gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Format/MdPreview"))));
	G_GNUC_END_IGNORE_DEPRECATIONS
}
