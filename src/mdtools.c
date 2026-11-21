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
 * Markdown editing tools (Format menu, smart lists, tables, go to heading). Active only for
 * Markdown files. Every tool replaces a range of text in one undo step (replace_range).
 */

#include <string.h>
#include <stdlib.h>
#include "l3afpad.h"
#include "highlight/highlight.h"

static gboolean active; /* the current file is Markdown */

#define BUFFER (pub->mw->buffer)

/* ---- helpers ---------------------------------------------------------------------------- */

static gint line_start(gint line)
{
	GtkTextIter iter;
	gtk_text_buffer_get_iter_at_line(BUFFER, &iter, line);
	return gtk_text_iter_get_offset(&iter);
}

static gint line_end(gint line)
{
	GtkTextIter iter;
	gtk_text_buffer_get_iter_at_line(BUFFER, &iter, line);
	if (!gtk_text_iter_ends_line(&iter))
		gtk_text_iter_forward_to_line_end(&iter);
	return gtk_text_iter_get_offset(&iter);
}

static gchar *text_between(gint start, gint end)
{
	GtkTextIter s, e;
	gtk_text_buffer_get_iter_at_offset(BUFFER, &s, start);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &e, end);
	return gtk_text_buffer_get_text(BUFFER, &s, &e, FALSE);
}

static gchar *line_text(gint line)
{
	return text_between(line_start(line), line_end(line));
}

static void select_range(gint start, gint end)
{
	GtkTextIter s, e;
	gtk_text_buffer_get_iter_at_offset(BUFFER, &s, start);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &e, end);
	gtk_text_buffer_select_range(BUFFER, &e, &s);
	gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(BUFFER));
}

/* Replaces the characters [start, end) with `text` as one undo step. */
static void replace_range(gint start, gint end, const gchar *text)
{
	GtkTextIter s, e;

	undo_break_sequence();
	clear_current_keyval(); /* not merged with typed characters in the undo history */
	gtk_text_buffer_begin_user_action(BUFFER);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &s, start);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &e, end);
	if (start != end) {
		gtk_text_buffer_delete(BUFFER, &s, &e);
		undo_set_sequency(TRUE);
	}
	if (*text)
		gtk_text_buffer_insert(BUFFER, &s, text, -1);
	gtk_text_buffer_end_user_action(BUFFER);
	undo_set_sequency(FALSE);
}

/* First and last line touched by the selection, or the cursor line. */
static void selected_lines(gint *first, gint *last)
{
	GtkTextIter s, e;

	gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	*first = gtk_text_iter_get_line(&s);
	*last = gtk_text_iter_get_line(&e);
	if (*last > *first && gtk_text_iter_starts_line(&e))
		(*last)--; /* a selection ending at the start of a line does not take that line */
}

/* Terminal-like display width: wide (CJK) characters count 2, combining marks 0. */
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

typedef struct {
	gint indent;     /* bytes of leading white space */
	gint content;    /* byte where the item text starts */
	gboolean ordered;
	gint number;
	gchar mark;      /* '-', '*', '+', or '.' / ')' after a number */
	gboolean task, checked;
	gint task_pos;   /* byte of '[' of "[ ]" */
} ListItem;

static gboolean parse_list_item(const gchar *t, ListItem *it)
{
	gint i = 0, d;

	memset(it, 0, sizeof *it);
	while (t[i] == ' ' || t[i] == '\t')
		i++;
	it->indent = i;
	if (t[i] && strchr("-*+", t[i]) && (t[i + 1] == ' ' || t[i + 1] == '\t' || !t[i + 1])) {
		it->mark = t[i++];
	} else {
		for (d = i; g_ascii_isdigit(t[d]) && d - i < 9; d++) {}
		if (d == i || (t[d] != '.' && t[d] != ')') || (t[d + 1] != ' ' && t[d + 1] != '\t' && t[d + 1]))
			return FALSE;
		it->ordered = TRUE;
		it->number = atoi(t + i);
		it->mark = t[d];
		i = d + 1;
	}
	while (t[i] == ' ' || t[i] == '\t')
		i++;
	if (t[i] == '[' && t[i + 1] && strchr(" xX", t[i + 1]) && t[i + 2] == ']' && (t[i + 3] == ' ' || !t[i + 3])) {
		it->task = TRUE;
		it->checked = t[i + 1] != ' ';
		it->task_pos = i;
		i += 3;
		while (t[i] == ' ')
			i++;
	}
	it->content = i;
	return TRUE;
}

