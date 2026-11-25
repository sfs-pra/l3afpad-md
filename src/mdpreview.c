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
#include <glib/gstdio.h>
#include "l3afpad.h"
#include "md4c/md4c.h"
#include "highlight/highlight.h"

static GtkWidget *preview_sw, *preview_view;
static GtkTextBuffer *pbuf;
static gboolean shown;       /* the preview is on the screen */
static gboolean active;      /* the file is Markdown */
static gboolean replace;     /* Format -> Preview: the preview instead of the editor */
static gboolean split;       /* Format -> Split View: the editor and the preview side by side */
static gboolean below;       /* Split Layout -> Preview Below, else on the right */
static gint split_permille = 500; /* the editor's share of the split, remembered */
static gboolean place_divider;    /* split_permille is to be applied at the next allocation */
static guint follow_id;
static void mark_current(void);
static void go_to_anchor(const gchar *href);
static gboolean cb_preview_click(GtkWidget *widget, GdkEventButton *event);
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
	gboolean in_comment;     /* in an HTML comment: <!-- .. --> over lines */
	GPtrArray *table;        /* rows: GPtrArray of gchar* cells */
	GString *cell;
	GArray *aligns;          /* MD_ALIGN per column */
	gint header_rows;
	GString *code;
	gchar *code_lang;
	gint links;              /* for unique link tag names */
	gchar *dir;              /* directory of the file, for relative links */
	const gchar *source;     /* the whole document: text pointers from md4c point into it */
	gsize source_len;
	guint images;            /* per open image, innermost in bit 0: shown as a picture */
	gint hide_text;          /* inside pictures: their alt text is not shown */
	GArray *line_source;     /* in a table or code block: source byte of each row or line */
	GString *heading;        /* the text of the heading being read */
	gint heading_at;         /* where it starts in the preview */
	GHashTable *slugs;       /* anchors used so far, for "-1", "-2" on repeated headings */
} Render;

/* The headings of the preview, for links to "#anchor". */
typedef struct {
	gchar *slug;
	gint preview;
} Heading;
static GArray *headings;

/* Where pieces of the source ended up in the preview, to open the preview at the cursor. */
typedef struct {
	gsize source;            /* byte in the document */
	gint preview;            /* character offset in the preview */
} Position;
static GArray *positions;
static gint rendered_width;  /* view width the tables were fitted to */
static gint mc_colors;       /* MC_COLORS_* */

static GtkTextTag *tag(const gchar *name)
{
	return gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(pbuf), name);
}

