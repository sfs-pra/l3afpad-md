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
 * Edit -> Toggle Comment (Ctrl+/), Duplicate Line (Ctrl+D), Move Line Up/Down (Alt+Up/Down):
 * on the cursor's line, or on all the lines the selection touches.
 */

#include <string.h>
#include "l3afpad.h"

#define BUFFER (pub->mw->buffer)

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

/* Offsets of the start of line `first` and of the end of line `last` (before its newline). */
static void lines_bounds(gint first, gint last, gint *start, gint *end)
{
	GtkTextIter s, e;

	gtk_text_buffer_get_iter_at_line(BUFFER, &s, first);
	gtk_text_buffer_get_iter_at_line(BUFFER, &e, last);
	if (!gtk_text_iter_ends_line(&e))
		gtk_text_iter_forward_to_line_end(&e);
	*start = gtk_text_iter_get_offset(&s);
	*end = gtk_text_iter_get_offset(&e);
}

static gchar *text_between(gint start, gint end)
{
	GtkTextIter s, e;

	gtk_text_buffer_get_iter_at_offset(BUFFER, &s, start);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &e, end);
	return gtk_text_buffer_get_text(BUFFER, &s, &e, FALSE);
}

/* One step in the undo history. */
static void replace_range(gint start, gint end, const gchar *text)
{
	GtkTextIter s, e;

	undo_break_sequence();
	clear_current_keyval();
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

/* Lines first..last selected whole, the cursor at the end of the last. */
static void select_lines(gint first, gint last)
{
	GtkTextIter s, e;
	gint start, end;

	lines_bounds(first, last, &start, &end);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &s, start);
	gtk_text_buffer_get_iter_at_offset(BUFFER, &e, end);
	gtk_text_buffer_select_range(BUFFER, &e, &s);
	gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(BUFFER));
}

/* Where the cursor was, to put it back on the line it moved to when nothing was selected. */
typedef struct {
	gboolean selection;
	gint line, column;
} Cursor;

static Cursor cursor_now(void)
{
	GtkTextIter s, e;
	Cursor c;

	c.selection = gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	gtk_text_buffer_get_iter_at_mark(BUFFER, &s, gtk_text_buffer_get_insert(BUFFER));
	c.line = gtk_text_iter_get_line(&s);
	c.column = gtk_text_iter_get_line_offset(&s);
	return c;
}

/* The lines first..last selected again, or the cursor `shift` lines from where it was. */
static void restore(Cursor c, gint first, gint last, gint shift)
{
	GtkTextIter iter;

	if (c.selection) {
		select_lines(first, last);
		return;
	}
	gtk_text_buffer_get_iter_at_line(BUFFER, &iter, c.line + shift);
	if (gtk_text_iter_get_chars_in_line(&iter) > c.column)
		gtk_text_iter_set_line_offset(&iter, c.column);
	else if (!gtk_text_iter_ends_line(&iter))
		gtk_text_iter_forward_to_line_end(&iter);
	gtk_text_buffer_place_cursor(BUFFER, &iter);
	gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(BUFFER));
}

/* ---- comments --------------------------------------------------------------------------- */

/* The language's line comment ("#", "//"), or for Markdown an HTML comment around the line. */
static gboolean comment_marks(const gchar **open, const gchar **close)
{
	*close = "";
	switch (syntax_get_language()) {
	case HL_LANG_C: case HL_LANG_JS: case HL_LANG_JSON:
		*open = "//";
		return TRUE;
	case HL_LANG_MARKDOWN:
		*open = "<!--";
		*close = "-->";
		return TRUE;
	case HL_LANG_DIFF:
		return FALSE;
	default: /* sh, Python, YAML, INI, Makefile, and plain text */
		*open = "#";
		return TRUE;
	}
}

static gboolean is_commented(const gchar *line, const gchar *open, const gchar *close)
{
	const gchar *p = line + strspn(line, " \t");
	gsize n = strlen(p);

	while (n && (p[n - 1] == ' ' || p[n - 1] == '\t'))
		n--;
	return g_str_has_prefix(p, open) && (!*close || (n >= strlen(open) + strlen(close)
		&& !strncmp(p + n - strlen(close), close, strlen(close))));
}