/* ---- inline formatting ------------------------------------------------------------------- */

/* Wraps the selection (or the word at the cursor) in `mark`, or unwraps it if already wrapped. */
static void toggle_inline(const gchar *mark)
{
	const gint n = strlen(mark);
	const gchar c = mark[0];
	GtkTextIter s, e;
	gint a, b, before = 0, after = 0;
	gchar *sel, *around, *text;

	if (!gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e)) {
		if (gtk_text_iter_inside_word(&s) || gtk_text_iter_ends_word(&s)) {
			if (!gtk_text_iter_starts_word(&s))
				gtk_text_iter_backward_word_start(&s);
			e = s;
			gtk_text_iter_forward_word_end(&e);
		} else { /* nothing to wrap: markers with the cursor between them */
			a = gtk_text_iter_get_offset(&s);
			text = g_strconcat(mark, mark, NULL);
			replace_range(a, a, text);
			g_free(text);
			select_range(a + n, a + n);
			return;
		}
	}
	a = gtk_text_iter_get_offset(&s);
	b = gtk_text_iter_get_offset(&e);
	sel = text_between(a, b);

	/* runs of the marker character right outside the selection (up to 3, for ***bold italic***) */
	around = text_between(MAX(0, a - 3), a);
	for (gint i = strlen(around) - 1; i >= 0 && around[i] == c; i--)
		before++;
	g_free(around);
	around = text_between(b, b + 3);
	for (gint i = 0; around[i] == c; i++)
		after++;
	g_free(around);

	if (before >= n && after >= n && (c != '*' || (n == 1 ? before != 2 : before >= 2))) {
		replace_range(a - n, b + n, sel); /* unwrap */
		select_range(a - n, b - n);
	} else if ((gint)strlen(sel) >= 2 * n && g_str_has_prefix(sel, mark) && g_str_has_suffix(sel, mark)) {
		text = g_strndup(sel + n, strlen(sel) - 2 * n);
		replace_range(a, b, text); /* the selection includes the markers */
		select_range(a, b - 2 * n);
		g_free(text);
	} else {
		text = g_strconcat(mark, sel, mark, NULL);
		replace_range(a, b, text);
		select_range(a + n, b + n);
		g_free(text);
	}
	g_free(sel);
}

void on_md_bold(void) { toggle_inline("**"); }
void on_md_italic(void) { toggle_inline("*"); }
void on_md_strike(void) { toggle_inline("~~"); }
void on_md_code(void) { toggle_inline("`"); }

/* [selection](url): the URL placeholder is selected, or the text one if the selection is a URL. */
void on_md_link(void)
{
	GtkTextIter s, e;
	gint a, b;
	gchar *sel, *text;
	gboolean is_url;

	gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	a = gtk_text_iter_get_offset(&s);
	b = gtk_text_iter_get_offset(&e);
	sel = text_between(a, b);
	is_url = strstr(sel, "://") || g_str_has_prefix(sel, "www.") || g_str_has_prefix(sel, "mailto:");
	if (is_url) {
		text = g_strdup_printf("[%s](%s)", _("text"), sel);
		replace_range(a, b, text);
		select_range(a + 1, a + 1 + g_utf8_strlen(_("text"), -1));
	} else {
		const gchar *label = *sel ? sel : _("text");
		text = g_strdup_printf("[%s](https://)", label);
		replace_range(a, b, text);
		if (*sel)
			select_range(a + g_utf8_strlen(label, -1) + 3, a + g_utf8_strlen(label, -1) + 11);
		else
			select_range(a + 1, a + 1 + g_utf8_strlen(label, -1));
	}
	g_free(text);
	g_free(sel);
}

