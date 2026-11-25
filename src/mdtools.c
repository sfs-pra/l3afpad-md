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
#include "html2md.h"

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

/* `path` relative to the document's directory when it is inside it, else as it is. */
static gchar *document_relative(const gchar *path)
{
	gchar *dir = pub->fi->filename ? g_path_get_dirname(pub->fi->filename) : NULL, *rel = NULL;

	if (dir) {
		GFile *base = g_file_new_for_path(dir), *file = g_file_new_for_path(path);
		rel = g_file_get_relative_path(base, file);
		g_object_unref(file);
		g_object_unref(base);
		g_free(dir);
	}
	return rel ? rel : g_strdup(path);
}

/* "photo one.png" -> "photo one" */
static gchar *name_stem(const gchar *path)
{
	gchar *name = g_path_get_basename(path), *dot = strrchr(name, '.');

	if (dot && dot != name)
		*dot = '\0';
	return name;
}

/* ![alt](src); <...> keeps spaces and parentheses in a path. */
static gchar *image_markdown(const gchar *alt, const gchar *src)
{
	return g_strdup_printf(strpbrk(src, " ()") ? "![%s](<%s>)" : "![%s](%s)", alt, src);
}

/* Replaces [a, b) with the image and selects its alt text for retyping. */
static void insert_image(gint a, gint b, const gchar *alt, const gchar *src)
{
	gchar *text = image_markdown(alt, src);

	replace_range(a, b, text);
	select_range(a + 2, a + 2 + g_utf8_strlen(alt, -1));
	g_free(text);
}

/* An image file chosen in a dialog, relative to the document; NULL when cancelled. */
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
		gchar *chosen = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
		path = document_relative(chosen);
		g_free(chosen);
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
	gchar *sel, *src, *alt;

	gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	a = gtk_text_iter_get_offset(&s);
	b = gtk_text_iter_get_offset(&e);
	sel = text_between(a, b);
	if (strstr(sel, "://")) {
		src = g_strdup(sel);
		alt = g_strdup(_("image"));
	} else if ((src = choose_image()))
		alt = *sel ? g_strdup(sel) : name_stem(src);
	else {
		g_free(sel);
		return;
	}
	insert_image(a, b, alt, src);
	g_free(alt);
	g_free(src);
	g_free(sel);
}

/* Ctrl+V with an image (a screenshot) on the clipboard: saved as images/<document>-N.png next
 * to the document and inserted. Text on the clipboard is pasted as usual. */
/* An address pasted over selected text makes a link of it: [text](address). */
static gboolean paste_link(GtkClipboard *clipboard)
{
	GtkTextIter s, e;
	gchar *url, *sel, *link;
	gboolean done = FALSE;

	if (!gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e) || !(url = gtk_clipboard_wait_for_text(clipboard)))
		return FALSE;
	g_strstrip(url);
	if ((g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://") || g_str_has_prefix(url, "ftp://")
	     || g_str_has_prefix(url, "mailto:")) && !strpbrk(url, " \t\n")) {
		sel = gtk_text_buffer_get_text(BUFFER, &s, &e, FALSE);
		if (!strchr(sel, '\n')) {
			link = g_strdup_printf("[%s](%s)", sel, url);
			replace_range(gtk_text_iter_get_offset(&s), gtk_text_iter_get_offset(&e), link);
			g_free(link);
			done = TRUE;
		}
		g_free(sel);
	}
	g_free(url);
	return done;
}

static void cb_paste(GtkTextView *view)
{
	GtkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(view), GDK_SELECTION_CLIPBOARD);
	GdkPixbuf *image;
	GtkTextIter s, e;
	GError *error = NULL;
	gchar *dir, *stem, *path = NULL, *rel;

	if (active && gtk_clipboard_wait_is_text_available(clipboard) && paste_link(clipboard)) {
		g_signal_stop_emission_by_name(view, "paste-clipboard");
		return;
	}
	if (!active || gtk_clipboard_wait_is_text_available(clipboard) || !gtk_clipboard_wait_is_image_available(clipboard))
		return;
	g_signal_stop_emission_by_name(view, "paste-clipboard");
	if (!pub->fi->filename) {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_INFO, "%s",
			_("Save the document first: a pasted image is saved next to it."));
		return;
	}
	if (!(image = gtk_clipboard_wait_for_image(clipboard)))
		return;
	path = g_path_get_dirname(pub->fi->filename);
	dir = g_build_filename(path, "images", NULL);
	g_clear_pointer(&path, g_free);
	stem = name_stem(pub->fi->filename);
	g_mkdir_with_parents(dir, 0755);
	for (gint n = 1; !path || g_file_test(path, G_FILE_TEST_EXISTS); n++) {
		gchar *name = g_strdup_printf("%s-%d.png", stem, n);
		g_free(path);
		path = g_build_filename(dir, name, NULL);
		g_free(name);
	}
	if (gdk_pixbuf_save(image, path, "png", &error, NULL)) {
		rel = document_relative(path);
		gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
		insert_image(gtk_text_iter_get_offset(&s), gtk_text_iter_get_offset(&e), "", rel);
		g_free(rel);
	} else {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_ERROR, "%s", error->message);
		g_error_free(error);
	}
	g_free(path);
	g_free(stem);
	g_free(dir);
	g_object_unref(image);
}

