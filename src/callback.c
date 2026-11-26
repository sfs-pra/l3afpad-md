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
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_selection_bound(GtkTextBuffer *buffer, gint start, gint end)
{
	GtkTextIter start_iter, end_iter;

	gtk_text_buffer_get_iter_at_offset(buffer, &start_iter, start);
	if (end < 0)
		gtk_text_buffer_get_end_iter(buffer, &end_iter);
	else
		gtk_text_buffer_get_iter_at_offset(buffer, &end_iter, end);
	gtk_text_buffer_place_cursor(buffer, &end_iter);
	gtk_text_buffer_move_mark_by_name(buffer, "selection_bound", &start_iter);
}

void on_file_new(void)
{
	gchar *comline;
	gchar *option = "";

	save_config_file();
	if (pub->fi->charset_flag)
		option = g_strdup_printf(" --codeset=%s", pub->fi->charset);
	
	comline = g_strdup_printf("%s%s", PACKAGE, option);
	g_spawn_command_line_async(comline, NULL);
	
	if (pub->fi->charset_flag)
		g_free(option);
	g_free(comline);
}

void on_file_open(void)
{
#ifdef ENABLE_CSDI
	FileInfo *fi = get_fileinfo_from_selector(pub->fi, OPEN);
	if (fi) {
		gchar *option = g_strdup_printf("--codeset=%s ", fi->charset);
		gchar *comline = g_strdup_printf("%s %s%s", PACKAGE, fi->charset ? option : "", fi->filename);
		
		save_config_file();
		recent_add_file(fi->filename);
		g_spawn_command_line_async(comline, NULL);
		
		g_free(option);
		g_free(comline);
		g_free(fi);
	}
#else
	if (check_text_modification())
		return;

	FileInfo *fi = get_fileinfo_from_selector(pub->fi, OPEN);
	if (fi) {
		if (file_open_real(pub->mw->view, fi)) {
			g_free(fi);
		} else {
			g_free(pub->fi);
			pub->fi = fi;
			undo_clear_all(pub->mw->buffer);
			recent_add_file(fi->filename);
			force_call_cb_modified_changed(pub->mw->view);
		}
	}
#endif
}

void on_file_open_recent(gpointer data)
{
	gchar *filename = (gchar *)data;
	FileInfo *fi;

	if (!filename || strlen(filename) == 0)
		return;

	if (check_text_modification())
		return;

	fi = g_malloc0(sizeof(FileInfo));
	fi->filename = g_strdup(filename);
	fi->charset = pub->fi->charset_flag ? g_strdup(pub->fi->charset) : NULL;
	fi->charset_flag = pub->fi->charset_flag;
	fi->lineend = LF;

	if (file_open_real(pub->mw->view, fi)) {
		g_free(fi->filename);
		g_free(fi->charset);
		g_free(fi);
	} else {
		g_free(pub->fi);
		pub->fi = fi;
		undo_clear_all(pub->mw->buffer);
		recent_add_file(fi->filename);
		force_call_cb_modified_changed(pub->mw->view);
	}
}

/* Options -> Trim Trailing Spaces on Save. Not in diffs, where " " is an empty context line,
 * nor two or more spaces after text in Markdown, which are a line break. */