/* An image file chosen in a dialog, relative to the document's directory when it is inside it;
 * NULL when cancelled. */
static gchar *choose_image(void)
{
	GtkWidget *dialog = gtk_file_chooser_dialog_new(_("Insert Image"), GTK_WINDOW(pub->mw->window),
		GTK_FILE_CHOOSER_ACTION_OPEN, _("_Cancel"), GTK_RESPONSE_CANCEL, _("_OK"), GTK_RESPONSE_ACCEPT, NULL);
	GtkFileFilter *filter = gtk_file_filter_new();
	gchar *dir = pub->fi->filename ? g_path_get_dirname(pub->fi->filename) : NULL, *path = NULL;

	gtk_file_filter_set_name(filter, _("Images"));
	gtk_file_filter_add_pixbuf_formats(filter);
	gtk_file_filter_add_mime_type(filter, "image/svg+xml");
	gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
	if (dir)
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), dir);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
		GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
		GFile *base = dir ? g_file_new_for_path(dir) : NULL;
		path = base ? g_file_get_relative_path(base, file) : NULL;
		if (!path)
			path = g_file_get_path(file);
		if (base)
			g_object_unref(base);
		g_object_unref(file);
	}
	gtk_widget_destroy(dialog);
	g_free(dir);
	return path;
}

/* ![alt](image): a URL in the selection is used as it is, else an image file is asked for; the
 * selection (or the file name) becomes the alt text, selected for retyping. */
void on_md_image(void)
{
	GtkTextIter s, e;
	gint a, b;
	gchar *sel, *src, *alt, *text;

	gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	a = gtk_text_iter_get_offset(&s);
	b = gtk_text_iter_get_offset(&e);
	sel = text_between(a, b);
	if (strstr(sel, "://")) {
		src = g_strdup(sel);
		alt = g_strdup(_("image"));
	} else if ((src = choose_image())) {
		gchar *dot;
		alt = *sel ? g_strdup(sel) : g_path_get_basename(src);
		if (!*sel && (dot = strrchr(alt, '.')) && dot != alt)
			*dot = '\0';
	} else {
		g_free(sel);
		return;
	}
	/* <...> keeps spaces and parentheses in a path */
	text = g_strdup_printf(strpbrk(src, " ()") ? "![%s](<%s>)" : "![%s](%s)", alt, src);
	replace_range(a, b, text);
	select_range(a + 2, a + 2 + g_utf8_strlen(alt, -1));
	g_free(text);
	g_free(alt);
	g_free(src);
	g_free(sel);
}

/* ---- line formatting --------------------------------------------------------------------- */

/* Applies `edit` to each selected line and replaces them in one step. `edit` gets the line and
 * its index among the selected lines and returns the new line. */
static void edit_lines(gchar *(*edit)(const gchar *line, gint index, gpointer data), gpointer data)
{
	gint first, last, line;
	GString *out = g_string_new(NULL);

	selected_lines(&first, &last);
	for (line = first; line <= last; line++) {
		gchar *old = line_text(line), *new = edit(old, line - first, data);
		g_string_append(out, new);
		if (line < last)
			g_string_append_c(out, '\n');
		g_free(new);
		g_free(old);
	}
	replace_range(line_start(first), line_end(last), out->str);
	select_range(line_start(first), line_end(last));
	g_string_free(out, TRUE);
}

static gchar *edit_heading(const gchar *line, gint index, gpointer data)
{
	gint level = GPOINTER_TO_INT(data), old = 0;
	const gchar *text = line;
	(void)index;

	while (text[old] == '#' && old < 7)
		old++;
	if (old && old <= 6 && (text[old] == ' ' || !text[old])) {
		text += old;
		while (*text == ' ')
			text++;
	} else {
		old = 0;
	}
	if (old == level) /* the same level again removes the heading */
		return g_strdup(text);
	return g_strdup_printf("%.*s %s", level, "######", text);
}

void on_md_heading(GtkAction *action)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS /* GtkAction, as everywhere in the menus */
	const gchar *name = gtk_action_get_name(action); /* "MdHeading1" ... "MdHeading6" */
	G_GNUC_END_IGNORE_DEPRECATIONS
	edit_lines(edit_heading, GINT_TO_POINTER(name[strlen(name) - 1] - '0'));
}