static void insert(Render *r, const gchar *text, gssize len)
{
	GtkTextIter end, start;
	gint offset;

	if (r->hide_text)
		return;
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

/* A picture at the end, with the current tags (a link: clicking it opens the image). */
static void insert_pixbuf(Render *r, GdkPixbuf *image)
{
	GtkTextIter end, start;
	gint offset;

	gtk_text_buffer_get_end_iter(pbuf, &end);
	offset = gtk_text_iter_get_offset(&end);
	gtk_text_buffer_insert_pixbuf(pbuf, &end, image);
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

/* The preview's width in pixels (the editor's before it is shown); tables and pictures fitted
 * to it are redone when it changes. */
static gint preview_width(void)
{
	GtkWidget *w = gtk_widget_get_allocated_width(preview_view) > 1 ? preview_view : pub->mw->view;

	rendered_width = gtk_widget_get_allocated_width(w);
	return rendered_width;
}

/* How many monospace characters fit across the preview. */
static gint preview_columns(void)
{
	PangoContext *ctx = gtk_widget_get_pango_context(preview_view);
	PangoFontDescription *font = pango_font_description_copy(pango_context_get_font_description(ctx));
	PangoLayout *layout = pango_layout_new(ctx);
	gint width, px;

	pango_font_description_set_family(font, "Monospace");
	pango_layout_set_font_description(layout, font);
	pango_layout_set_text(layout, "──────────", -1);
	pango_layout_get_pixel_size(layout, &px, NULL);
	g_object_unref(layout);
	pango_font_description_free(font);
	width = preview_width() - 32 - 24; /* view margins, a little room for list indents */
	return MAX(20, width * 10 / MAX(px, 1));
}

/* A local image for the preview, no wider than the preview and no taller than 600 pixels (never
 * enlarged); NULL for remote or unreadable images. Kept while the file and the width stay. */
static GdkPixbuf *load_image(Render *r, const gchar *src)
{
	static GHashTable *cache;
	gchar *path = NULL, *key;
	GdkPixbuf *image;
	GStatBuf st;
	gint w, h, max_w = preview_width() - 32 - 48;

	if (g_str_has_prefix(src, "file://"))
		path = g_filename_from_uri(src, NULL, NULL);
	else if (!strstr(src, "://") && !g_str_has_prefix(src, "data:"))
		path = g_path_is_absolute(src) || !r->dir ? g_strdup(src) : g_build_filename(r->dir, src, NULL);
	if (path && g_stat(path, &st) != 0) { /* "my%20pic.png" */
		gchar *plain = g_uri_unescape_string(path, NULL);
		g_free(path);
		path = plain;
	}
	if (!path || g_stat(path, &st) != 0 || !gdk_pixbuf_get_file_info(path, &w, &h) || w <= 0 || h <= 0) {
		g_free(path);
		return NULL;
	}
	if (!cache)
		cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
	key = g_strdup_printf("%s\n%d\n%ld", path, max_w, (long)st.st_mtime);
	if ((image = g_hash_table_lookup(cache, key))) {
		g_free(key);
		g_free(path);
		return g_object_ref(image);
	}
	if (w > max_w) {
		h = MAX(1, h * max_w / w);
		w = MAX(1, max_w);
	}
	if (h > 600) {
		w = MAX(1, w * 600 / h);
		h = 600;
	}
	image = gdk_pixbuf_new_from_file_at_scale(path, w, h, TRUE, NULL);
	if (image) {
		if (g_hash_table_size(cache) > 64)
			g_hash_table_remove_all(cache); /* shortcut: no LRU, the cache only saves reloading on edits */
		g_hash_table_insert(cache, key, g_object_ref(image));
	} else
		g_free(key);
	g_free(path);
	return image;
}

/* A cell's text in lines of at most `width` columns, broken at spaces (long words are cut). */
static GPtrArray *wrap_cell(const gchar *text, gint width)
{
	GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
	gchar **words = g_strsplit(text, " ", -1);
	GString *line = g_string_new(NULL);
	gint used = 0;

	for (gchar **w = words; *w; w++) {
		gint ww = text_width(*w);
		if (!**w)
			continue;
		if (used && used + 1 + ww > width) {
			g_ptr_array_add(lines, g_string_free(line, FALSE));
			line = g_string_new(NULL);
			used = 0;
		}
		if (used) {
			g_string_append_c(line, ' ');
			used++;
		}
		for (const gchar *p = *w; *p; p = g_utf8_next_char(p)) { /* cut words longer than a line */
			gunichar c = g_utf8_get_char(p);
			gint cw = g_unichar_iswide(c) ? 2 : g_unichar_iszerowidth(c) ? 0 : 1;
			if (used + cw > width && used) {
				g_ptr_array_add(lines, g_string_free(line, FALSE));
				line = g_string_new(NULL);
				used = 0;
			}
			g_string_append_unichar(line, c);
			used += cw;
		}
	}
	g_ptr_array_add(lines, g_string_free(line, FALSE));
	g_strfreev(words);
	return lines;
}

/* Where row or line `i` of the table or code block being laid out starts in the preview. */
static void place_line(Render *r, guint i)
{
	if (r->line_source && i < r->line_source->len) {
		Position p = {g_array_index(r->line_source, gsize, i), gtk_text_buffer_get_char_count(pbuf)};
		g_array_append_val(positions, p);
	}
}

/* The collected table as box-drawing text in a monospace font, like TermMark and leaf. Wider than
 * the window, the widest columns are narrowed (first down to their longest word) and the cells
 * wrapped; the preview is redone when the window width changes. */
static void render_table(Render *r)
{
	GPtrArray *rows = r->table;
	gint cols = 0, *widths, *mins, avail;
	GString *out = g_string_new(NULL);

	for (guint i = 0; i < rows->len; i++)
		cols = MAX(cols, (gint)((GPtrArray *)rows->pdata[i])->len);
	if (!cols)
		return;
	widths = g_new0(gint, cols);
	mins = g_new0(gint, cols);
	for (guint i = 0; i < rows->len; i++) {
		GPtrArray *row = rows->pdata[i];
		for (guint c = 0; c < row->len; c++) {
			gchar **words = g_strsplit(row->pdata[c], " ", -1);
			widths[c] = MAX(widths[c], text_width(row->pdata[c]));
			for (gchar **w = words; *w; w++)
				mins[c] = MAX(mins[c], MIN(text_width(*w), 12));
			g_strfreev(words);
		}
	}
	avail = preview_columns() - (3 * cols + 1);
	for (gint pass = 0; pass < 2; pass++) { /* shrink the widest column, above its minimum, then above 1 */
		for (;;) {
			gint total = 0, best = -1;
			for (gint c = 0; c < cols; c++) {
				total += widths[c];
				if (widths[c] > (pass ? 1 : MAX(mins[c], 1)) && (best < 0 || widths[c] > widths[best]))
					best = c;
			}
			if (total <= avail || best < 0)
				break;
			widths[best]--;
		}
	}

	block_gap(r);
	push(r, tag("table")); /* monospace, so the box lines up */
	rule_line(out, widths, cols, "┌", "─", "┬", "┐");
	insert_tagged(r, out->str, tag("table-border"));
	for (guint i = 0; i < rows->len; i++) {
		GPtrArray *row = rows->pdata[i], **wrapped = g_new0(GPtrArray *, cols);
		gboolean head = (gint)i < r->header_rows;
		guint height = 1;
		for (gint c = 0; c < cols; c++) {
			wrapped[c] = wrap_cell((guint)c < row->len ? row->pdata[c] : "", widths[c]);
			height = MAX(height, wrapped[c]->len);
		}
		place_line(r, i);
		for (guint l = 0; l < height; l++) {
			insert_tagged(r, "│", tag("table-border"));
			for (gint c = 0; c < cols; c++) {
				const gchar *cell = l < wrapped[c]->len ? wrapped[c]->pdata[l] : "";
				gint align = c < (gint)r->aligns->len ? g_array_index(r->aligns, gint, c) : MD_ALIGN_DEFAULT;
				gint pad = MAX(0, widths[c] - text_width(cell));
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
		}
		for (gint c = 0; c < cols; c++)
			g_ptr_array_unref(wrapped[c]);
		g_free(wrapped);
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
	g_free(mins);
	g_string_free(out, TRUE);
}

/* The collected code block, colored by the highlight module. */
static void render_code(Render *r)
{
	hl_lang lang = r->code_lang ? hl_lang_from_name(r->code_lang) : hl_lang_guess(r->code->str, r->code->len);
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
		place_line(r, i);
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
		r->heading = g_string_new(NULL);
		r->heading_at = gtk_text_buffer_get_char_count(pbuf);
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
		r->line_source = g_array_new(FALSE, FALSE, sizeof(gsize));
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
		r->line_source = g_array_new(FALSE, FALSE, sizeof(gsize));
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
		if (r->heading) {
			Heading h = {mdhtml_slug(r->heading->str, r->slugs), r->heading_at};
			g_array_append_val(headings, h);
			g_string_free(r->heading, TRUE);
			r->heading = NULL;
		}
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
		g_clear_pointer(&r->line_source, g_array_unref);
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
		g_clear_pointer(&r->line_source, g_array_unref);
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
	case MD_SPAN_IMG: {
		gchar *src = attr(&((MD_SPAN_IMG_DETAIL *)detail)->src);
		GdkPixbuf *image = r->in_table || r->hide_text ? NULL : load_image(r, src);
		push(r, tag("link"));
		push(r, link_tag(r, &((MD_SPAN_IMG_DETAIL *)detail)->src));
		r->images = r->images << 1 | (image != NULL);
		if (image) {
			insert_pixbuf(r, image);
			r->hide_text++; /* the alt text */
			g_object_unref(image);
		} else
			insert(r, "🖼 ", -1); /* remote or missing: a link with the alt text */
		g_free(src);
		break;
	}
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
	case MD_SPAN_IMG:
		if (r->images & 1)
			r->hide_text--;
		r->images >>= 1;
		/* fall through */
	case MD_SPAN_A:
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

	if (text >= r->source && text < r->source + r->source_len) {
		gsize at = text - r->source;
		if (r->line_source) { /* table rows and code lines are placed when the block is laid out */
			if (r->in_table) /* a row without text gets the next one's place */
				while (r->line_source->len < r->table->len)
					g_array_append_val(r->line_source, at);
			else if (!r->code->len || r->code->str[r->code->len - 1] == '\n')
				g_array_append_val(r->line_source, at);
		} else {
			Position p = {at, gtk_text_buffer_get_char_count(pbuf)}; /* front matter: its start */
			g_array_append_val(positions, p);
		}
	}
	if (r->heading && type != MD_TEXT_NULLCHAR && type != MD_TEXT_HTML)
		g_string_append_len(r->heading, text, size);
	switch (type) {
	case MD_TEXT_NULLCHAR: insert(r, "\xef\xbf\xbd", -1); break;
	case MD_TEXT_BR: insert(r, r->in_table ? " " : "\n", 1); break;
	case MD_TEXT_SOFTBR: insert(r, " ", 1); break;
	case MD_TEXT_ENTITY: insert_entity(r, text, size); break;
	case MD_TEXT_HTML:
		if (g_ascii_strncasecmp(text, "<br", 3) == 0)
			insert(r, "\n", 1);
		else if (!r->in_table && g_slist_find(r->tags, tag("html"))) {
			/* raw HTML blocks are shown dimmed, but not comments (<!-- toc --> and such): they
			 * are not shown by a browser either; inline tags are dropped */
			gchar *line = g_strstrip(g_strndup(text, size));

			if (g_str_has_prefix(line, "<!--"))
				r->in_comment = TRUE;
			if (!r->in_comment)
				insert(r, text, size);
			if (r->in_comment && g_str_has_suffix(line, "-->"))
				r->in_comment = FALSE;
			g_free(line);
		}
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

/* Split view: places that match in the editor and the preview. For each source line, the first
 * text that starts a new place in the preview (so a table or code block is one anchor). */
typedef struct {
	gint line;               /* source line */
	gint preview;            /* character offset in the preview */
} Anchor;
static GArray *anchors;

static void build_anchors(const gchar *text)
{
	gint line = 0, last_line = -1, last_preview = -1;
	gsize at = 0;

	if (!anchors)
		anchors = g_array_new(FALSE, FALSE, sizeof(Anchor));
	g_array_set_size(anchors, 0);
	for (guint i = 0; i < positions->len; i++) {
		Position *p = &g_array_index(positions, Position, i);
		for (; at < p->source; at++)
			if (text[at] == '\n')
				line++;
		if (line > last_line && p->preview > last_preview) {
			Anchor a = {line, p->preview};
			g_array_append_val(anchors, a);
			last_line = line;
			last_preview = p->preview;
		}
	}
}

static void clear_heading(Heading *h)
{
	g_free(h->slug);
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
	r.source = text;
	r.source_len = strlen(text);
	g_array_set_size(positions, 0);
	if (!headings) {
		headings = g_array_new(FALSE, FALSE, sizeof(Heading));
		g_array_set_clear_func(headings, (GDestroyNotify)clear_heading);
	}
	g_array_set_size(headings, 0);
	r.slugs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	rendered_width = 0; /* set again if a table is fitted to the width */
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
	build_anchors(text);
	g_hash_table_destroy(r.slugs);
	g_free(text);
	gtk_adjustment_set_value(adj, position); /* keep the place after an edit */
}

/* ---- view -------------------------------------------------------------------------------- */

/* Opens a clicked link in the default application. */
static gboolean cb_tag_event(GtkTextTag *t, GObject *object, GdkEvent *event, GtkTextIter *iter)
{
	const gchar *href = g_object_get_data(G_OBJECT(t), "href");
	(void)object, (void)iter;

	if (!href || event->type != GDK_BUTTON_RELEASE || event->button.button != 1)
		return FALSE;
	if (gtk_text_buffer_get_has_selection(pbuf))
		return FALSE; /* the click ended a selection */
	if (href[0] == '#')
		go_to_anchor(href);
	else
		mdhtml_open_uri(href);
	return TRUE;
}

static void cb_tag_added(GtkTextTagTable *table, GtkTextTag *t)
{
	(void)table;
	g_signal_connect(G_OBJECT(t), "event", G_CALLBACK(cb_tag_event), NULL);
}

static void set_color(const gchar *name, const gchar *property, const gchar *color)
{
	g_object_set(G_OBJECT(tag(name)), property, color, NULL);
}

static void create_tags(void)
{
	GdkRGBA fg;
	gboolean dark;
	/* code colors as in the editor: Atom One Light, or base16-ocean on dark themes */
	static const gchar *light[] = {NULL, "#a626a4", "#50a14f", "#a0a1a7", "#986801", "#e45649", "#4078f2"};
	static const gchar *darkc[] = {NULL, "#b48ead", "#a3be8c", "#65737e", "#d08770", "#bf616a", "#8fa1b3"};
	static const gchar *mc[] = {NULL, "#ffff55", "#00aa00", "#aa5500", "#55ff55", "#55ff55", "#00aaaa"}; /* as syntax.c */
	static const gdouble scale[] = {1.8, 1.5, 1.3, 1.15, 1.0, 1.0};

	gtk_style_context_get_color(gtk_widget_get_style_context(preview_view), GTK_STATE_FLAG_NORMAL, &fg);
	dark = mc_colors || 0.299 * fg.red + 0.587 * fg.green + 0.114 * fg.blue > 0.5;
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
		gtk_text_buffer_create_tag(pbuf, name, "foreground", mc_colors ? mc[kind] : dark ? darkc[kind] : light[kind], NULL);
	}
	if (mc_colors) { /* the colors of mc's markdown.syntax, as in the editor */
		for (gint level = 1; level <= 6; level++) {
			gchar name[4];
			g_snprintf(name, sizeof name, "h%d", level);
			set_color(name, "foreground", "#ff5555");
		}
		set_color("bold", "foreground", "#ffffff");
		set_color("italic", "foreground", "#ffffff");
		set_color("code", "foreground", "#00aaaa");
		set_color("code", "background", mc_colors == MC_COLORS_DARKFAR ? "#1c1c1c" : "#000080");
		set_color("code-block", "paragraph-background", mc_colors == MC_COLORS_DARKFAR ? "#1c1c1c" : "#000080");
		set_color("link", "foreground", "#ffff55");
		set_color("quote", "foreground", "#55ff55");
		set_color("marker", "foreground", "#00aa00");
		set_color("admonition", "foreground", "#ffff55");
		set_color("table-border", "foreground", "#00aaaa");
		set_color("mark", "background", "#aa5500");
		set_color("rule", "foreground", "#00aaaa");
	}
	/* split view: the block at the editor's cursor; created last, it is over the others */
	gtk_text_buffer_create_tag(pbuf, "current", "paragraph-background",
		mc_colors == MC_COLORS_DARKFAR ? "#444444" : mc_colors ? "#0050c8" : dark ? "#3b3a28" : "#fff6c4", NULL);
}

static void collect_tags(GtkTextTag *t, gpointer data)
{
	*(GSList **)data = g_slist_prepend(*(GSList **)data, t);
}

/* Options -> Midnight Commander Colors: the preview in mc's colors too. */
void mdpreview_set_mc_colors(gint scheme)
{
	static GtkCssProvider *css;
	GtkStyleContext *context = gtk_widget_get_style_context(preview_view);
	GSList *tags = NULL;

	mc_colors = scheme;
	if (!css)
		css = gtk_css_provider_new();
	if (scheme) {
		gtk_css_provider_load_from_data(css, syntax_mc_css(scheme), -1, NULL);
		gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	} else
		gtk_style_context_remove_provider(context, GTK_STYLE_PROVIDER(css));
	if (!tag("bold"))
		return; /* the tags are made at the first preview */
	gtk_text_tag_table_foreach(gtk_text_buffer_get_tag_table(pbuf), collect_tags, &tags);
	for (GSList *l = tags; l; l = l->next)
		gtk_text_tag_table_remove(gtk_text_buffer_get_tag_table(pbuf), l->data);
	g_slist_free(tags);
	create_tags();
	if (shown) {
		render();
		mark_current();
	}
}

/* A place in the source to show in the preview, the source line it is on, and its height in the
 * window (0 top, 1 bottom). */
static gsize target_byte, target_line_start, target_line_end;
static gdouble target_yalign;

/* Where the text at source byte `at`, on the line [line_start, line_end], is in the preview. */
static gint preview_offset_for(gsize at, gsize line_start, gsize line_end)
{
	gint preview = 0;
	guint lo = 0, hi = positions->len;

	while (lo < hi) { /* lo: the first position after `at` */
		guint mid = (lo + hi) / 2;
		if (g_array_index(positions, Position, mid).source <= at)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (lo > 0)
		preview = g_array_index(positions, Position, lo - 1).preview;
	/* at the start of a line ("## Title", "- item") the text is further on the same line */
	if (lo < positions->len && g_array_index(positions, Position, lo).source <= line_end
		&& (lo == 0 || g_array_index(positions, Position, lo - 1).source < line_start))
		preview = g_array_index(positions, Position, lo).preview;
	return preview;
}

static gboolean cb_scroll(gpointer data)
{
	GtkTextIter iter;

	(void)data;
	gtk_text_buffer_get_iter_at_offset(pbuf, &iter, preview_offset_for(target_byte, target_line_start, target_line_end));
	gtk_text_buffer_place_cursor(pbuf, &iter);
	gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(preview_view), gtk_text_buffer_get_insert(pbuf), 0, TRUE, 0, target_yalign);
	return G_SOURCE_REMOVE;
}

/* After the preview is shown and laid out. */
static void scroll_to_target(void)
{
	g_idle_add_full(G_PRIORITY_LOW, cb_scroll, NULL, NULL);
}

static guint resize_id;
static gint64 shown_time;
static void follow_editor(void);

/* Split view: the window is not painted between a new rendering and the preview's scroll to the
 * editor, which can only happen once GTK has laid the new text out; else it jumps for a frame. */
static GdkWindow *frozen;

static void freeze_preview(void)
{
	if (!frozen && gtk_widget_get_mapped(preview_view)) {
		frozen = g_object_ref(gtk_widget_get_window(preview_view));
		gdk_window_freeze_updates(frozen);
	}
}

static void thaw_preview(void)
{
	if (frozen) {
		gdk_window_thaw_updates(frozen);
		g_clear_object(&frozen);
	}
}

/* Redoes the tables for the new width, keeping the source at the top of the window there. */
static gboolean cb_resize(gpointer data)
{
	GdkRectangle visible;
	GtkTextIter top;
	gint offset;

	(void)data;
	resize_id = 0;
	if (!shown)
		return G_SOURCE_REMOVE;
	if (!replace) { /* split view: the preview follows the editor */
		freeze_preview();
		render();
		follow_editor();
		mark_current();
		return G_SOURCE_REMOVE;
	}
	if (g_get_monotonic_time() - shown_time > G_USEC_PER_SEC) { /* else: still the editor's cursor */
		gtk_text_view_get_visible_rect(GTK_TEXT_VIEW(preview_view), &visible);
		gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(preview_view), &top, visible.x, visible.y);
		offset = gtk_text_iter_get_offset(&top);
		target_byte = 0;
		for (guint i = 0; i < positions->len && g_array_index(positions, Position, i).preview <= offset; i++)
			target_byte = g_array_index(positions, Position, i).source;
		target_line_start = target_line_end = target_byte;
		target_yalign = 0;
	}
	render();
	scroll_to_target();
	return G_SOURCE_REMOVE;
}

/* Tables and pictures are fitted to the width: redo them when it has stopped changing (while a
 * divider is dragged, only at the end). */
static void cb_size_allocate(GtkWidget *widget, GtkAllocation *allocation)
{
	(void)widget;
	if (shown && rendered_width && allocation->width != rendered_width) {
		if (resize_id)
			g_source_remove(resize_id);
		resize_id = g_timeout_add(150, cb_resize, NULL);
	}
}

static gboolean cb_update(gpointer data);

/* View -> Markdown Font, or the editor's font size, changed: the preview in it. */
void mdpreview_apply_font(void)
{
	PangoFontDescription *font;

	if (!preview_view)
		return;
	font = font_markdown_desc();
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_widget_override_font(preview_view, font);
	G_GNUC_END_IGNORE_DEPRECATIONS
	pango_font_description_free(font);
	if (shown && !update_id)
		update_id = g_timeout_add(100, cb_update, NULL); /* tables are measured in it */
}

static void cb_preview_mapped(GtkWidget *view);

/* Over a link the pointer is a hand, as in a browser: it is followed on a click. */
static gboolean cb_preview_motion(GtkWidget *view, GdkEventMotion *event)
{
	static gboolean over;
	GtkTextIter iter;
	gint x, y;
	gboolean link;

	gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(view), GTK_TEXT_WINDOW_TEXT, event->x, event->y, &x, &y);
	link = gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(view), &iter, x, y)
		&& gtk_text_iter_has_tag(&iter, gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(pbuf), "link"));
	if (link != over) {
		GdkCursor *cursor = gdk_cursor_new_from_name(gtk_widget_get_display(view), link ? "pointer" : "text");

		gdk_window_set_cursor(gtk_text_view_get_window(GTK_TEXT_VIEW(view), GTK_TEXT_WINDOW_TEXT), cursor);
		if (cursor)
			g_object_unref(cursor);
		over = link;
	}
	return FALSE;
}

/* Builds the hidden preview next to the editor's scrolled window. */
GtkWidget *mdpreview_create(void)
{
	preview_view = gtk_text_view_new();
	g_signal_connect(preview_view, "map", G_CALLBACK(cb_preview_mapped), NULL);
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
	g_signal_connect(G_OBJECT(preview_view), "size-allocate", G_CALLBACK(cb_size_allocate), NULL);
	g_signal_connect(G_OBJECT(preview_view), "button-release-event", G_CALLBACK(cb_preview_click), NULL);
	g_signal_connect(G_OBJECT(preview_view), "motion-notify-event", G_CALLBACK(cb_preview_motion), NULL);
	positions = g_array_new(FALSE, FALSE, sizeof(Position));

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
	if (shown) {
		if (!replace)
			freeze_preview(); /* split view: shown again once it follows the editor */
		render();
		if (!replace) {
			follow_editor();
			mark_current();
		}
	}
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


/* Byte offset of `iter` in the document, as md4c sees it. */
static gsize byte_offset(const GtkTextIter *iter)
{
	GtkTextIter start;
	gchar *before;
	gsize bytes;

	gtk_text_buffer_get_start_iter(pub->mw->buffer, &start);
	before = gtk_text_buffer_get_text(pub->mw->buffer, &start, iter, FALSE);
	bytes = strlen(before);
	g_free(before);
	return bytes;
}

/* A place in the editor as the target. */
static void target_iter(const GtkTextIter *at, gdouble yalign)
{
	GtkTextIter line_start = *at, line_end = *at;

	gtk_text_iter_set_line_offset(&line_start, 0);
	if (!gtk_text_iter_ends_line(&line_end))
		gtk_text_iter_forward_to_line_end(&line_end);
	target_byte = byte_offset(at);
	target_line_start = byte_offset(&line_start);
	target_line_end = byte_offset(&line_end);
	target_yalign = yalign;
	scroll_to_target();
}

/* The editor's cursor as the target. */
static void target_cursor(gdouble yalign)
{
	GtkTextIter cursor;

	gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &cursor, gtk_text_buffer_get_insert(pub->mw->buffer));
	target_iter(&cursor, yalign);
}

/* Scrolls the preview to what is at the editor's cursor, at the same height in the window. */
static void scroll_to_editor_cursor(void)
{
	GtkTextView *editor = GTK_TEXT_VIEW(pub->mw->view);
	GtkTextIter cursor;
	GdkRectangle visible, location;

	gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &cursor, gtk_text_buffer_get_insert(pub->mw->buffer));
	gtk_text_view_get_visible_rect(editor, &visible);
	gtk_text_view_get_iter_location(editor, &cursor, &location);
	shown_time = g_get_monotonic_time();
	target_cursor(visible.height > 0 ? CLAMP((gdouble)(location.y - visible.y) / visible.height, 0, 1) : 0);
}