static gboolean is_image(const gchar *path)
{
	gchar *type = g_content_type_guess(path, NULL, 0, NULL);
	gboolean image = g_str_has_prefix(type, "image/");

	g_free(type);
	return image;
}

/* Image files dropped on a Markdown document are inserted where they are dropped (x, y in the
 * view's widget coordinates), one per line. FALSE when not all of them are local images: the
 * files are then opened as before. */
gboolean mdtools_drop_files(gchar **uris, gint x, gint y)
{
	GString *out = g_string_new(NULL);
	GtkTextIter iter;
	gint bx, by;
	gboolean all = active && uris[0];

	for (gchar **u = uris; all && *u; u++) {
		gchar *path = g_filename_from_uri(*u, NULL, NULL), *rel, *alt, *md;
		if (!(all = path && is_image(path))) {
			g_free(path);
			break;
		}
		rel = document_relative(path);
		alt = name_stem(path);
		md = image_markdown(alt, rel);
		g_string_append_printf(out, "%s%s", out->len ? "\n" : "", md);
		g_free(md);
		g_free(alt);
		g_free(rel);
		g_free(path);
	}
	if (all) {
		gint at;
		gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(pub->mw->view), GTK_TEXT_WINDOW_WIDGET, x, y, &bx, &by);
		gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(pub->mw->view), &iter, bx, by);
		at = gtk_text_iter_get_offset(&iter);
		replace_range(at, at, out->str);
		select_range(at + (gint)g_utf8_strlen(out->str, -1), at + (gint)g_utf8_strlen(out->str, -1));
	}
	g_string_free(out, TRUE);
	return all;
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

/* Format -> Note Block: the selected lines (or an empty one) as a GitHub note block
 * "> [!NOTE]"; on a block's first line, only its type changes. */
void on_md_note(GtkAction *action)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	const gchar *name = gtk_action_get_name(action); /* "MdNote", "MdTip", "MdWarning" */
	G_GNUC_END_IGNORE_DEPRECATIONS
	const gchar *type = !strcmp(name, "MdTip") ? "TIP" : !strcmp(name, "MdWarning") ? "WARNING" : "NOTE";
	gint first, last, end;
	gchar *t, *s, *close;
	GString *out = g_string_new(NULL);

	selected_lines(&first, &last);
	t = line_text(first);
	s = t + strspn(t, " ");
	if (g_str_has_prefix(s, "> [!") && (close = strchr(s, ']'))) { /* already a note block */
		gint at = line_start(first) + g_utf8_pointer_to_offset(t, s + 4);
		replace_range(at, at + g_utf8_pointer_to_offset(s + 4, close), type);
		select_range(at, at + strlen(type));
		g_free(t);
		g_string_free(out, TRUE);
		return;
	}
	g_free(t);
	g_string_append_printf(out, "> [!%s]", type);
	for (gint line = first; line <= last; line++) {
		t = line_text(line);
		if (t[strspn(t, " ")] == '>') /* already quoted: becomes the block's body */
			g_string_append_printf(out, "\n%s", t);
		else
			g_string_append_printf(out, "\n>%s%s", *t || first == last ? " " : "", t);
		g_free(t);
	}
	replace_range(line_start(first), line_end(last), out->str);
	end = line_start(first) + g_utf8_strlen(out->str, -1);
	select_range(end, end); /* typing goes on in the block */
	g_string_free(out, TRUE);
}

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

/* ---- Edit -> Paste as Markdown -------------------------------------------------------------- */

/* What a browser, LibreOffice, Word or Google Docs copied, as Markdown: their text/html, converted
 * (html2md.c). Without HTML on the clipboard, a plain paste. */