typedef enum { LIST_BULLET, LIST_NUMBERED, LIST_TASK, LIST_QUOTE } ListKind;

static gboolean line_has_kind(const gchar *line, ListKind kind)
{
	ListItem it;
	const gchar *t = line + strspn(line, " \t");
	if (kind == LIST_QUOTE)
		return *t == '>';
	if (!parse_list_item(line, &it))
		return FALSE;
	return kind == LIST_TASK ? it.task : kind == LIST_NUMBERED ? it.ordered && !it.task : !it.ordered && !it.task;
}

static gchar *edit_list(const gchar *line, gint index, gpointer data)
{
	ListKind kind = GPOINTER_TO_INT(data) & 0xff;
	gboolean remove = GPOINTER_TO_INT(data) >> 8;
	ListItem it;
	const gchar *text = line;
	gint indent = strspn(line, " \t");

	if (!*line) /* blank lines between items stay as they are */
		return g_strdup(line);
	if (kind == LIST_QUOTE) {
		if (remove) {
			text = line + indent + 1;
			return g_strdup_printf("%.*s%s", indent, line, *text == ' ' ? text + 1 : text);
		}
		return g_strdup_printf("> %s", line);
	}
	if (parse_list_item(line, &it)) /* another kind of list item: replace its marker */
		text = line + it.content;
	else
		text = line + indent;
	if (remove)
		return g_strdup_printf("%.*s%s", indent, line, text);
	if (kind == LIST_NUMBERED)
		return g_strdup_printf("%.*s%d. %s", indent, line, index + 1, text);
	return g_strdup_printf("%.*s%s%s", indent, line, kind == LIST_TASK ? "- [ ] " : "- ", text);
}

/* Makes the selected lines items of `kind`; if they all are already, removes the markers. */
static void toggle_list(ListKind kind)
{
	gint first, last, line;
	gboolean all = TRUE;

	selected_lines(&first, &last);
	for (line = first; line <= last; line++) {
		gchar *t = line_text(line);
		if (*t && !line_has_kind(t, kind))
			all = FALSE;
		g_free(t);
	}
	edit_lines(edit_list, GINT_TO_POINTER(kind | (all ? 1 << 8 : 0)));
}

void on_md_bullet(void) { toggle_list(LIST_BULLET); }
void on_md_numbered(void) { toggle_list(LIST_NUMBERED); }
void on_md_task(void) { toggle_list(LIST_TASK); }
void on_md_quote(void) { toggle_list(LIST_QUOTE); }

/* Puts ``` lines around the selected lines, or removes them if they are already there. */
void on_md_code_block(void)
{
	gint first, last, lines = gtk_text_buffer_get_line_count(BUFFER);
	gchar *above = NULL, *below = NULL, *body, *text;

	selected_lines(&first, &last);
	if (first > 0 && last + 1 < lines) {
		above = line_text(first - 1);
		below = line_text(last + 1);
	}
	body = text_between(line_start(first), line_end(last));
	if (above && g_str_has_prefix(above, "```") && g_strcmp0(g_strstrip(below), "```") == 0) {
		replace_range(line_start(first - 1), line_end(last + 1), body);
		select_range(line_start(first - 1), line_start(first - 1) + g_utf8_strlen(body, -1));
	} else {
		text = g_strdup_printf("```\n%s\n```", body);
		replace_range(line_start(first), line_end(last), text);
		select_range(line_start(first) + 3, line_start(first) + 3); /* where the language goes */
		g_free(text);
	}
	g_free(above);
	g_free(below);
	g_free(body);
}

/* A rule on an empty line, else on a new paragraph after the current line. */
void on_md_rule(void)
{
	GtkTextIter iter;
	gint line;
	gchar *t;

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	line = gtk_text_iter_get_line(&iter);
	t = line_text(line);
	if (!*g_strstrip(t)) {
		replace_range(line_start(line), line_end(line), "---");
		select_range(line_start(line) + 3, line_start(line) + 3);
	} else {
		replace_range(line_end(line), line_end(line), "\n\n---\n");
		select_range(line_start(line + 3), line_start(line + 3));
	}
	g_free(t);
}