static void trim_trailing_spaces(const gchar *filename)
{
	GtkTextBuffer *buffer = pub->mw->buffer;
	hl_lang lang = filename ? hl_lang_from_filename(filename) : HL_LANG_NONE;
	gint line;

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	if (!gtk_toggle_action_get_active(GTK_TOGGLE_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/TrimSpaces"))))
		return;
	G_GNUC_END_IGNORE_DEPRECATIONS
	if (lang == HL_LANG_NONE)
		lang = syntax_get_language();
	if (lang == HL_LANG_DIFF)
		return;
	gtk_text_buffer_begin_user_action(buffer);
	for (line = 0; line < gtk_text_buffer_get_line_count(buffer); line++) {
		GtkTextIter start, end, prev;
		gint n;

		gtk_text_buffer_get_iter_at_line(buffer, &end, line);
		if (!gtk_text_iter_ends_line(&end))
			gtk_text_iter_forward_to_line_end(&end);
		start = end;
		while (!gtk_text_iter_starts_line(&start)) {
			prev = start;
			gtk_text_iter_backward_char(&prev);
			if (gtk_text_iter_get_char(&prev) != ' ' && gtk_text_iter_get_char(&prev) != '\t')
				break;
			start = prev;
		}
		n = gtk_text_iter_get_line_offset(&end) - gtk_text_iter_get_line_offset(&start);
		if (n > 0 && !(lang == HL_LANG_MARKDOWN && n >= 2 && !gtk_text_iter_starts_line(&start)))
			gtk_text_buffer_delete(buffer, &start, &end);
	}
	gtk_text_buffer_end_user_action(buffer);
}

gint on_file_save(void)
{
	if (pub->fi->filename == NULL || !check_file_writable(pub->fi->filename))
		return on_file_save_as();

	trim_trailing_spaces(pub->fi->filename);

	if (file_save_real(pub->mw->view, pub->fi))
		return -1;

	filewatch_set(pub->fi->filename); /* our own change */
	recent_add_file(pub->fi->filename);
	force_call_cb_modified_changed(pub->mw->view);
	return 0;
}

gint on_file_save_as(void)
{
	FileInfo *fi = get_fileinfo_from_selector(pub->fi, SAVE);
	if (!fi)
		return -1;
	trim_trailing_spaces(fi->filename);

	if (file_save_real(pub->mw->view, fi)) {
		g_free(fi);
		return -1;
	}

	g_free(pub->fi);
	pub->fi = fi;
	filewatch_set(pub->fi->filename);
	undo_clear_all(pub->mw->buffer);
	recent_add_file(pub->fi->filename);
	force_call_cb_modified_changed(pub->mw->view);
	return 0;
}

#if ENABLE_STATISTICS
void on_file_stats(void)
{
	gchar *stats = file_stats(pub->mw->view, pub->fi);
	GtkWidget *msg = gtk_message_dialog_new_with_markup(
		GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_MESSAGE_INFO,
		GTK_BUTTONS_OK,
		"<b>%s</b>", _("Statistics"));

	gtk_message_dialog_format_secondary_markup(GTK_MESSAGE_DIALOG(msg), "<i>%s</i>", stats);
	gtk_window_set_title(GTK_WINDOW(msg), pub->fi->filename ? pub->fi->filename : _("Untitled"));
	
	gtk_dialog_run(GTK_DIALOG(msg));
	gtk_widget_destroy(msg);
	g_free(stats);
}
#endif

#if ENABLE_PRINT
void on_file_print_preview(void)
{
	create_gtkprint_preview_session(GTK_TEXT_VIEW(pub->mw->view),
		get_file_basename(pub->fi->filename, FALSE));
}

void on_file_print(void)
{
	create_gtkprint_session(GTK_TEXT_VIEW(pub->mw->view),
		get_file_basename(pub->fi->filename, FALSE));
}
#endif

void on_file_close(void)
{
	if (!check_text_modification()) {
		position_remember();
		filewatch_set(NULL);
		force_block_cb_modified_changed(pub->mw->view);
		gtk_text_buffer_set_text(pub->mw->buffer, "", 0);
		gtk_text_buffer_set_modified(pub->mw->buffer, FALSE);
		
		g_free(pub->fi->filename);
		pub->fi->filename = NULL;
		g_free(pub->fi->charset);
		pub->fi->charset = NULL;
		
		pub->fi->charset_flag = FALSE;
		pub->fi->lineend = LF;
		undo_clear_all(pub->mw->buffer);
		
		force_call_cb_modified_changed(pub->mw->view);
		force_unblock_cb_modified_changed(pub->mw->view);
	}
}

void on_file_quit(void)
{
	if (!check_text_modification()) {
		position_remember();
		save_config_file();
		gtk_main_quit();
	}
}

void on_edit_undo(void) { undo_undo(pub->mw->buffer); }
void on_edit_redo(void) { undo_redo(pub->mw->buffer); }
void on_edit_cut(void) { g_signal_emit_by_name(pub->mw->view, "cut-clipboard"); }
void on_edit_copy(void) { g_signal_emit_by_name(pub->mw->view, "copy-clipboard"); }
void on_edit_paste(void) { g_signal_emit_by_name(pub->mw->view, "paste-clipboard"); }
void on_edit_delete(void) { gtk_text_buffer_delete_selection(pub->mw->buffer, TRUE, TRUE); }

/* The emoji chooser (emojipicker.c, also Ctrl+; in the text): recently used ones first, search by
 * name. It leaves out the emoji no font can draw, so without an emoji font it is empty: say so instead. */
void on_edit_emoji(void)
{
	PangoLayout *layout = gtk_widget_create_pango_layout(pub->mw->view, "\xf0\x9f\x92\xac"); /* 💬 */
	gboolean drawable = pango_layout_get_unknown_glyphs_count(layout) == 0;

	g_object_unref(layout);
	if (drawable)
		g_signal_emit_by_name(pub->mw->view, "insert-emoji");
	else
		run_dialog_message(pub->mw->window, GTK_MESSAGE_INFO, "%s",
			_("No installed font has emoji, so there are none to choose from. Install one "
			  "(for example the noto-fonts-emoji package) and start l3afpad again."));
}

void on_edit_select_all(void)
{
	set_selection_bound(pub->mw->buffer, 0, -1);
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void activate_quick_find(void)
{
	static gboolean flag = FALSE;
	if (!flag) {
		gtk_widget_set_sensitive(gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Search/FindNext"), TRUE);
		gtk_widget_set_sensitive(gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Search/FindPrevious"), TRUE);
		flag = TRUE;
	}
}

void on_search_find(void)
{
	if (run_dialog_search(pub->mw->view, 0) == GTK_RESPONSE_OK)
		activate_quick_find();
}

void on_search_find_next(void) { document_search_real(pub->mw->view, 1); }
void on_search_find_previous(void) { document_search_real(pub->mw->view, -1); }

void on_search_replace(void)
{
	if (run_dialog_search(pub->mw->view, 1) == GTK_RESPONSE_OK)
		activate_quick_find();
}

void on_search_jump_to(void) { run_dialog_jump_to(pub->mw->view); }
void on_option_font(void) { change_text_font_by_selector(pub->mw->view); }

void on_option_word_wrap(void)
{
	gboolean state;
	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/WordWrap")));
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(pub->mw->view), state ? GTK_WRAP_WORD_CHAR : GTK_WRAP_NONE);
}

void on_option_line_numbers(void)
{
	gboolean state;
	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/LineNumbers")));
	show_line_numbers(pub->mw->view, state);
}

void on_option_syntax_highlight(void)
{
	gboolean state;
	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/SyntaxHighlight")));
	syntax_set_enabled(state);
}

void on_option_mc_colors(GtkRadioAction *action, GtkRadioAction *current)
{
	gint scheme = gtk_radio_action_get_current_value(current);
	(void)action;
	syntax_set_mc_colors(scheme);
	mdpreview_set_mc_colors(scheme);
}

void on_option_always_on_top(void)
{
	static gboolean flag = FALSE;
	flag = !flag;
	gtk_window_set_keep_above(GTK_WINDOW(pub->mw->window), flag);
}

void on_option_auto_indent(void)
{
	gboolean state;
	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/AutoIndent")));
	indent_set_state(state);
}

void on_option_auto_save(void)
{
	gboolean state;

	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/AutoSave")));
	autosave_set_state(state);
}

void on_option_auto_save_same_dir(void)
{
	gboolean state;

	state = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/AutoSaveSameDir")));
	autosave_set_same_dir(state);
}

void on_option_auto_save_chars(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	GtkWidget *dialog;
	GtkWidget *button;
	GtkWidget *table;
	GtkWidget *label;
	GtkWidget *spinner;
	GtkAdjustment *spinner_adj;
	guint current;

	current = autosave_get_immediate_changes();

	dialog = gtk_dialog_new_with_buttons(_("Auto Save Chars"),
		GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_DESTROY_WITH_PARENT,
		"gtk-cancel", GTK_RESPONSE_CANCEL,
		NULL);
	gtk_container_set_border_width(GTK_CONTAINER(dialog), 4);
	button = gtk_button_new_with_mnemonic(_("_OK"));
	gtk_widget_set_can_default(button, TRUE);
	gtk_dialog_add_action_widget(GTK_DIALOG(dialog), button, GTK_RESPONSE_OK);
	table = gtk_table_new(1, 2, FALSE);
	 gtk_table_set_col_spacings(GTK_TABLE(table), 8);
	 gtk_container_set_border_width(GTK_CONTAINER(table), 8);
	 gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), table, FALSE, FALSE, 0);
	label = gtk_label_new_with_mnemonic(_("Changes to _trigger auto-save:"));
	spinner_adj = gtk_adjustment_new(current, 1, 10000, 1, 1, 0);
	spinner = gtk_spin_button_new(spinner_adj, 1, 0);
	 gtk_entry_set_width_chars(GTK_ENTRY(spinner), 8);
	 gtk_label_set_mnemonic_widget(GTK_LABEL(label), spinner);
	 gtk_entry_set_activates_default(GTK_ENTRY(spinner), TRUE);
	gtk_table_attach_defaults(GTK_TABLE(table), label, 0, 1, 0, 1);
	gtk_table_attach_defaults(GTK_TABLE(table), spinner, 1, 2, 0, 1);

	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);
	gtk_widget_show_all(dialog);

	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
		guint value = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spinner));
		autosave_set_immediate_changes(value);
	}
	gtk_widget_destroy(dialog);