void on_md_paste_markdown(void)
{
	GtkClipboard *clipboard = gtk_widget_get_clipboard(pub->mw->view, GDK_SELECTION_CLIPBOARD);
	GtkSelectionData *data = gtk_clipboard_wait_for_contents(clipboard, gdk_atom_intern_static_string("text/html"));
	const guchar *raw = data ? gtk_selection_data_get_data(data) : NULL;
	gint len = data ? gtk_selection_data_get_length(data) : 0;
	gchar *html = NULL, *md;
	GtkTextIter s, e;

	if (raw && len >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) /* Firefox: UTF-16 */
		html = g_convert((const gchar *)raw + 2, len - 2, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
	else if (raw && len >= 2 && raw[0] == 0xFE && raw[1] == 0xFF)
		html = g_convert((const gchar *)raw + 2, len - 2, "UTF-8", "UTF-16BE", NULL, NULL, NULL);
	else if (raw && len >= 2 && raw[1] == 0)
		html = g_convert((const gchar *)raw, len, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
	else if (raw && len > 0)
		html = g_strndup((const gchar *)raw, len);
	if (data)
		gtk_selection_data_free(data);
	if (!html || !g_utf8_validate(html, -1, NULL)) {
		g_free(html);
		g_signal_emit_by_name(pub->mw->view, "paste-clipboard");
		return;
	}
	md = html_to_markdown(html);
	gtk_text_buffer_get_selection_bounds(BUFFER, &s, &e);
	replace_range(gtk_text_iter_get_offset(&s), gtk_text_iter_get_offset(&e), md);
	gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(BUFFER));
	g_free(md);
	g_free(html);
}

/* ---- table of contents ------------------------------------------------------------------- */

#define TOC_START "<!-- toc -->"
#define TOC_END "<!-- /toc -->"

/* Markdown -> Insert Table of Contents: a list of links to the headings, nested by level, after
 * the title (a first-line level 1 heading) or at the start; between <!-- toc --> marks, so
 * that the command again brings it up to date in place. */
void on_md_toc(void)
{
	GHashTable *used = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	GString *toc = g_string_new(TOC_START "\n");
	gint lines = gtk_text_buffer_get_line_count(BUFFER), toc_first = -1, toc_last = -1, after = -1, top = 7;
	gboolean fence = FALSE, title = FALSE, first_text = TRUE;
	GPtrArray *found = g_ptr_array_new_with_free_func(g_free); /* "level\ttext\tslug", after the place */

	for (gint line = 0; line < lines; line++) {
		gchar *t = line_text(line), *s = t + strspn(t, " ");
		gint level = strspn(s, "#");

		if (g_str_has_prefix(s, TOC_START) && toc_first < 0)
			toc_first = line;
		else if (toc_first >= 0 && toc_last < 0 && g_str_has_prefix(s, TOC_END))
			toc_last = line;
		if (g_str_has_prefix(s, "```") || g_str_has_prefix(s, "~~~"))
			fence = !fence;
		else if (!fence && level >= 1 && level <= 6 && (s[level] == ' ' || !s[level])) {
			gchar *text = g_strstrip(g_strdup(s + level)), *plain, *slug;

			while (*text && text[strlen(text) - 1] == '#') /* closing #s */
				text[strlen(text) - 1] = '\0';
			g_strstrip(text);
			plain = mdhtml_heading_text(text);
			slug = mdhtml_slug(plain, used); /* numbered like the HTML and the preview do */
			if (first_text && level == 1 && !title) {
				title = TRUE;
				after = line;
			} else {
				/* a link in the heading: its text only, links do not nest */
				g_ptr_array_add(found, g_strdup_printf("%d\t%s\t%s", level, strchr(text, '[') ? plain : text, slug));
				top = MIN(top, level);
			}
			g_free(slug);
			g_free(plain);
			g_free(text);
		}
		if (*g_strstrip(t))
			first_text = FALSE;
		g_free(t);
	}
	for (guint i = 0; i < found->len; i++) {
		gchar **f = g_strsplit(found->pdata[i], "\t", 3);

		for (gint d = atoi(f[0]) - top; d > 0; d--)
			g_string_append(toc, "  ");
		g_string_append_printf(toc, "- [%s](#%s)\n", f[1], f[2]);
		g_strfreev(f);
	}
	g_string_append(toc, TOC_END);
	if (!found->len)
		run_dialog_message(pub->mw->window, GTK_MESSAGE_INFO, "%s", _("There are no headings for a table of contents."));
	else if (toc_first >= 0 && toc_last > toc_first) /* brought up to date */
		replace_range(line_start(toc_first), line_end(toc_last), toc->str);
	else if (after >= 0) { /* after the title */
		gchar *text = g_strconcat("\n\n", toc->str, NULL);
		replace_range(line_end(after), line_end(after), text);
		g_free(text);
	} else {
		gchar *text = g_strconcat(toc->str, "\n\n", NULL);
		replace_range(0, 0, text);
		g_free(text);
	}
	g_ptr_array_free(found, TRUE);
	g_string_free(toc, TRUE);
	g_hash_table_destroy(used);
}

/* Markdown -> Remove Table of Contents: the <!-- toc --> .. <!-- /toc --> lines and the blank
 * line after them. */
void on_md_toc_remove(void)
{
	gint lines = gtk_text_buffer_get_line_count(BUFFER), first = -1, last = -1;

	for (gint line = 0; line < lines && last < 0; line++) {
		gchar *t = line_text(line), *s = t + strspn(t, " ");

		if (first < 0 && g_str_has_prefix(s, TOC_START))
			first = line;
		else if (first >= 0 && g_str_has_prefix(s, TOC_END))
			last = line;
		g_free(t);
	}
	if (last < 0) {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_INFO, "%s", _("There is no table of contents made by l3afpad "
			"(between <!-- toc --> and <!-- /toc -->)."));
		return;
	}
	if (last + 1 < lines) {
		gchar *t = line_text(last + 1);
		if (!*g_strstrip(t))
			last++;
		g_free(t);
	}
	replace_range(line_start(first), last + 1 < lines ? line_start(last + 1) : line_end(last), "");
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

/* Which cell of a table row the character `offset` is in (0 = first), pipes in `code` and "\|"
 * not counting. */
static gint cell_at(const gchar *line, gint offset)
{
	const gchar *p = line + strspn(line, " ");
	gint pipes = 0, i = g_utf8_pointer_to_offset(line, p);
	gboolean code = FALSE, leading = *p == '|';

	for (; *p && i < offset; p = g_utf8_next_char(p), i++) {
		if (*p == '\\' && p[1] == '|')
			p++, i++;
		else if (*p == '`')
			code = !code;
		else if (*p == '|' && !code)
			pipes++;
	}
	return MAX(0, pipes - (leading ? 1 : 0));
}

/* What rewrite_table does besides lining the pipes up. */
typedef enum { TABLE_ALIGN, TABLE_ADD_ROW, TABLE_ADD_COLUMN, TABLE_DELETE_ROW, TABLE_DELETE_COLUMN,
	TABLE_COLUMN_LEFT, TABLE_COLUMN_RIGHT } TableOp;

/* Rewrites the table around `line` with the pipes lined up, after `op` on row `op_row` or column
 * `op_col` (a row is added after `op_row`, a column after `op_col`); then the cursor goes to cell
 * (`row`, `col`), its text selected; with `row` < 0 the cursor keeps its place. FALSE (nothing
 * done) when `line` is not in a table (lines with pipes and a "|---|" row) or `op` cannot be
 * done (the header row, the last column). Rows count from the table's first line. */
static gboolean rewrite_table(gint line, TableOp op, gint op_row, gint op_col, gint row, gint col)
{
	GtkTextIter iter;
	gint first, last, cols = 0, sep = -1, cursor_line, cursor_col, target = -1, target_len = 0;
	GPtrArray *rows;
	gint *widths;
	gchar *aligns;
	GString *out;

	if (!table_bounds(line, &first, &last))
		return FALSE;
	rows = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
	for (gint l = first; l <= last; l++) {
		gchar *t = line_text(l);
		GPtrArray *cells = split_row(t);
		g_free(t);
		if (sep < 0 && is_separator_row(cells))
			sep = l - first;
		cols = MAX(cols, (gint)cells->len);
		g_ptr_array_add(rows, cells);
	}
	if (sep < 0 || (op == TABLE_DELETE_ROW && op_row <= sep) || (op == TABLE_DELETE_COLUMN && cols < 2)
		|| (op == TABLE_COLUMN_LEFT && op_col < 1) || (op == TABLE_COLUMN_RIGHT && op_col + 1 >= cols)) {
		g_ptr_array_unref(rows);
		return FALSE;
	}
	for (guint r = 0; r < rows->len; r++) /* every row as wide as the table */
		while ((gint)((GPtrArray *)rows->pdata[r])->len < cols)
			g_ptr_array_add(rows->pdata[r], g_strdup((gint)r == sep ? "---" : ""));
	if (op == TABLE_ADD_ROW) {
		GPtrArray *cells = g_ptr_array_new_with_free_func(g_free);
		for (gint c = 0; c < cols; c++)
			g_ptr_array_add(cells, g_strdup(""));
		g_ptr_array_insert(rows, MAX(op_row, sep) + 1, cells);
	} else if (op == TABLE_DELETE_ROW)
		g_ptr_array_remove_index(rows, op_row);
	for (guint r = 0; r < rows->len; r++) {
		GPtrArray *cells = rows->pdata[r];
		if (op == TABLE_ADD_COLUMN)
			g_ptr_array_insert(cells, op_col + 1, g_strdup((gint)r == sep ? "---" : ""));
		else if (op == TABLE_DELETE_COLUMN)
			g_ptr_array_remove_index(cells, op_col);
		else if (op == TABLE_COLUMN_LEFT || op == TABLE_COLUMN_RIGHT) {
			gint other = op == TABLE_COLUMN_LEFT ? op_col - 1 : op_col + 1;
			gpointer swap = cells->pdata[op_col];
			cells->pdata[op_col] = cells->pdata[other];
			cells->pdata[other] = swap;
		}
	}
	cols += op == TABLE_ADD_COLUMN ? 1 : op == TABLE_DELETE_COLUMN ? -1 : 0;
	widths = g_new0(gint, cols);
	aligns = g_new0(gchar, cols);
	for (guint r = 0; r < rows->len; r++) {
		GPtrArray *cells = rows->pdata[r];
		for (guint c = 0; c < cells->len; c++) {
			const gchar *cell = cells->pdata[c];
			if ((gint)r == sep) {
				gsize n = strlen(cell);
				aligns[c] = cell[0] == ':' && cell[n - 1] == ':' ? 'c' : cell[n - 1] == ':' ? 'r' : 'l';
			} else
				widths[c] = MAX(widths[c], MAX(3, text_width(cell)));
		}
	}
	out = g_string_new(NULL);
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
				gint pad = widths[c] - text_width(cell), left = aligns[c] == 'r' ? pad : aligns[c] == 'c' ? pad / 2 : 0;
				g_string_append_c(out, ' ');
				if ((gint)r == row && c == col) {
					target = g_utf8_strlen(out->str, -1) + left;
					target_len = g_utf8_strlen(cell, -1);
				}
				append_padded(out, cell, widths[c], aligns[c]);
				g_string_append(out, " |");
			}
		}
		if (r + 1 < rows->len)
			g_string_append_c(out, '\n');
	}
	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	cursor_line = gtk_text_iter_get_line(&iter);
	cursor_col = gtk_text_iter_get_line_offset(&iter);
	replace_range(line_start(first), line_end(last), out->str);
	if (target >= 0)
		select_range(line_start(first) + target, line_start(first) + target + target_len);
	else {
		gtk_text_buffer_get_iter_at_line(BUFFER, &iter, cursor_line);
		gtk_text_iter_set_line_offset(&iter, MIN(cursor_col, line_end(cursor_line) - line_start(cursor_line)));
		gtk_text_buffer_place_cursor(BUFFER, &iter);
	}
	g_free(widths);
	g_free(aligns);
	g_ptr_array_unref(rows);
	g_string_free(out, TRUE);
	return TRUE;
}