/* ---- tables ------------------------------------------------------------------------------ */

/* Cells of a table row: outer pipes dropped, "\|" and pipes inside `code` do not split. */
static GPtrArray *split_row(const gchar *line)
{
	GPtrArray *cells = g_ptr_array_new_with_free_func(g_free);
	gchar *t = g_strstrip(g_strdup(line));
	GString *cell = g_string_new(NULL);
	gboolean code = FALSE;
	gchar *p = t;
	gsize len = strlen(t);

	if (*p == '|')
		p++, len--;
	if (len && p[len - 1] == '|' && (len < 2 || p[len - 2] != '\\'))
		len--;
	for (gsize i = 0; i < len; i++) {
		if (p[i] == '\\' && i + 1 < len && p[i + 1] == '|') {
			g_string_append(cell, "\\|");
			i++;
		} else if (p[i] == '|' && !code) {
			g_ptr_array_add(cells, g_strstrip(g_string_free(cell, FALSE)));
			cell = g_string_new(NULL);
		} else {
			if (p[i] == '`')
				code = !code;
			g_string_append_c(cell, p[i]);
		}
	}
	g_ptr_array_add(cells, g_strstrip(g_string_free(cell, FALSE)));
	g_free(t);
	return cells;
}

static gboolean is_separator_row(GPtrArray *cells)
{
	for (guint i = 0; i < cells->len; i++) {
		const gchar *c = cells->pdata[i];
		if (!*c || strspn(c, ":-") != strlen(c) || !strchr(c, '-'))
			return FALSE;
	}
	return TRUE;
}

/* Lines [first, last] of the table around `line`, FALSE if `line` is not in a table. */
static gboolean table_bounds(gint line, gint *first, gint *last)
{
	gint lines = gtk_text_buffer_get_line_count(BUFFER);
	gchar *t;

	t = line_text(line);
	if (!strchr(t, '|')) {
		g_free(t);
		return FALSE;
	}
	g_free(t);
	for (*first = line; *first > 0; (*first)--) {
		t = line_text(*first - 1);
		gboolean in = strchr(t, '|') != NULL;
		g_free(t);
		if (!in)
			break;
	}
	for (*last = line; *last + 1 < lines; (*last)++) {
		t = line_text(*last + 1);
		gboolean in = strchr(t, '|') != NULL;
		g_free(t);
		if (!in)
			break;
	}
	return TRUE;
}

static void append_padded(GString *out, const gchar *cell, gint width, gchar align)
{
	gint pad = width - text_width(cell), left = align == 'r' ? pad : align == 'c' ? pad / 2 : 0;
	g_string_append_printf(out, "%*s%s%*s", left, "", cell, pad - left, "");
}