/* After the editor's cursor was moved while the preview replaces the editor (Go to Heading): the
 * same place at the top of the preview. In the split view the preview follows the editor. */
void mdpreview_show_cursor(void)
{
	if (shown && replace)
		target_cursor(0);
}

/* Where preview character `offset` comes from in the editor's text: the source of the text it is
 * part of, plus how far into that text it is. */
static void editor_iter_for(GtkTextIter *iter, gint offset)
{
	GtkTextIter start, end;
	gchar *text, *p, *limit;
	gsize len, from = 0, until;
	gint into = 0;
	guint lo = 0, hi = positions->len;

	while (lo < hi) { /* lo: the first position after `offset` in the preview */
		guint mid = (lo + hi) / 2;
		if (g_array_index(positions, Position, mid).preview <= offset)
			lo = mid + 1;
		else
			hi = mid;
	}
	gtk_text_buffer_get_bounds(pub->mw->buffer, &start, &end);
	text = gtk_text_buffer_get_text(pub->mw->buffer, &start, &end, FALSE);
	len = strlen(text);
	if (lo > 0) {
		from = g_array_index(positions, Position, lo - 1).source;
		into = offset - g_array_index(positions, Position, lo - 1).preview;
	}
	until = lo < positions->len ? g_array_index(positions, Position, lo).source : len;
	p = text + MIN(from, len);
	limit = text + MIN(MAX(until, from), len);
	for (; into > 0 && p < limit && *p != '\n'; into--)
		p = g_utf8_next_char(p);
	gtk_text_buffer_get_iter_at_offset(pub->mw->buffer, iter, g_utf8_pointer_to_offset(text, MIN(p, text + len)));
	g_free(text);
}