/* The cursor's table row (from the table's first line) and cell; FALSE outside a table. */
static gboolean table_cursor(gint *row, gint *col, gint *first, gint *last, gint *sep)
{
	GtkTextIter iter;
	gint line;
	gchar *t;

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	line = gtk_text_iter_get_line(&iter);
	if (!table_bounds(line, first, last))
		return FALSE;
	*sep = -1;
	for (gint l = *first; l <= *last && *sep < 0; l++) {
		gchar *s = line_text(l);
		GPtrArray *cells = split_row(s);
		if (is_separator_row(cells))
			*sep = l - *first;
		g_ptr_array_unref(cells);
		g_free(s);
	}
	t = line_text(line);
	*row = line - *first;
	*col = cell_at(t, gtk_text_iter_get_line_offset(&iter));
	g_free(t);
	return *sep >= 0;
}

/* Tab: the next cell (after the last row's last cell, a new row), Shift+Tab: the previous one;
 * the table is lined up on the way. FALSE outside a table. */
static gboolean table_tab(gboolean back)
{
	gint row, col, first, last, sep, cols, add = -1;
	gchar *t;
	GPtrArray *cells;

	if (!table_cursor(&row, &col, &first, &last, &sep))
		return FALSE;
	t = line_text(first + sep);
	cells = split_row(t);
	cols = cells->len;
	g_ptr_array_unref(cells);
	g_free(t);
	if (row == sep) /* on the "|---|" row: as if after the header's last cell */
		row = 0, col = back ? 1 : cols - 1;
	if (back) {
		if (--col < 0) {
			row -= row - 1 == sep ? 2 : 1;
			col = cols - 1;
		}
		if (row < 0)
			row = 0, col = 0;
	} else if (++col >= cols) {
		col = 0;
		row += row + 1 == sep ? 2 : 1;
		if (row > last - first)
			add = last - first; /* past the end: a new row */
	}
	return rewrite_table(first, add >= 0 ? TABLE_ADD_ROW : TABLE_ALIGN, add, -1, row, col);
}

