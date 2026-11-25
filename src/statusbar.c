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
 * View -> Status Bar: "Line 4, Column 18 | Words: 24 | UTF-8" under the editor. The words are
 * counted a moment after typing stops, not on every key.
 */

#include "l3afpad.h"

static GtkWidget *bar, *label;
static gint words = -1;	/* -1: to be counted */
static guint update_id;

static gint count_words(void)
{
	GtkTextIter start, end;
	gchar *text, *p;
	gboolean in_word = FALSE;
	gint n = 0;

	gtk_text_buffer_get_bounds(pub->mw->buffer, &start, &end);
	text = gtk_text_buffer_get_text(pub->mw->buffer, &start, &end, FALSE);
	for (p = text; *p; p = g_utf8_next_char(p)) {
		gunichar c = g_utf8_get_char(p);
		gboolean letter = g_unichar_isalnum(c) || c == '_' || c == '\'' || c == 0x2019;

		if (letter && !in_word)
			n++;
		in_word = letter;
	}
	g_free(text);
	return n;
}

static gboolean cb_update(gpointer data)
{
	GtkTextIter iter;
	gchar *text;
	const gchar *charset = pub->fi->charset ? pub->fi->charset : "UTF-8";

	(void)data;
	update_id = 0;
	if (!gtk_widget_get_visible(bar))
		return G_SOURCE_REMOVE;
	if (words < 0)
		words = count_words();
	gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &iter, gtk_text_buffer_get_insert(pub->mw->buffer));
	text = g_strdup_printf(_("Line %d, Column %d  |  Words: %d  |  %s"), gtk_text_iter_get_line(&iter) + 1,
		gtk_text_iter_get_line_offset(&iter) + 1, words, charset);
	gtk_label_set_text(GTK_LABEL(label), text);
	g_free(text);
	return G_SOURCE_REMOVE;
}

/* The cursor moved: soon; the text changed: once typing pauses. */
static void schedule(guint delay)
{
	if (update_id)
		g_source_remove(update_id);
	update_id = g_timeout_add(delay, cb_update, NULL);
}

static void cb_changed(void)
{
	words = -1;
	schedule(400);
}

static void cb_mark_set(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark)
{
	(void)iter;
	if (mark == gtk_text_buffer_get_insert(buffer))
		schedule(words < 0 ? 400 : 50);
}

GtkWidget *statusbar_create(void)
{
	bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	label = gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(label), 1);
	g_object_set(label, "margin-start", 8, "margin-end", 12, "margin-top", 2, "margin-bottom", 2, NULL);
	gtk_style_context_add_class(gtk_widget_get_style_context(label), "dim-label");
	gtk_box_pack_end(GTK_BOX(bar), label, TRUE, TRUE, 0);
	gtk_widget_show_all(bar);
	gtk_widget_set_no_show_all(bar, TRUE);
	return bar;
}

/* After the editor is made. */
void statusbar_attach(GtkTextBuffer *buffer)
{
	g_signal_connect(G_OBJECT(buffer), "changed", G_CALLBACK(cb_changed), NULL);
	g_signal_connect(G_OBJECT(buffer), "mark-set", G_CALLBACK(cb_mark_set), NULL);
}

/* View -> Status Bar; also another file opened (its charset). */
void statusbar_show(gboolean on)
{
	gtk_widget_set_visible(bar, on);
	words = -1;
	schedule(0);
}

void on_option_statusbar(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	statusbar_show(gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/StatusBar"))));
	G_GNUC_END_IGNORE_DEPRECATIONS
}