/* A click in the preview puts the editor's cursor there: in the split view the editor gets the
 * focus to edit it (scrolled only if the place is not on the screen); with the preview alone,
 * the editor is at that place, at the same height, when it comes back. Links are left alone. */
static gboolean cb_preview_click(GtkWidget *widget, GdkEventButton *event)
{
	GtkTextView *view = GTK_TEXT_VIEW(widget);
	GtkTextIter iter;
	GSList *tags;
	gint bx, by, trailing;
	gboolean link = FALSE;

	if (event->button != 1 || event->type != GDK_BUTTON_RELEASE || gtk_text_buffer_get_has_selection(pbuf) || !shown)
		return FALSE;
	gtk_text_view_window_to_buffer_coords(view, gtk_text_view_get_window_type(view, event->window),
		(gint)event->x, (gint)event->y, &bx, &by);
	gtk_text_view_get_iter_at_position(view, &iter, &trailing, bx, by);
	tags = gtk_text_iter_get_tags(&iter);
	for (GSList *l = tags; l; l = l->next)
		link |= g_object_get_data(G_OBJECT(l->data), "href") != NULL;
	g_slist_free(tags);
	if (link)
		return FALSE;
	editor_iter_for(&iter, gtk_text_iter_get_offset(&iter) + trailing);
	gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
	if (replace) {
		gdouble height = gtk_widget_get_allocated_height(widget);
		gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(pub->mw->buffer),
			0, TRUE, 0, height > 0 ? CLAMP(event->y / height, 0, 1) : 0);
	} else {
		gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(pub->mw->buffer));
		gtk_widget_grab_focus(pub->mw->view);
	}
	return FALSE;
}