/* Pads the cells of the table at the cursor so the pipes line up. */
void on_md_align_table(void)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	rewrite_table(gtk_text_iter_get_line(&iter), TABLE_ALIGN, -1, -1, -1, -1);
}

/* A row under the cursor's (under the header in the header), the cursor in the same column. */
void on_md_table_add_row(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_ADD_ROW, row, -1, MAX(row, sep) + 1, col);
}

/* A column right of the cursor's, the cursor in it. */
void on_md_table_add_column(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_ADD_COLUMN, -1, col, row == sep ? 0 : row, col + 1);
}

/* The cursor's row (not the header), the cursor then on the same column of the next row, or of
 * the previous one at the end. */
void on_md_table_delete_row(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_DELETE_ROW, row, -1, row < last - first ? row : row - 1 > sep ? row - 1 : 0, col);
}

/* The cursor's column (not the only one). */
void on_md_table_delete_column(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_DELETE_COLUMN, -1, col, row == sep ? 0 : row, MAX(col - 1, 0));
}

/* The cursor's column one place left or right, the cursor going with it. */
void on_md_table_column_left(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_COLUMN_LEFT, -1, col, row == sep ? 0 : row, col - 1);
}

void on_md_table_column_right(void)
{
	gint row, col, first, last, sep;

	if (table_cursor(&row, &col, &first, &last, &sep))
		rewrite_table(first, TABLE_COLUMN_RIGHT, -1, col, row == sep ? 0 : row, col + 1);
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

/* Whether line text `t` is still part of a list whose items are at `indent`: an item there, or
 * anything indented deeper (nested items, continued text). */
static gboolean in_list_at(const gchar *t, gint indent)
{
	ListItem o;
	gint lead = strspn(t, " \t");

	if (parse_list_item(t, &o))
		return o.indent >= indent;
	return t[lead] && lead > indent;
}

/* Renumbers the numbered list whose items are at the indent of `line`'s item, from the first
 * item's number; joined to the edit before it in the undo history. */
static void renumber_list(gint line)
{
	ListItem it;
	GtkTextIter iter;
	GString *out;
	gchar *t = line_text(line);
	gint indent, first, last, lines = gtk_text_buffer_get_line_count(BUFFER), number = -1;
	gint cursor_line, cursor_col, shift = 0;
	gboolean changed = FALSE;

	if (!parse_list_item(t, &it) || !it.ordered) {
		g_free(t);
		return;
	}
	g_free(t);
	indent = it.indent;
	for (first = line; first > 0; first--) {
		gchar *p = line_text(first - 1);
		gboolean in = in_list_at(p, indent);
		g_free(p);
		if (!in)
			break;
	}
	for (last = line; last + 1 < lines; last++) {
		gchar *p = line_text(last + 1);
		gboolean in = in_list_at(p, indent);
		g_free(p);
		if (!in)
			break;
	}
	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	cursor_line = gtk_text_iter_get_line(&iter);
	cursor_col = gtk_text_iter_get_line_offset(&iter);
	out = g_string_new(NULL);
	for (gint l = first; l <= last; l++) {
		gchar *p = line_text(l);
		ListItem o;
		if (l > first)
			g_string_append_c(out, '\n');
		if (parse_list_item(p, &o) && o.ordered && o.indent == indent) {
			gint digits = strspn(p + o.indent, "0123456789");
			gchar *num;
			if (number < 0)
				number = o.number;
			num = g_strdup_printf("%d", number++);
			if (strncmp(p + o.indent, num, digits) || (gint)strlen(num) != digits)
				changed = TRUE;
			if (l == cursor_line && cursor_col > o.indent)
				shift = (gint)strlen(num) - digits;
			g_string_append_printf(out, "%.*s%s%s", o.indent, p, num, p + o.indent + digits);
			g_free(num);
		} else
			g_string_append(out, p);
		g_free(p);
	}
	if (changed) {
		undo_join_next(BUFFER);
		replace_range(line_start(first), line_end(last), out->str);
		gtk_text_buffer_get_iter_at_line(BUFFER, &iter, cursor_line);
		gtk_text_iter_set_line_offset(&iter, MIN(MAX(cursor_col + shift, 0), line_end(cursor_line) - line_start(cursor_line)));
		gtk_text_buffer_place_cursor(BUFFER, &iter);
	}
	g_string_free(out, TRUE);
}

/* The numbered list containing a line one level out from `line` (above it, less indented). */
static void renumber_outer_list(gint line)
{
	gchar *t = line_text(line);
	gint indent = strspn(t, " \t");

	g_free(t);
	for (gint l = line - 1; l >= 0; l--) {
		ListItem o;
		gchar *p = line_text(l);
		gboolean item = parse_list_item(p, &o), blank = !p[strspn(p, " \t")];
		g_free(p);
		if (blank)
			return;
		if (item && o.indent < indent) {
			renumber_list(l);
			return;
		}
	}
}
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

	if (!active)
		return FALSE;
	/* tables: Tab/Shift+Tab go from cell to cell (a cell's text is selected then), Ctrl+Enter
	 * adds a row */
	if (event->keyval == GDK_KEY_Tab && !mods && table_tab(FALSE))
		return TRUE;
	if ((event->keyval == GDK_KEY_ISO_Left_Tab || (event->keyval == GDK_KEY_Tab && mods == GDK_SHIFT_MASK))
		&& table_tab(TRUE))
		return TRUE;
	if ((event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) && mods == GDK_CONTROL_MASK) {
		gint row, col, first, last, sep;
		if (table_cursor(&row, &col, &first, &last, &sep)) {
			on_md_table_add_row();
			return TRUE;
		}
	}
	if (gtk_text_buffer_get_selection_bounds(BUFFER, &iter, &sel)) {
		/* a mark typed over a selection wraps it: *text*, `text`, [text]...; the text stays
		 * selected, so ** is two of them */
		static const gchar *pairs[][2] = { { "*", "*" }, { "_", "_" }, { "`", "`" }, { "~", "~" },
			{ "[", "]" }, { "(", ")" }, { "\"", "\"" }, { "<", ">" } };
		gunichar c = gdk_keyval_to_unicode(event->keyval);

		for (guint i = 0; c && !(mods & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) && i < G_N_ELEMENTS(pairs); i++)
			if (c == (gunichar)pairs[i][0][0]) {
				gint s = gtk_text_iter_get_offset(&iter), e = gtk_text_iter_get_offset(&sel);
				gchar *inner = gtk_text_buffer_get_text(BUFFER, &iter, &sel, FALSE);
				gchar *text = g_strconcat(pairs[i][0], inner, pairs[i][1], NULL);

				replace_range(s, e, text);
				gtk_text_buffer_get_iter_at_offset(BUFFER, &iter, s + 1);
				gtk_text_buffer_get_iter_at_offset(BUFFER, &sel, e + 1);
				gtk_text_buffer_select_range(BUFFER, &iter, &sel);
				g_free(text);
				g_free(inner);
				return TRUE;
			}
		return FALSE;
	}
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
			renumber_list(line + 1); /* the items after the new one */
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
		renumber_list(line);       /* among the nested items */
		renumber_outer_list(line); /* the list it left */
		handled = TRUE;
	} else if (event->keyval == GDK_KEY_ISO_Left_Tab || (event->keyval == GDK_KEY_Tab && mods == GDK_SHIFT_MASK)) {
		gint drop = MIN(it.indent, t[0] == '\t' ? 1 : 2);
		if (drop)
			replace_range(start, start + drop, "");
		gtk_text_buffer_get_iter_at_offset(BUFFER, &iter, start + MAX(0, offset - drop));
		gtk_text_buffer_place_cursor(BUFFER, &iter);
		if (drop) {
			renumber_list(line);     /* among the items it joined */
			renumber_list(line + 1); /* the nested ones it left, if any */
		}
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

/* The headings (outside code blocks) as rows of title (indented by level) and line; `current`
 * gets the last one at or above `cursor_line`. Returns whether there is one. */
static gboolean list_headings(GtkListStore *store, gint cursor_line, GtkTreeIter *current)
{
	gint lines = gtk_text_buffer_get_line_count(BUFFER);
	gboolean fence = FALSE, found = FALSE;
	GtkTreeIter row;

	for (gint line = 0; line < lines; line++) {
		gchar *t = line_text(line), *s = t + strspn(t, " ");
		gint level = strspn(s, "#");
		if (g_str_has_prefix(s, "```") || g_str_has_prefix(s, "~~~"))
			fence = !fence;
		else if (!fence && level >= 1 && level <= 6 && (s[level] == ' ' || !s[level])) {
			gchar *title = g_strdup_printf("%*s%s", (level - 1) * 4, "", g_strstrip(s + level));
			gtk_list_store_append(store, &row);
			gtk_list_store_set(store, &row, 0, title, 1, line, -1);
			if (line <= cursor_line) {
				*current = row;
				found = TRUE;
			}
			g_free(title);
		}
		g_free(t);
	}
	return found;
}

static gint cursor_line(void)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_mark(BUFFER, &iter, gtk_text_buffer_get_insert(BUFFER));
	return gtk_text_iter_get_line(&iter);
}