G_GNUC_END_IGNORE_DEPRECATIONS
}

void on_option_auto_save_seconds(void)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	GtkWidget *dialog;
	GtkWidget *button;
	GtkWidget *table;
	GtkWidget *label;
	GtkWidget *spinner;
	GtkAdjustment *spinner_adj;
	guint current;

	current = autosave_get_timer() / 1000;

	dialog = gtk_dialog_new_with_buttons(_("Auto Save Seconds"),
		GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_DESTROY_WITH_PARENT,
		"gtk-cancel", GTK_RESPONSE_CANCEL,
		NULL);
	gtk_container_set_border_width(GTK_CONTAINER(dialog), 4);
	button = gtk_button_new_with_mnemonic(_("_OK"));
	gtk_widget_set_can_default(button, TRUE);
	gtk_dialog_add_action_widget(GTK_DIALOG(dialog), button, GTK_RESPONSE_OK);
	table = gtk_table_new(1, 2, FALSE);
	 gtk_table_set_col_spacings(GTK_TABLE(table), 8);
	 gtk_container_set_border_width(GTK_CONTAINER(table), 8);
	 gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), table, FALSE, FALSE, 0);
	label = gtk_label_new_with_mnemonic(_("Seconds before _auto-save:"));
	spinner_adj = gtk_adjustment_new(current, 1, 300, 1, 1, 0);
	spinner = gtk_spin_button_new(spinner_adj, 1, 0);
	 gtk_entry_set_width_chars(GTK_ENTRY(spinner), 8);
	 gtk_label_set_mnemonic_widget(GTK_LABEL(label), spinner);
	 gtk_entry_set_activates_default(GTK_ENTRY(spinner), TRUE);
	gtk_table_attach_defaults(GTK_TABLE(table), label, 0, 1, 0, 1);
	gtk_table_attach_defaults(GTK_TABLE(table), spinner, 1, 2, 0, 1);

	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
	gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);
	gtk_widget_show_all(dialog);

	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
		guint value = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spinner));
		autosave_set_timer(value * 1000);
	}
	gtk_widget_destroy(dialog);