/* A link to "#anchor": the heading at the top of the editor and of the preview. */
static void go_to_anchor(const gchar *href)
{
	gchar *plain = g_uri_unescape_string(href + 1, NULL), *want = mdhtml_slug(plain ? plain : href + 1, NULL);
	GtkTextIter iter;

	for (guint i = 0; headings && i < headings->len; i++) {
		Heading *h = &g_array_index(headings, Heading, i);
		if (strcmp(h->slug, want))
			continue;
		editor_iter_for(&iter, h->preview);
		gtk_text_iter_set_line_offset(&iter, 0);
		gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(pub->mw->view), &iter, 0, TRUE, 0, 0);
		if (replace) {
			gtk_text_buffer_get_iter_at_offset(pbuf, &iter, h->preview);
			gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(preview_view), &iter, 0, TRUE, 0, 0);
		}
		break;
	}
	g_free(want);
	g_free(plain);
}

static guint mark_id;

/* Split view: the block (paragraph, heading, list item, table row, code line) the editor's
 * cursor is in, marked in the preview. Nothing on a blank line. */
static gboolean cb_mark_current(gpointer data)
{
	GtkTextIter start, end, cursor, line_start, line_end;
	GtkTextTag *current = tag("current");
	gsize line_byte;
	gchar *part;

	(void)data;
	mark_id = 0;
	if (!current)
		return G_SOURCE_REMOVE; /* no tags before the first preview */
	gtk_text_buffer_get_bounds(pbuf, &start, &end);
	gtk_text_buffer_remove_tag(pbuf, current, &start, &end);
	if (!shown || replace)
		return G_SOURCE_REMOVE;
	gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &cursor, gtk_text_buffer_get_insert(pub->mw->buffer));
	line_start = line_end = cursor;
	gtk_text_iter_set_line_offset(&line_start, 0);
	if (!gtk_text_iter_ends_line(&line_end))
		gtk_text_iter_forward_to_line_end(&line_end);
	if (gtk_text_iter_equal(&line_start, &line_end))
		return G_SOURCE_REMOVE;
	line_byte = byte_offset(&line_start);
	part = gtk_text_buffer_get_text(pub->mw->buffer, &line_start, &cursor, FALSE);
	gtk_text_buffer_get_iter_at_offset(pbuf, &start, preview_offset_for(line_byte + strlen(part), line_byte,
		line_byte + gtk_text_iter_get_line_index(&line_end)));
	g_free(part);
	gtk_text_iter_set_line_offset(&start, 0);
	end = start;
	gtk_text_iter_forward_line(&end);
	gtk_text_buffer_apply_tag(pbuf, current, &start, &end);
	return G_SOURCE_REMOVE;
}