/* The heading on `line` at the top of the editor, and of the preview when it is shown. */
static void go_to_line(gint line)
{
	GtkTextIter iter;

	gtk_text_buffer_get_iter_at_line(BUFFER, &iter, line);
	gtk_text_buffer_place_cursor(BUFFER, &iter);
	gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(pub->mw->view), &iter, 0, TRUE, 0, 0);
	mdpreview_show_cursor(); /* the preview alone: it goes there too */
}

/* A list of the headings; the chosen one goes to the top of the view. */
void on_md_goto_heading(void)
{
	GtkListStore *store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_INT);
	GtkWidget *dialog, *sw, *tree;
	GtkTreeIter row, current;
	gint chosen = -1;
	gboolean have_current = list_headings(store, cursor_line(), &current);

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
	if (chosen >= 0)
		go_to_line(chosen);
}

/* ---- outline ----------------------------------------------------------------------------- */

static GtkWidget *outline_sw, *outline_tree;
static GtkListStore *outline_store;
static gboolean outline_on; /* Format -> Outline */
static guint outline_id;

/* Selects the heading the cursor is under, without moving anything. */
static void outline_follow_cursor(void)
{
	GtkTreeIter row, current;
	gint line = cursor_line(), heading;
	gboolean found = FALSE;
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(outline_tree));

	for (gboolean ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(outline_store), &row); ok;
		ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(outline_store), &row)) {
		gtk_tree_model_get(GTK_TREE_MODEL(outline_store), &row, 1, &heading, -1);
		if (heading > line)
			break;
		current = row;
		found = TRUE;
	}
	if (found) {
		GtkTreePath *path = gtk_tree_model_get_path(GTK_TREE_MODEL(outline_store), &current);
		gtk_tree_selection_select_iter(selection, &current);
		gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(outline_tree), path, NULL, FALSE, 0, 0);
		gtk_tree_path_free(path);
	} else
		gtk_tree_selection_unselect_all(selection);
}

