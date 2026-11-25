/*
 *  L3afpad - GTK+ based simple text editor
 *  Copyright (C) 2004-2005 Tarot Osuji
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

#include "l3afpad.h"
/*
static void cb_scroll_event(GtkAdjustment *adj, GtkWidget *view)
{
	gtk_text_view_place_cursor_onscreen(GTK_TEXT_VIEW(view));
}
*/
/* Options -> Auto save on lost focus: only when no window of l3afpad is active any more, so not
 * when the focus goes to its own dialogs ("Save changes?" when closing, for one) or moves between
 * the editor, the preview and the outline. */
static gboolean cb_focus_save(gpointer data)
{
	GList *windows = gtk_window_list_toplevels();
	gboolean ours = FALSE;

	(void)data;
	for (GList *l = windows; l; l = l->next)
		ours |= gtk_window_is_active(l->data);
	g_list_free(windows);
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	if (!ours && pub->fi->filename && gtk_text_buffer_get_modified(pub->mw->buffer)
		&& gtk_toggle_action_get_active(GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/SaveOnFocus")))
		&& g_file_test(pub->fi->filename, G_FILE_TEST_EXISTS))
		on_file_save();
	G_GNUC_END_IGNORE_DEPRECATIONS
	return G_SOURCE_REMOVE;
}

static gboolean cb_window_focus_out(GtkWidget *window, GdkEventFocus *event)
{
	(void)window, (void)event;
	g_timeout_add(200, cb_focus_save, NULL); /* the next window has its focus by then */
	return FALSE;
}

MainWin *create_main_window(void)
{
	GtkWidget *vbox;
	GtkWidget *sw, *paned, *hbox;

	MainWin *mw = g_malloc(sizeof(MainWin));

	mw->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_widget_set_name(mw->window, PACKAGE_NAME);

	gtk_window_set_icon_name(GTK_WINDOW(mw->window), "l3afpad");
	gtk_window_set_default_icon_name(PACKAGE);

	g_signal_connect(G_OBJECT(mw->window), "delete-event",
		G_CALLBACK(on_file_quit), NULL);
	g_signal_connect_after(G_OBJECT(mw->window), "delete-event",
		G_CALLBACK(gtk_widget_hide_on_delete), NULL);
	g_signal_connect(G_OBJECT(mw->window), "focus-out-event", G_CALLBACK(cb_window_focus_out), NULL);

	vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(mw->window), vbox);

	mw->menubar = create_menu_bar(mw->window);
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_box_pack_start(GTK_BOX(vbox), gtk_ui_manager_get_widget(mw->menubar, "/M"), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(vbox), gtk_ui_manager_get_widget(mw->menubar, "/MdToolbar"), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(vbox), filewatch_create(), FALSE, FALSE, 0); /* "changed by another program" */
	G_GNUC_END_IGNORE_DEPRECATIONS

	sw = gtk_scrolled_window_new(NULL, NULL);
	gtk_widget_set_hexpand (sw, TRUE);
	gtk_widget_set_vexpand (sw, TRUE);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),
		GTK_POLICY_AUTOMATIC, GTK_POLICY_ALWAYS);
	gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw),
		GTK_SHADOW_IN);
	/* the editor, and the Markdown preview beside or below it (hidden until Format -> Preview or
	 * Split View) */
	paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
	gtk_paned_pack1(GTK_PANED(paned), sw, TRUE, FALSE);
	hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); /* Format -> Outline on the left */
	gtk_box_pack_start(GTK_BOX(hbox), mdtools_outline_create(), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(hbox), paned, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(vbox), hbox, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(vbox), statusbar_create(), FALSE, FALSE, 0); /* View -> Status Bar */

	mw->view = create_text_view();
	gtk_widget_set_margin_end(mw->view, 12);
	gtk_container_add(GTK_CONTAINER(sw), mw->view);
	mw->buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(mw->view));
	statusbar_attach(mw->buffer);
	gtk_widget_grab_focus(mw->view); /* not the Markdown toolbar */
	gtk_paned_pack2(GTK_PANED(paned), mdpreview_create(), TRUE, FALSE);

	return mw;
}

void set_main_window_title(void)
{
	gchar *title;

	title = get_file_basename(pub->fi->filename, TRUE);
	gtk_window_set_title(GTK_WINDOW(pub->mw->window), title);
	g_free(title);
	syntax_set_filename(pub->fi->filename);
	mdtools_set_filename(pub->fi->filename);
}
