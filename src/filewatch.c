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
 * The open file changed by another program: a bar above the text offers to reload it (and says
 * so when unsaved changes would be lost) or to ignore it. Our own saves are told apart by the
 * file's modification time and size, recorded after opening and saving.
 */

#include "l3afpad.h"

static GFileMonitor *monitor;
static gchar *watched;
static guint64 known_time;     /* modification time in microseconds, 0: no file */
static goffset known_size;
static guint check_id;
static GtkWidget *bar, *message, *reload_button;

/* The file's modification time (µs) and size; FALSE when it is not there. */
static gboolean file_state(guint64 *time, goffset *size)
{
	GFile *file = g_file_new_for_path(watched);
	GFileInfo *info = g_file_query_info(file, G_FILE_ATTRIBUTE_TIME_MODIFIED "," G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC
		"," G_FILE_ATTRIBUTE_STANDARD_SIZE, G_FILE_QUERY_INFO_NONE, NULL, NULL);

	g_object_unref(file);
	if (!info)
		return FALSE;
	*time = g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_TIME_MODIFIED) * G_USEC_PER_SEC
		+ g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
	*size = g_file_info_get_size(info);
	g_object_unref(info);
	return TRUE;
}

static void remember_state(void)
{
	if (!file_state(&known_time, &known_size))
		known_time = 0, known_size = 0;
}

static gboolean cb_check(gpointer data)
{
	guint64 time = 0;
	goffset size = 0;
	gboolean exists;

	(void)data;
	check_id = 0;
	exists = file_state(&time, &size);
	if (!watched || (exists && time == known_time && size == known_size) || (!exists && !known_time))
		return G_SOURCE_REMOVE;
	if (!exists)
		gtk_label_set_text(GTK_LABEL(message), _("The file was deleted or renamed by another program."));
	else if (gtk_text_buffer_get_modified(pub->mw->buffer))
		gtk_label_set_text(GTK_LABEL(message),
			_("The file was changed by another program. Reloading it loses your unsaved changes."));
	else
		gtk_label_set_text(GTK_LABEL(message), _("The file was changed by another program."));
	gtk_widget_set_visible(reload_button, exists);
	gtk_widget_show(bar);
	return G_SOURCE_REMOVE;
}

/* Programs write files in several steps: look once they have stopped. */
static void cb_changed(GFileMonitor *m, GFile *file, GFile *other, GFileMonitorEvent event)
{
	(void)m, (void)file, (void)other, (void)event;
	if (check_id)
		g_source_remove(check_id);
	check_id = g_timeout_add(300, cb_check, NULL);
}

static void cb_response(GtkInfoBar *info_bar, gint response)
{
	gtk_widget_hide(GTK_WIDGET(info_bar));
	if (response == GTK_RESPONSE_ACCEPT && watched) { /* reload, the cursor where it was */
		GtkTextIter iter;
		gint offset;
		gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &iter, gtk_text_buffer_get_insert(pub->mw->buffer));
		offset = gtk_text_iter_get_offset(&iter);
		if (!file_open_real(pub->mw->view, pub->fi)) {
			undo_clear_all(pub->mw->buffer);
			gtk_text_buffer_get_iter_at_offset(pub->mw->buffer, &iter, offset);
			gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
			gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(pub->mw->buffer),
				0, TRUE, 0, 0.3);
		}
	} else
		remember_state(); /* ignored: until it changes again */
}

/* Watches `filename` (the file just opened or saved), or nothing. */
void filewatch_set(const gchar *filename)
{
	if (monitor) {
		g_file_monitor_cancel(monitor);
		g_clear_object(&monitor);
	}
	if (check_id) {
		g_source_remove(check_id);
		check_id = 0;
	}
	g_free(watched);
	watched = g_strdup(filename);
	if (bar)
		gtk_widget_hide(bar);
	if (!watched)
		return;
	remember_state();
	{
		GFile *file = g_file_new_for_path(watched);
		monitor = g_file_monitor_file(file, G_FILE_MONITOR_NONE, NULL, NULL);
		g_object_unref(file);
	}
	if (monitor)
		g_signal_connect(G_OBJECT(monitor), "changed", G_CALLBACK(cb_changed), NULL);
}

/* The hidden bar, above the text. */
GtkWidget *filewatch_create(void)
{
	bar = gtk_info_bar_new();
	gtk_info_bar_set_message_type(GTK_INFO_BAR(bar), GTK_MESSAGE_WARNING);
	message = gtk_label_new(NULL);
	gtk_label_set_line_wrap(GTK_LABEL(message), TRUE);
	gtk_label_set_xalign(GTK_LABEL(message), 0);
	gtk_container_add(GTK_CONTAINER(gtk_info_bar_get_content_area(GTK_INFO_BAR(bar))), message);
	reload_button = gtk_info_bar_add_button(GTK_INFO_BAR(bar), _("_Reload"), GTK_RESPONSE_ACCEPT);
	gtk_info_bar_add_button(GTK_INFO_BAR(bar), _("_Ignore"), GTK_RESPONSE_REJECT);
	g_signal_connect(G_OBJECT(bar), "response", G_CALLBACK(cb_response), NULL);
	gtk_widget_show_all(bar);
	gtk_widget_hide(bar);
	gtk_widget_set_no_show_all(bar, TRUE);
	return bar;
}