static gboolean cb_outline_refresh(gpointer data)
{
	GtkTreeIter current;

	(void)data;
	outline_id = 0;
	if (!gtk_widget_get_visible(outline_sw))
		return G_SOURCE_REMOVE;
	gtk_list_store_clear(outline_store);
	list_headings(outline_store, -1, &current);
	outline_follow_cursor();
	return G_SOURCE_REMOVE;
}

/* Insert or Remove Table of Contents, whichever applies: is there a <!-- toc --> line? */
static guint toc_id;

static gboolean cb_toc_actions(gpointer data)
{
	GtkTextIter start, found;
	gboolean present = FALSE;

	(void)data;
	toc_id = 0;
	gtk_text_buffer_get_start_iter(BUFFER, &start);
	while (!present && gtk_text_iter_forward_search(&start, TOC_START, GTK_TEXT_SEARCH_TEXT_ONLY, &found, &start, NULL)) {
		GtkTextIter line = found;
		gchar *before;

		gtk_text_iter_set_line_offset(&line, 0);
		before = gtk_text_buffer_get_text(BUFFER, &line, &found, FALSE);
		present = !*g_strstrip(before); /* at the start of its line, as the commands look for it */
		g_free(before);
	}
	menu_set_toc(present);
	return G_SOURCE_REMOVE;
}