static void mark_current(void)
{
	if (!mark_id)
		mark_id = g_idle_add(cb_mark_current, NULL);
}

static void cb_editor_mark_set(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark)
{
	(void)iter;
	if (mark == gtk_text_buffer_get_insert(buffer) && shown && !replace)
		mark_current();
}
/* ---- what is shown ------------------------------------------------------------------------ */


static GtkPaned *paned(void)
{
	return GTK_PANED(gtk_widget_get_parent(preview_sw));
}

static gint paned_size(void)
{
	GtkWidget *w = GTK_WIDGET(paned());
	return below ? gtk_widget_get_allocated_height(w) : gtk_widget_get_allocated_width(w);
}

/* Top of a source line in the editor, of a preview character in the preview (buffer pixels). */
static gint editor_line_y(gint line)
{
	GtkTextIter iter;
	gint y, height;

	gtk_text_buffer_get_iter_at_line(pub->mw->buffer, &iter, line);
	gtk_text_view_get_line_yrange(GTK_TEXT_VIEW(pub->mw->view), &iter, &y, &height);
	return y;
}

static gint preview_offset_y(gint offset)
{
	GtkTextIter iter;
	GdkRectangle location;

	/* the wrapped line the character is on, not the paragraph's top */
	gtk_text_buffer_get_iter_at_offset(pbuf, &iter, offset);
	gtk_text_view_get_iter_location(GTK_TEXT_VIEW(preview_view), &iter, &location);
	return location.y;
}

