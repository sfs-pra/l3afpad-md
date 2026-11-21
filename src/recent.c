/*
 * L3afpad - GTK+ based simple text editor
 * Copyright (C) 2004-2005 Tarot Osuji
 * Copyright (C)      2026 Nube
 */

/*
 * File -> Recent Files, through GTK's recent files list (~/.local/share/recently-used.xbel),
 * so it survives restarts and the menu is always up to date. Only files used by l3afpad show.
 */

#include "l3afpad.h"

void recent_add_file(const gchar *filename)
{
	gchar *uri;

	if (!filename || filename[0] == '\0')
		return;
	uri = g_filename_to_uri(filename, NULL, NULL);
	if (uri)
		gtk_recent_manager_add_item(gtk_recent_manager_get_default(), uri);
	g_free(uri);
}

static void cb_item_activated(GtkRecentChooser *chooser)
{
	gchar *uri = gtk_recent_chooser_get_current_uri(chooser);
	gchar *filename = uri ? g_filename_from_uri(uri, NULL, NULL) : NULL;

	if (filename)
		on_file_open_recent(filename);
	g_free(filename);
	g_free(uri);
}

GtkWidget *recent_create_menu(void)
{
	GtkWidget *menu = gtk_recent_chooser_menu_new();
	GtkRecentFilter *filter = gtk_recent_filter_new();

	gtk_recent_filter_add_application(filter, g_get_application_name());
	gtk_recent_chooser_add_filter(GTK_RECENT_CHOOSER(menu), filter);
	gtk_recent_chooser_set_limit(GTK_RECENT_CHOOSER(menu), MAX_RECENT_FILES);
	gtk_recent_chooser_set_sort_type(GTK_RECENT_CHOOSER(menu), GTK_RECENT_SORT_MRU);
	gtk_recent_chooser_set_local_only(GTK_RECENT_CHOOSER(menu), TRUE);
	gtk_recent_chooser_set_show_not_found(GTK_RECENT_CHOOSER(menu), FALSE);
	g_signal_connect(G_OBJECT(menu), "item-activated", G_CALLBACK(cb_item_activated), NULL);
	return menu;
}