G_GNUC_END_IGNORE_DEPRECATIONS
}

void on_option_focus_save(void)
{
	// gboolean state;

	// state = gtk_toggle_action_get_active(
	// 	GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/SaveOnFocus")));
	// indent_set_state(state);
}

void on_option_toggle_menubar(void)
{
	GtkWidget *menubar_widget;
	menubar_widget = gtk_ui_manager_get_widget(pub->mw->menubar, "/M");
	if (menubar_widget)
		gtk_widget_set_visible(menubar_widget, !gtk_widget_get_visible(menubar_widget));
G_GNUC_END_IGNORE_DEPRECATIONS
}

/* A page of Quick Help: rows of a key (or a topic) and what it does; { NULL, title } starts a
 * section. Keys in "<...>" form are shown as GTK names them in the menus, the others are
 * translated text. */
static GtkWidget *help_page(const gchar *(*keys)[2], guint n)
{
	GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL), *grid = gtk_grid_new();
	gint row = 0;

	gtk_grid_set_column_spacing(GTK_GRID(grid), 18);
	gtk_grid_set_row_spacing(GTK_GRID(grid), 3);
	gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
	for (guint i = 0; i < n; i++) {
		GtkWidget *key, *what;
		if (!keys[i][0]) { /* a section */
			gchar *markup = g_markup_printf_escaped("<b>%s</b>", _(keys[i][1]));
			what = gtk_label_new(NULL);
			gtk_label_set_markup(GTK_LABEL(what), markup);
			gtk_widget_set_halign(what, GTK_ALIGN_START);
			gtk_widget_set_margin_top(what, row ? 10 : 0);
			gtk_grid_attach(GTK_GRID(grid), what, 0, row++, 2, 1);
			g_free(markup);
			continue;
		}
		if (keys[i][0][0] == '<') {
			guint keyval;
			GdkModifierType mods;
			gchar *label;
			gtk_accelerator_parse(keys[i][0], &keyval, &mods);
			label = gtk_accelerator_get_label(keyval, mods);
			key = gtk_label_new(label);
			g_free(label);
		} else
			key = gtk_label_new(_(keys[i][0]));
		what = gtk_label_new(_(keys[i][1]));
		gtk_widget_set_halign(key, GTK_ALIGN_START);
		gtk_widget_set_valign(key, GTK_ALIGN_START); /* beside the first line of a long text */
		gtk_widget_set_halign(what, GTK_ALIGN_START);
		gtk_label_set_line_wrap(GTK_LABEL(what), TRUE);
		gtk_label_set_xalign(GTK_LABEL(what), 0);
		gtk_grid_attach(GTK_GRID(grid), key, 0, row, 1, 1);
		gtk_grid_attach(GTK_GRID(grid), what, 1, row++, 1, 1);
	}
	gtk_container_add(GTK_CONTAINER(sw), grid);
	gtk_widget_set_vexpand(sw, TRUE);
	return sw;
}