/* Split view: the preview scrolled to match the editor. Between two anchors (see build_anchors)
 * the position is interpolated, so the preview moves as smoothly as the editor; the tops and the
 * bottoms of both match. */
static gboolean cb_follow(gpointer data)
{
	GtkTextView *editor = GTK_TEXT_VIEW(pub->mw->view);
	GtkAdjustment *ea = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(editor));
	GtkAdjustment *pa = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(preview_sw));
	gdouble value = gtk_adjustment_get_value(ea);
	gdouble e_max = gtk_adjustment_get_upper(ea) - gtk_adjustment_get_page_size(ea);
	gdouble p_max = gtk_adjustment_get_upper(pa) - gtk_adjustment_get_page_size(pa);
	gdouble e0 = 0, p0 = 0, e1 = e_max, p1 = p_max, target;
	GtkTextIter top;
	guint lo = 0, hi = anchors ? anchors->len : 0;
	gint line;

	(void)data;
	follow_id = 0;
	if (shown && !replace) {
		gtk_text_view_get_line_at_y(editor, &top, (gint)value, NULL);
		line = gtk_text_iter_get_line(&top);
		while (lo < hi) { /* lo: the first anchor below the top line */
			guint mid = (lo + hi) / 2;
			if (g_array_index(anchors, Anchor, mid).line <= line)
				lo = mid + 1;
			else
				hi = mid;
		}
		if (lo > 0) {
			e0 = editor_line_y(g_array_index(anchors, Anchor, lo - 1).line);
			p0 = preview_offset_y(g_array_index(anchors, Anchor, lo - 1).preview);
		}
		if (anchors && lo < anchors->len) {
			e1 = editor_line_y(g_array_index(anchors, Anchor, lo).line);
			p1 = preview_offset_y(g_array_index(anchors, Anchor, lo).preview);
		}
		if (e1 > e_max) { /* the last page: towards both ends */
			e1 = e_max;
			p1 = p_max;
		}
		if (value <= 0)
			target = 0;
		else if (value >= e_max - 1)
			target = p_max;
		else
			target = e1 > e0 ? p0 + (value - e0) * (p1 - p0) / (e1 - e0) : p0;
		gtk_adjustment_set_value(pa, CLAMP(target, 0, MAX(p_max, 0)));
	}
	thaw_preview();
	return G_SOURCE_REMOVE;
}