/* Pads the cells of the table at the cursor so the pipes line up. */
void on_md_align_table(void)
{
	GtkTextIter iter;
	gint first, last, line, cols = 0, sep = -1, cursor_line, cursor_col;
	GPtrArray *rows = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
	gint *widths;
	gchar *aligns;
	GString *out = g_string_new(NULL);

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	cursor_line = gtk_text_iter_get_line(&iter);
	cursor_col = gtk_text_iter_get_line_offset(&iter);
	if (!table_bounds(cursor_line, &first, &last)) {
		g_ptr_array_unref(rows);
		g_string_free(out, TRUE);
		return;
	}
	for (line = first; line <= last; line++) {
		gchar *t = line_text(line);
		GPtrArray *cells = split_row(t);
		g_free(t);
		if (sep < 0 && is_separator_row(cells))
			sep = line - first;
		cols = MAX(cols, (gint)cells->len);
		g_ptr_array_add(rows, cells);
	}
	widths = g_new0(gint, cols);
	aligns = g_new0(gchar, cols);
	for (guint r = 0; r < rows->len; r++) {
		GPtrArray *cells = rows->pdata[r];
		for (guint c = 0; c < cells->len; c++) {
			const gchar *cell = cells->pdata[c];
			if ((gint)r == sep) {
				gsize n = strlen(cell);
				aligns[c] = cell[0] == ':' && cell[n - 1] == ':' ? 'c' : cell[n - 1] == ':' ? 'r' : 'l';
			} else {
				widths[c] = MAX(widths[c], MAX(3, text_width(cell)));
			}
		}
	}
	for (guint r = 0; r < rows->len; r++) {
		GPtrArray *cells = rows->pdata[r];
		g_string_append(out, "|");
		for (gint c = 0; c < cols; c++) {
			const gchar *cell = (guint)c < cells->len ? cells->pdata[c] : "";
			if ((gint)r == sep) {
				gchar a = aligns[c] ? aligns[c] : 'l';
				g_string_append_c(out, a == 'c' ? ':' : '-');
				for (gint i = 0; i < widths[c]; i++)
					g_string_append_c(out, '-');
				g_string_append(out, a != 'l' ? ":|" : "-|");
			} else {
				g_string_append_c(out, ' ');
				append_padded(out, cell, widths[c], aligns[c]);
				g_string_append(out, " |");
			}
		}
		if (r + 1 < rows->len)
			g_string_append_c(out, '\n');
	}
	replace_range(line_start(first), line_end(last), out->str);
	gtk_text_buffer_get_iter_at_line(BUFFER, &iter, cursor_line);
	gtk_text_iter_set_line_offset(&iter, MIN(cursor_col, line_end(cursor_line) - line_start(cursor_line)));
	gtk_text_buffer_place_cursor(BUFFER, &iter);
	g_free(widths);
	g_free(aligns);
	g_ptr_array_unref(rows);
	g_string_free(out, TRUE);
}

/* Asks for the size and inserts an aligned empty table on its own lines. */
void on_md_table(void)
{
	GtkWidget *dialog, *grid, *cols_spin, *rows_spin, *label;
	GtkTextIter iter;
	gint line, cols, rows, at;
	gchar *t;
	GString *out;

	dialog = gtk_dialog_new_with_buttons(_("Insert Table"), GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL,
		_("_Cancel"), GTK_RESPONSE_CANCEL, _("_OK"), GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
	grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 8);
	cols_spin = gtk_spin_button_new_with_range(1, 20, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(cols_spin), 3);
	rows_spin = gtk_spin_button_new_with_range(1, 100, 1);
	gtk_spin_button_set_value(GTK_SPIN_BUTTON(rows_spin), 2);
	gtk_entry_set_activates_default(GTK_ENTRY(cols_spin), TRUE);
	gtk_entry_set_activates_default(GTK_ENTRY(rows_spin), TRUE);
	label = gtk_label_new_with_mnemonic(_("_Columns:"));
	gtk_label_set_mnemonic_widget(GTK_LABEL(label), cols_spin);
	gtk_grid_attach(GTK_GRID(grid), label, 0, 0, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), cols_spin, 1, 0, 1, 1);
	label = gtk_label_new_with_mnemonic(_("_Rows:"));
	gtk_label_set_mnemonic_widget(GTK_LABEL(label), rows_spin);
	gtk_grid_attach(GTK_GRID(grid), label, 0, 1, 1, 1);
	gtk_grid_attach(GTK_GRID(grid), rows_spin, 1, 1, 1, 1);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), grid);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_OK) {
		gtk_widget_destroy(dialog);
		return;
	}
	cols = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(cols_spin));
	rows = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(rows_spin));
	gtk_widget_destroy(dialog);

	out = g_string_new(NULL);
	for (gint r = -2; r < rows; r++) { /* header, separator, then empty rows */
		g_string_append(out, "|");
		for (gint c = 0; c < cols; c++) {
			gchar *head = g_strdup_printf(_("Column %d"), c + 1);
			gint width = MAX(text_width(head), 3);
			if (r == -2)
				g_string_append_printf(out, " %s |", head);
			else if (r == -1) {
				for (gint i = 0; i < width + 2; i++)
					g_string_append_c(out, '-');
				g_string_append_c(out, '|');
			} else
				g_string_append_printf(out, " %*s |", width, "");
			g_free(head);
		}
		if (r + 1 < rows)
			g_string_append_c(out, '\n');
	}
	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	line = gtk_text_iter_get_line(&iter);
	t = line_text(line);
	if (*g_strstrip(t)) { /* after the current paragraph line, separated by a blank line */
		g_string_prepend(out, "\n\n");
		at = line_end(line) + 2;
		replace_range(line_end(line), line_end(line), out->str);
	} else {
		at = line_start(line);
		replace_range(at, line_end(line), out->str);
	}
	g_free(t);
	t = g_strdup_printf(_("Column %d"), 1);
	select_range(at + 2, at + 2 + g_utf8_strlen(t, -1)); /* the first header, ready to be typed over */
	g_free(t);
	g_string_free(out, TRUE);
}