void on_edit_comment(void)
{
	const gchar *open, *close;
	gint first, last, start, end, indent = G_MAXINT;
	gchar *text, **lines;
	gboolean all = TRUE, any = FALSE;
	GString *out = g_string_new(NULL);
	Cursor c = cursor_now();

	if (!comment_marks(&open, &close))
		return;
	selected_lines(&first, &last);
	lines_bounds(first, last, &start, &end);
	text = text_between(start, end);
	lines = g_strsplit(text, "\n", -1);
	for (gint i = 0; lines[i]; i++) {
		gint lead = strspn(lines[i], " \t");

		if (!lines[i][lead])
			continue; /* blank lines stay as they are */
		any = TRUE;
		all &= is_commented(lines[i], open, close);
		indent = MIN(indent, lead);
	}
	for (gint i = 0; lines[i]; i++) {
		gchar *l = lines[i];
		gint lead = strspn(l, " \t");

		if (i)
			g_string_append_c(out, '\n');
		if (!any || !l[lead]) {
			g_string_append(out, l);
		} else if (all) { /* uncomment: the marks and one space after or before them */
			gchar *body = l + lead + strlen(open);
			gsize n;

			if (*body == ' ')
				body++;
			n = strlen(body);
			while (n && (body[n - 1] == ' ' || body[n - 1] == '\t'))
				n--;
			if (*close) {
				n -= strlen(close);
				if (n && body[n - 1] == ' ')
					n--;
			}
			g_string_append_len(out, l, lead);
			g_string_append_len(out, body, n);
		} else { /* comment, the marks lined up at the least indentation */
			g_string_append_len(out, l, indent);
			g_string_append_printf(out, "%s %s%s%s", open, l + indent, *close ? " " : "", close);
		}
	}
	if (any) {
		replace_range(start, end, out->str);
		restore(c, first, last, 0);
	}
	g_string_free(out, TRUE);
	g_strfreev(lines);
	g_free(text);
}

/* ---- duplicate and move ----------------------------------------------------------------- */

void on_edit_duplicate(void)
{
	gint first, last, start, end;
	gchar *text, *twice;
	Cursor c = cursor_now();

	selected_lines(&first, &last);
	lines_bounds(first, last, &start, &end);
	text = text_between(start, end);
	twice = g_strconcat(text, "\n", text, NULL);
	replace_range(start, end, twice);
	restore(c, last + 1, last + 1 + last - first, last - first + 1); /* on the copy */
	g_free(twice);
	g_free(text);
}

/* The lines swap places with the one above (-1) or below (1). */
static void move_lines(gint step)
{
	gint first, last, start, end, lines = gtk_text_buffer_get_line_count(BUFFER);
	gchar *block, *other, *text;
	Cursor c = cursor_now();

	selected_lines(&first, &last);
	if ((step < 0 && first == 0) || (step > 0 && last >= lines - 1))
		return;
	if (step < 0) {
		lines_bounds(first - 1, first - 1, &start, &end);
		other = text_between(start, end);
		lines_bounds(first, last, &start, &end);
		block = text_between(start, end);
		lines_bounds(first - 1, last, &start, &end);
		text = g_strconcat(block, "\n", other, NULL);
	} else {
		lines_bounds(last + 1, last + 1, &start, &end);
		other = text_between(start, end);
		lines_bounds(first, last, &start, &end);
		block = text_between(start, end);
		lines_bounds(first, last + 1, &start, &end);
		text = g_strconcat(other, "\n", block, NULL);
	}
	replace_range(start, end, text);
	restore(c, first + step, last + step, step);
	g_free(text);
	g_free(block);
	g_free(other);
}

void on_edit_move_up(void)
{
	move_lines(-1);
}

void on_edit_move_down(void)
{
	move_lines(1);
}