/* Help -> Quick Help (F1): the keys, menus' and the ones no menu shows, and tips, on two tabs.
 * Not modal: it can stay open beside the editor; F1 again brings it up. */
void on_help_shortcuts(void)
{
	static GtkWidget *dialog;
	static const gchar *tips[][2] = {
		{ N_("Language"), N_("The menu at the right of the menu bar shows and changes the highlighting "
			"language. For a new file pick Markdown there to get the Markdown menu and toolbar.") },
		{ N_("PDF"), N_("Markdown: Open in the browser (Shift+Ctrl+B) and print to a PDF file there.") },
		{ N_("HTML"), N_("From the command line: l3afpad --html FROM.md [TO.html]") },
		{ N_("Fonts"), N_("View -> Font: the editor. View -> Markdown Font: formatted editing and the preview.") },
		{ N_("Colors"), N_("View -> Midnight Commander Colors: mcedit's colors whatever the GTK theme.") },
		{ N_("Spaces"), N_("Options -> Trim Trailing Spaces on Save.") },
		{ N_("Changes"), N_("If another program changes the open file, a bar offers to reload it.") },
		{ N_("Emoji"), N_("Ctrl+.: the hand by the search sets the skin tone, a right click on an emoji "
			"its own; Ctrl+wheel or the buttons by the search change the size; Ω at the bottom: arrows, "
			"math, Greek letters, currencies and other symbols. Search in English works too.") },
		{ N_("Copied text"), N_("Edit -> Paste as Markdown (Shift+Ctrl+V): a piece of a web page or of a "
			"LibreOffice, Word or Google Docs document comes in as Markdown, with its headings, bold, "
			"italic, links, lists and tables. Without such text on the clipboard, a plain paste.") },
	};
	static const gchar *keys[][2] = {
		{ NULL, N_("Files") },
		{ "<control>N", N_("New window") }, { "<control>O", N_("Open") }, { "<control>S", N_("Save") },
		{ "<shift><control>S", N_("Save as") }, { "<control>W", N_("Close the file") },
		{ "<control>P", N_("Print") }, { "<control>Q", N_("Quit") },
		{ NULL, N_("Editing and search") },
		{ "<control>Z", N_("Undo") }, { "<shift><control>Z", N_("Redo (also Ctrl+Y)") },
		{ "<control>F", N_("Find") }, { "<control>G", N_("Find next (also F3)") },
		{ "<shift><control>G", N_("Find previous (also Shift+F3)") }, { "<control>H", N_("Replace (also Ctrl+R)") },
		{ "<control>J", N_("Go to line") },
		{ "<control>period", N_("Insert an emoji (also Ctrl+;)") },
		{ "<control>slash", N_("Comment or uncomment the lines (# or // by the language, <!-- --> in Markdown)") },
		{ "<control>D", N_("Duplicate the line or the selected lines") },
		{ N_("Alt+Up, Down"), N_("Move the line or the selected lines up or down") },
		{ NULL, N_("Window") },
		{ "<control>M", N_("Hide or show the menu bar") }, { "<control>T", N_("Always on top") },
		{ NULL, N_("Markdown: view") },
		{ "<shift><control>M", N_("Preview instead of the editor") },
		{ "<shift><control>D", N_("Editor and preview side by side") },
		{ "<shift><control>O", N_("Outline of the headings") },
		{ "<shift><control>L", N_("Formatted editing: markup shown on the cursor's line only") },
		{ "<shift><control>J", N_("Go to a heading") },
		{ "<shift><control>B", N_("Open in the browser") }, { "<shift><control>E", N_("Export to HTML") },
		{ NULL, N_("Markdown: editing") },
		{ "<control>B", N_("Bold") }, { "<control>I", N_("Italic") }, { "<control>grave", N_("Code") },
		{ "<control>K", N_("Link") }, { "<shift><control>I", N_("Image") },
		{ N_("Ctrl+1 … Ctrl+6"), N_("Heading 1 … 6") },
		{ N_("Enter"), N_("In a list: the next item; on an empty item: the end of the list") },
		{ N_("Tab, Shift+Tab"), N_("In a list: nest or unnest the item") },
		{ N_("Ctrl+Enter"), N_("On a task: tick it; in a table: a new row") },
		{ N_("Tab, Shift+Tab"), N_("In a table: the next or previous cell") },
		{ "<shift><control>T", N_("Align the table") },
		{ N_("Shift+Alt+Left, Right"), N_("In a table: move the column") },
		{ N_("*, _, `, [, (, \", <"), N_("Typed over selected text: wrap it (** and such: type twice)") },
		{ N_("Ctrl+V"), N_("An address pasted over selected text: a link [text](address)") },
		{ "<shift><control>V", N_("Paste what was copied from a browser, LibreOffice, Word or Google Docs as Markdown") },
		{ N_("Ctrl+V"), N_("An image on the clipboard: saved next to the document and inserted") },
		{ N_("Click"), N_("In the preview: the editor's cursor goes there") },
	};
	GtkWidget *notebook;

	if (dialog) {
		gtk_window_present(GTK_WINDOW(dialog));
		return;
	}
	dialog = gtk_dialog_new_with_buttons(_("Quick Help"), GTK_WINDOW(pub->mw->window),
		GTK_DIALOG_DESTROY_WITH_PARENT, _("_Close"), GTK_RESPONSE_CLOSE, NULL);
	notebook = gtk_notebook_new();
	gtk_notebook_append_page(GTK_NOTEBOOK(notebook), help_page(keys, G_N_ELEMENTS(keys)), gtk_label_new(_("Keys")));
	gtk_notebook_append_page(GTK_NOTEBOOK(notebook), help_page(tips, G_N_ELEMENTS(tips)), gtk_label_new(_("Tips")));
	gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), notebook);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 560, 520);
	g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), NULL);
	g_signal_connect(dialog, "destroy", G_CALLBACK(gtk_widget_destroyed), &dialog);
	gtk_widget_show_all(dialog);
}