/* ---- keys: smart lists ------------------------------------------------------------------- */

/* Enter continues a list item (an empty item ends the list), Tab/Shift+Tab nest an item,
 * Ctrl+Enter ticks a task. Returns TRUE if the key was handled. */
gboolean mdtools_key_press(GtkWidget *view, GdkEventKey *event)
{
	GtkTextIter iter, sel;
	ListItem it;
	gint line, offset, start;
	gchar *t;
	gboolean handled = FALSE;
	const guint mods = event->state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK);

	if (!active || gtk_text_buffer_get_selection_bounds(BUFFER, &iter, &sel))
		return FALSE;
	if (event->keyval != GDK_KEY_Return && event->keyval != GDK_KEY_KP_Enter
		&& event->keyval != GDK_KEY_Tab && event->keyval != GDK_KEY_ISO_Left_Tab)
		return FALSE;
	line = gtk_text_iter_get_line(&iter);
	offset = gtk_text_iter_get_line_offset(&iter);
	start = line_start(line);
	t = line_text(line);
	if (!parse_list_item(t, &it)) {
		g_free(t);
		return FALSE;
	}

	if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) && mods == GDK_CONTROL_MASK) {
		if (it.task) { /* tick or untick */
			replace_range(start + it.task_pos + 1, start + it.task_pos + 2, it.checked ? " " : "x");
			gtk_text_buffer_get_iter_at_offset(BUFFER, &iter, start + offset);
			gtk_text_buffer_place_cursor(BUFFER, &iter);
		}
		handled = TRUE;
	} else if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) && !mods
		&& offset >= g_utf8_strlen(t, it.content)) {
		if (!t[it.content]) { /* an empty item ends the list */
			replace_range(start, start + g_utf8_strlen(t, -1), "");
		} else {
			gchar *marker = it.ordered ? g_strdup_printf("%d%c ", it.number + 1, it.mark)
			                           : g_strdup_printf("%c ", it.mark);
			gchar *next = g_strdup_printf("\n%.*s%s%s", it.indent, t, marker, it.task ? "[ ] " : "");
			replace_range(start + offset, start + offset, next);
			g_free(marker);
			g_free(next);
		}
		handled = TRUE;
	} else if (event->keyval == GDK_KEY_Tab && !mods) {
		/* one level deeper; a numbered item starts a new list there, so it becomes 1. */
		gint marker_len = it.ordered ? (gint)(strchr(t + it.indent, it.mark) - (t + it.indent)) : 0;
		gint shift = 2 + (it.ordered ? 1 - marker_len : 0);
		gchar *replacement = it.ordered ? g_strdup_printf("  %.*s1", it.indent, t) : g_strdup_printf("  %.*s", it.indent, t);
		replace_range(start, start + it.indent + marker_len, replacement);
		g_free(replacement);
		gtk_text_buffer_get_iter_at_offset(BUFFER, &iter, start + MAX(0, offset + shift));
		gtk_text_buffer_place_cursor(BUFFER, &iter);
		handled = TRUE;
	} else if (event->keyval == GDK_KEY_ISO_Left_Tab || (event->keyval == GDK_KEY_Tab && mods == GDK_SHIFT_MASK)) {
		gint drop = MIN(it.indent, t[0] == '\t' ? 1 : 2);
		if (drop)
			replace_range(start, start + drop, "");
		gtk_text_buffer_get_iter_at_offset(BUFFER, &iter, start + MAX(0, offset - drop));
		gtk_text_buffer_place_cursor(BUFFER, &iter);
		handled = TRUE;
	}
	if (handled)
		gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(view), gtk_text_buffer_get_insert(BUFFER));
	g_free(t);
	return handled;
}