/* After GTK has laid out what changed (its layout runs at a higher priority). */
static void follow_editor(void)
{
	if (!follow_id)
		follow_id = g_idle_add_full(G_PRIORITY_LOW, cb_follow, NULL, NULL);
}

/* The preview moves in the same frame as the editor; once GTK has laid out lines that came
 * into view, it is put right again. Not between a rendering and its layout. */
static void cb_editor_scrolled(GtkAdjustment *adjustment)
{
	(void)adjustment;
	if (shown && !replace) {
		if (!frozen && !update_id && !resize_id && !follow_id)
			cb_follow(NULL);
		follow_editor();
	}
}

static gboolean cb_place_divider(gpointer data)
{
	(void)data;
	if (paned_size() > 1)
		gtk_paned_set_position(paned(), paned_size() * split_permille / 1000);
	return G_SOURCE_REMOVE;
}

static void cb_paned_allocated(GtkWidget *widget, GtkAllocation *allocation)
{
	(void)widget, (void)allocation;
	if (place_divider && shown && !replace) {
		place_divider = FALSE;
		g_idle_add(cb_place_divider, NULL); /* not while allocating */
	}
}

/* Where the divider is now, while the split is on the screen. */
static void remember_divider(void)
{
	gint size = paned_size(), position = gtk_paned_get_position(paned());

	/* only when moved: converting back and forth would creep by rounding */
	if (shown && !replace && gtk_widget_get_visible(gtk_widget_get_parent(pub->mw->view)) && size > 1
		&& ABS(position - size * split_permille / 1000) > 1)
		split_permille = CLAMP(position * 1000 / size, 50, 950);
}

/* The preview alone gets the focus once it is on the screen: keys sent to a widget not yet
 * realized are refused (with a critical). */
static void cb_preview_mapped(GtkWidget *view)
{
	if (shown && replace)
		gtk_widget_grab_focus(view);
}

/* Shows the editor and the preview as the states ask; `cursor`: the preview was just asked for
 * instead of the editor, so it opens at the editor's cursor. */
static void update_view(gboolean cursor)
{
	static gboolean connected;
	GtkWidget *editor_sw = gtk_widget_get_parent(pub->mw->view);
	gboolean was_shown = shown, was_split = shown && !replace;
	gboolean want_editor = !(active && replace), want_preview = active && (replace || split);

	if (!connected) {
		g_signal_connect(G_OBJECT(pub->mw->buffer), "changed", G_CALLBACK(cb_changed), NULL);
		g_signal_connect(G_OBJECT(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(pub->mw->view))),
			"value-changed", G_CALLBACK(cb_editor_scrolled), NULL);
		g_signal_connect(G_OBJECT(paned()), "size-allocate", G_CALLBACK(cb_paned_allocated), NULL);
		g_signal_connect(G_OBJECT(pub->mw->buffer), "mark-set", G_CALLBACK(cb_editor_mark_set), NULL);
		create_tags();
		connected = TRUE;
	}
	if (was_split)
		remember_divider();
	shown = want_preview;
	if (shown && !was_shown)
		render();
	if (cursor && shown)
		scroll_to_editor_cursor(); /* while the editor is still on the screen */
	gtk_orientable_set_orientation(GTK_ORIENTABLE(paned()), below ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
	gtk_widget_set_visible(editor_sw, want_editor);
	gtk_widget_set_visible(preview_sw, want_preview);
	if (want_editor && want_preview) {
		place_divider = TRUE;
		gtk_widget_queue_resize(GTK_WIDGET(paned()));
		follow_editor();
	}
	if (want_editor)
		gtk_widget_grab_focus(pub->mw->view);
	else if (gtk_widget_get_mapped(preview_view))
		gtk_widget_grab_focus(preview_view); /* else cb_preview_mapped */
	mark_current(); /* on in the split view, off otherwise */
}

/* Format -> Preview on or off; keeps the menu toggle in step. */
void mdpreview_show(gboolean on)
{
	GtkToggleAction *action;

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	action = GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdPreview"));
	if (gtk_toggle_action_get_active(action) != on) {
		gtk_toggle_action_set_active(action, on); /* comes back here through on_md_preview */
		return;
	}
	G_GNUC_END_IGNORE_DEPRECATIONS
	if (on == replace)
		return;
	replace = on;
	menu_set_markdown_editing(!on);
	update_view(on);
}

void on_md_preview(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	mdpreview_show(gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdPreview"))));
	G_GNUC_END_IGNORE_DEPRECATIONS
}

/* Format -> Split View and Split Layout. */
void on_md_split(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gboolean on = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplit")));
	gboolean under = gtk_radio_action_get_current_value(
		GTK_RADIO_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplitLayout/MdSplitRight")));
	G_GNUC_END_IGNORE_DEPRECATIONS

	if (on == split && under == below)
		return;
	if (shown && !replace)
		remember_divider();
	split = on;
	below = under;
	update_view(FALSE);
}

/* The file became Markdown or stopped being it: the preview only goes with Markdown. */
void mdpreview_set_active(gboolean markdown)
{
	active = markdown;
	if (!active && replace)
		mdpreview_show(FALSE);
	else
		update_view(FALSE);
}

/* The editor's share of the split view in thousandths, for the config file. */
gint mdpreview_get_split_position(void)
{
	remember_divider();
	return split_permille;
}

void mdpreview_set_split_position(gint permille)
{
	if (permille >= 50 && permille <= 950)
		split_permille = permille;
}