static void toc_actions_later(void)
{
	if (toc_id)
		g_source_remove(toc_id);
	toc_id = g_timeout_add(300, cb_toc_actions, NULL);
}

static void cb_outline_changed(GtkTextBuffer *buffer)
{
	(void)buffer;
	toc_actions_later();
	if (gtk_widget_get_visible(outline_sw)) {
		if (outline_id)
			g_source_remove(outline_id);
		outline_id = g_timeout_add(400, cb_outline_refresh, NULL);
	}
}

static void cb_outline_mark_set(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark)
{
	(void)iter;
	if (mark == gtk_text_buffer_get_insert(buffer) && gtk_widget_get_visible(outline_sw) && !outline_id)
		outline_follow_cursor();
}

/* A click on a heading goes there, like Go to Heading. */
static void cb_outline_activated(GtkTreeView *tree, GtkTreePath *path)
{
	GtkTreeIter row;
	gint line;

	if (gtk_tree_model_get_iter(gtk_tree_view_get_model(tree), &row, path)) {
		gtk_tree_model_get(gtk_tree_view_get_model(tree), &row, 1, &line, -1);
		go_to_line(line);
		if (gtk_widget_get_visible(gtk_widget_get_parent(pub->mw->view)))
			gtk_widget_grab_focus(pub->mw->view);
	}
}

static void outline_update(void)
{
	gtk_widget_set_visible(outline_sw, active && outline_on);
	if (active && outline_on)
		cb_outline_refresh(NULL);
}

/* The hidden side panel listing the headings of a Markdown document. */
GtkWidget *mdtools_outline_create(void)
{
	outline_store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_INT);
	outline_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(outline_store));
	gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(outline_tree), FALSE);
	gtk_tree_view_set_activate_on_single_click(GTK_TREE_VIEW(outline_tree), TRUE);
	gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(outline_tree), 0);
	gtk_tree_view_append_column(GTK_TREE_VIEW(outline_tree), gtk_tree_view_column_new_with_attributes(NULL,
		g_object_new(GTK_TYPE_CELL_RENDERER_TEXT, "ellipsize", PANGO_ELLIPSIZE_END, NULL), "text", 0, NULL));
	g_signal_connect(G_OBJECT(outline_tree), "row-activated", G_CALLBACK(cb_outline_activated), NULL);
	outline_sw = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(outline_sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(outline_sw), GTK_SHADOW_IN);
	gtk_widget_set_size_request(outline_sw, 180, -1);
	gtk_container_add(GTK_CONTAINER(outline_sw), outline_tree);
	gtk_widget_show(outline_tree);
	gtk_widget_set_no_show_all(outline_sw, TRUE);
	return outline_sw;
}

void on_md_outline(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	outline_on = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdOutline")));
	G_GNUC_END_IGNORE_DEPRECATIONS
	outline_update();
}

/* ---- state ------------------------------------------------------------------------------- */

/* Enables the Format menu (and its shortcuts) for Markdown files only: by name or picked in the
 * language menu. */
void mdtools_set_filename(const gchar *filename)
{
	static gboolean connected;
	gboolean markdown = syntax_get_language() == HL_LANG_MARKDOWN;

	if (!connected) {
		g_signal_connect(G_OBJECT(pub->mw->view), "paste-clipboard", G_CALLBACK(cb_paste), NULL);
		g_signal_connect(G_OBJECT(BUFFER), "changed", G_CALLBACK(cb_outline_changed), NULL);
		g_signal_connect(G_OBJECT(BUFFER), "mark-set", G_CALLBACK(cb_outline_mark_set), NULL);
		connected = TRUE;
	}
	if (markdown == active) {
		outline_update(); /* another Markdown file */
		return;
	}
	active = markdown;
	cb_toc_actions(NULL);
	menu_set_markdown_sensitive(active);
	mdpreview_set_active(active);
	mdlive_set_active(active);
	outline_update();
}