/* ---- go to heading ----------------------------------------------------------------------- */

static void cb_heading_activated(GtkTreeView *tree, GtkTreePath *path, GtkTreeViewColumn *column, GtkWidget *dialog)
{
	(void)tree, (void)path, (void)column;
	gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
}

/* A list of the headings (outside code blocks); the chosen one goes to the top of the view. */
void on_md_goto_heading(void)
{
	GtkListStore *store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_INT);
	GtkWidget *dialog, *sw, *tree;
	GtkTreeIter row, current;
	GtkTextIter iter;
	gint lines = gtk_text_buffer_get_line_count(BUFFER), cursor, line, chosen = -1;
	gboolean fence = FALSE, have_current = FALSE;

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	cursor = gtk_text_iter_get_line(&iter);
	for (line = 0; line < lines; line++) {
		gchar *t = line_text(line), *s = t + strspn(t, " ");
		gint level = strspn(s, "#");
		if (g_str_has_prefix(s, "```") || g_str_has_prefix(s, "~~~"))
			fence = !fence;
		else if (!fence && level >= 1 && level <= 6 && (s[level] == ' ' || !s[level])) {
			gchar *title = g_strdup_printf("%*s%s", (level - 1) * 4, "", g_strstrip(s + level));
			gtk_list_store_append(store, &row);
			gtk_list_store_set(store, &row, 0, title, 1, line, -1);
			if (line <= cursor) {
				current = row;
				have_current = TRUE;
			}
			g_free(title);
		}
		g_free(t);
	}

	dialog = gtk_dialog_new_with_buttons(_("Go to Heading"), GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL,
		_("_Cancel"), GTK_RESPONSE_CANCEL, _("_OK"), GTK_RESPONSE_OK, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 360, 400);
	tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tree), FALSE);
	gtk_tree_view_append_column(GTK_TREE_VIEW(tree),
		gtk_tree_view_column_new_with_attributes(NULL, gtk_cell_renderer_text_new(), "text", 0, NULL));
	g_signal_connect(G_OBJECT(tree), "row-activated", G_CALLBACK(cb_heading_activated), dialog);
	sw = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_vexpand(sw, TRUE);
	gtk_container_add(GTK_CONTAINER(sw), tree);
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), sw);
	if (have_current || gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &current)) {
		GtkTreePath *path = gtk_tree_model_get_path(GTK_TREE_MODEL(store), &current);
		gtk_tree_view_set_cursor(GTK_TREE_VIEW(tree), path, NULL, FALSE);
		gtk_tree_path_free(path);
	}
	gtk_widget_show_all(dialog);
	gtk_widget_grab_focus(tree);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
		GtkTreeModel *model;
		if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), &model, &row))
			gtk_tree_model_get(model, &row, 1, &chosen, -1);
	}
	gtk_widget_destroy(dialog);
	g_object_unref(store);
	if (chosen >= 0) {
		gtk_text_buffer_get_iter_at_line(BUFFER, &iter, chosen);
		gtk_text_buffer_place_cursor(BUFFER, &iter);
		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(pub->mw->view), &iter, 0, TRUE, 0, 0);
		mdpreview_show_cursor();
	}
}

/* ---- state ------------------------------------------------------------------------------- */

/* Enables the Format menu (and its shortcuts) for Markdown files only. */
void mdtools_set_filename(const gchar *filename)
{
	gboolean markdown = filename && hl_lang_from_filename(filename) == HL_LANG_MARKDOWN;

	if (markdown == active)
		return;
	active = markdown;
	menu_set_markdown_sensitive(active);
	if (!active)
		mdpreview_show(FALSE);
}
