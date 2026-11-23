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

static gchar *editor_font; /* View -> Font, whatever is shown */

/* The editor's font: the one chosen; in Formatted Editing its size in the interface's family
 * (code and tables keep a monospace font through tags). */
void set_text_font_by_name(GtkWidget *widget, gchar *fontname)
{
	PangoFontDescription *font_desc;

	if (fontname != editor_font) {
		g_free(editor_font);
		editor_font = g_strdup(fontname);
	}
	font_desc = pango_font_description_from_string(editor_font);
	if (mdlive_proportional()) {
		gchar *ui_font = NULL;
		PangoFontDescription *ui;
		g_object_get(gtk_settings_get_default(), "gtk-font-name", &ui_font, NULL);
		ui = pango_font_description_from_string(ui_font ? ui_font : "Sans");
		pango_font_description_set_family(font_desc, pango_font_description_get_family(ui));
		pango_font_description_free(ui);
		g_free(ui_font);
	}
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_widget_override_font(widget, font_desc);
	pango_font_description_free(font_desc);
	G_GNUC_END_IGNORE_DEPRECATIONS
}

/* The font chosen for the editor, for the config file. */
const gchar *font_get_editor(void)
{
	return editor_font ? editor_font : "Monospace 12";
}

static gchar *get_font_name_by_selector(GtkWidget *window, gchar *current_fontname)
{
	GtkWidget *dialog;
	gchar *fontname;

	dialog = gtk_font_chooser_dialog_new(_("Font"),NULL);
	gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(window));
	gtk_font_chooser_set_font(GTK_FONT_CHOOSER(dialog), current_fontname);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK)
		fontname = gtk_font_chooser_get_font(GTK_FONT_CHOOSER(dialog));
	else
		fontname = NULL;
	gtk_widget_destroy(dialog);

	return fontname;
}

void change_text_font_by_selector(GtkWidget *widget)
{
	gchar *current_fontname, *fontname;

	current_fontname = g_strdup(font_get_editor());
	fontname = get_font_name_by_selector(
		gtk_widget_get_toplevel(widget), current_fontname);
	if (fontname) {
		set_text_font_by_name(widget, fontname);
		indent_refresh_tab_width(widget);
	}

	g_free(fontname);
	g_free(current_fontname);
}