void on_help_about(void)
{
	const gchar *copyright = "Copyright \xc2\xa9 2004-2014 Tarot Osuji et al.\nCopyright \xc2\xa9 2025 Nube\n"
		"Copyright \xc2\xa9 2026 sfslinux";
	const gchar *authors[] = {
		"Tarot Osuji <tarot@sdf.org>",
		"Wen-Yen Chuang <caleb@calno.com>",
		"Yoo, Taik-Yon <jaagar@gmail.com>",
		"Steven Honeyman <stevenhoneyman@gmail.com>",
		"Nube <nubesu@tuta.io>",
		"Michael Campbell <mikeai@bnm.one>",
		"sfslinux <sfslinux@gmail.com>",
		NULL
	};
	const gchar *artists[] = {
		"Lapo Calamandrei <calamandrei@gmail.com>",
		"Jack Gandy <scionicspectre@gmail.com>",
		NULL
	};

	gtk_show_about_dialog(GTK_WINDOW(pub->mw->window),
		"program-name", "Lɜafpad",
		"version", PACKAGE_VERSION,
		"copyright", copyright,
		"comments", _("Simple text editor with syntax highlighting and Markdown tools.\n\n"
			"Markdown: md4c by Martin Mit\xc3\xa1\xc5\xa1 (MIT); HTML style: github-markdown-css by "
			"Sindre Sorhus (MIT); highlighting from TermMark."),
		"website", "https://github.com/macpczone/l3afpad",
		"license-type", GTK_LICENSE_GPL_2_0,
		"authors", authors,
		"artists", artists,
		"logo-icon-name", PACKAGE,
		NULL);
}