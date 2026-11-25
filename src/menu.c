/*
 * L3afpad - GTK+ based simple text editor
 * Copyright (C) 2004-2005 Tarot Osuji
 * Copyright (C)      2011 Wen-Yen Chuang <caleb AT calno DOT com>
 * Copyright (C)      2025 Nube <nubesu AT tuta DOT io>
 */

#include "l3afpad.h"
#include <gdk/gdkkeysyms.h>

#define accel_group gtk_ui_manager_get_accel_group(ifactory)

static GtkWidget *menu_item_save;
static GtkWidget *menu_item_cut;
static GtkWidget *menu_item_copy;
static GtkWidget *menu_item_paste;
static GtkWidget *menu_item_delete;

static GtkActionEntry menu_items[] =
{
	{ "File", NULL, N_("_File"), NULL, NULL, NULL },
	{ "Edit", NULL, N_("_Edit"), NULL, NULL, NULL },
	{ "Search", NULL, N_("_Search"), NULL, NULL, NULL },
	{ "View", NULL, N_("_View"), NULL, NULL, NULL },
	{ "Options", NULL, N_("_Options"), NULL, NULL, NULL },
	{ "Help", NULL, N_("_Help"), NULL, NULL, NULL },
	{ "New", "document-new", N_("_New"), "<control>N", NULL, G_CALLBACK(on_file_new) },
	{ "Open", "document-open", N_("_Open..."), "<control>O", NULL, G_CALLBACK(on_file_open) },
	{ "RecentFiles", NULL, N_("Recent _Files"), NULL, NULL, NULL },
	{ "Save", "document-save", N_("_Save"), "<control>S", NULL, G_CALLBACK(on_file_save) },
	{ "SaveAs", "document-save-as", N_("Save _As..."), "<shift><control>S", NULL, G_CALLBACK(on_file_save_as) },
#if ENABLE_STATISTICS
	{ "Statistics", "document-properties", N_("Sta_tistics..."), NULL, NULL, G_CALLBACK(on_file_stats) },
#endif
#if ENABLE_PRINT
	{ "PrintPreview", "document-print-preview", N_("Print Pre_view"), "<shift><control>P", NULL, G_CALLBACK(on_file_print_preview) },
	{ "Print", "document-print", N_("_Print..."), "<control>P", NULL, G_CALLBACK(on_file_print) },
#endif
	{ "Quit", "application-exit", N_("_Quit"), "<control>Q", NULL, G_CALLBACK(on_file_quit) },
	{ "Undo", "edit-undo", N_("_Undo"), "<control>Z", NULL, G_CALLBACK(on_edit_undo) },
	{ "Redo", "edit-redo", N_("_Redo"), "<shift><control>Z", NULL, G_CALLBACK(on_edit_redo) },
	{ "Cut", "edit-cut", N_("Cu_t"), "<control>X", NULL, G_CALLBACK(on_edit_cut) },
	{ "Copy", "edit-copy", N_("_Copy"), "<control>C", NULL, G_CALLBACK(on_edit_copy) },
	{ "Paste", "edit-paste", N_("_Paste"), "<control>V", NULL, G_CALLBACK(on_edit_paste) },
	{ "Delete", "edit-delete", N_("_Delete"), NULL, NULL, G_CALLBACK(on_edit_delete) },
	{ "SelectAll", NULL, N_("Select _All"), "<control>A", NULL, G_CALLBACK(on_edit_select_all) },
	{ "Emoji", "face-smile", N_("Insert _Emoji..."), "<control>period", NULL, G_CALLBACK(on_edit_emoji) },
	{ "Comment", NULL, N_("Toggle _Comment"), "<control>slash", NULL, G_CALLBACK(on_edit_comment) },
	{ "Duplicate", NULL, N_("D_uplicate Line"), "<control>D", NULL, G_CALLBACK(on_edit_duplicate) },
	{ "MoveUp", NULL, N_("Move Line _Up"), "<alt>Up", NULL, G_CALLBACK(on_edit_move_up) },
	{ "MoveDown", NULL, N_("Move Line Do_wn"), "<alt>Down", NULL, G_CALLBACK(on_edit_move_down) },
	{ "Find", "edit-find", N_("_Find..."), "<control>F", NULL, G_CALLBACK(on_search_find) },
	{ "FindNext", NULL, N_("Find _Next"), "<control>G", NULL, G_CALLBACK(on_search_find_next) },
	{ "FindPrevious", NULL, N_("Find _Previous"), "<shift><control>G", NULL, G_CALLBACK(on_search_find_previous) },
	{ "Replace", "edit-find-replace", N_("_Replace..."), "<control>H", NULL, G_CALLBACK(on_search_replace) },
	{ "JumpTo", "go-jump", N_("_Jump To..."), "<control>J", NULL, G_CALLBACK(on_search_jump_to) },
	{ "Font", "font-select", N_("_Font..."), NULL, NULL, G_CALLBACK(on_option_font) },
	{ "MarkdownFont", NULL, N_("Markdown Fo_nt..."), NULL, NULL, G_CALLBACK(on_markdown_font) },
	{ "McColors", NULL, N_("Midnight _Commander Colors"), NULL, NULL, NULL },
	{ "AutoSaveChars", NULL, N_("Auto Save Chars..."), NULL, NULL, G_CALLBACK(on_option_auto_save_chars) },
	{ "AutoSaveSeconds", NULL, N_("Auto Save Seconds..."), NULL, NULL, G_CALLBACK(on_option_auto_save_seconds) },
	{ "Shortcuts", NULL, N_("_Quick Help"), "F1", NULL, G_CALLBACK(on_help_shortcuts) },
	{ "About", "help-about", N_("_About"), NULL, NULL, G_CALLBACK(on_help_about) },
};

static guint nmenu_items = G_N_ELEMENTS (menu_items);

static GtkToggleActionEntry toggle_entries[] =
{
	{ "WordWrap", NULL, N_("_Word Wrap"), NULL, NULL, G_CALLBACK (on_option_word_wrap), FALSE },
	{ "LineNumbers", NULL, N_("_Line Numbers"), NULL, NULL, G_CALLBACK (on_option_line_numbers), FALSE },
	{ "StatusBar", NULL, N_("Status _Bar"), NULL, NULL, G_CALLBACK (on_option_statusbar), FALSE },
	{ "SyntaxHighlight", NULL, N_("S_yntax Highlight"), NULL, NULL, G_CALLBACK (on_option_syntax_highlight), FALSE },
	{ "AutoIndent", NULL, N_("_Auto Indent"), NULL, NULL, G_CALLBACK (on_option_auto_indent), FALSE },
	{ "TrimSpaces", NULL, N_("_Trim Trailing Spaces on Save"), NULL, NULL, NULL, FALSE }, /* read on saving */
	{ "AutoSave", NULL, N_("Auto Save"), NULL, NULL, G_CALLBACK (on_option_auto_save), FALSE },
	{ "AutoSaveSameDir", NULL, N_("Auto Save Same Dir"), NULL, NULL, G_CALLBACK (on_option_auto_save_same_dir), FALSE },
	{ "SaveOnFocus", NULL, N_("Auto _save on lost focus"), NULL, NULL, G_CALLBACK (on_option_focus_save), FALSE },
};
static guint n_toggle_entries = G_N_ELEMENTS (toggle_entries);

/* Options -> Midnight Commander Colors: mc skins */
static GtkRadioActionEntry mc_entries[] =
{
	{ "McOff", NULL, N_("_Off"), NULL, NULL, MC_COLORS_OFF },
	{ "McDefault", NULL, N_("_Default (blue)"), NULL, NULL, MC_COLORS_DEFAULT },
	{ "McDarkFar", NULL, N_("Dark _Far (black)"), NULL, NULL, MC_COLORS_DARKFAR },
};

/* The language menu at the right end of the menu bar: what the file is highlighted as */
static GtkRadioActionEntry language_entries[] =
{
	{ "LangNone", NULL, N_("Plain Text"), NULL, NULL, HL_LANG_NONE },
	{ "LangSh", NULL, "Shell", NULL, NULL, HL_LANG_SH },
	{ "LangC", NULL, "C/C++", NULL, NULL, HL_LANG_C },
	{ "LangPython", NULL, "Python", NULL, NULL, HL_LANG_PYTHON },
	{ "LangJs", NULL, "JavaScript", NULL, NULL, HL_LANG_JS },
	{ "LangJson", NULL, "JSON", NULL, NULL, HL_LANG_JSON },
	{ "LangYaml", NULL, "YAML", NULL, NULL, HL_LANG_YAML },
	{ "LangIni", NULL, "INI", NULL, NULL, HL_LANG_INI },
	{ "LangMarkdown", NULL, "Markdown", NULL, NULL, HL_LANG_MARKDOWN },
	{ "LangDiff", NULL, "Diff", NULL, NULL, HL_LANG_DIFF },
	{ "LangMake", NULL, "Makefile", NULL, NULL, HL_LANG_MAKE },
};
static GtkActionEntry language_menu = { "Language", NULL, NULL, NULL, N_("Highlighting language"), NULL }; /* labeled by menu_set_language() */
static GtkActionGroup *language_actions;
static gboolean language_updating;

/* Shows what syntax.c highlights in; called on every language change. */
void menu_set_language(gint lang)
{
	GtkRadioAction *first;
	GSList *l;

	if (!language_actions)
		return;
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	first = GTK_RADIO_ACTION(gtk_action_group_get_action(language_actions, "LangNone"));
	language_updating = TRUE;
	gtk_radio_action_set_current_value(first, lang);
	language_updating = FALSE;
	for (l = gtk_radio_action_get_group(first); l; l = l->next)
		if (gtk_toggle_action_get_active(l->data)) {
			gchar *label = g_strconcat(gtk_action_get_label(l->data), " \xe2\x96\xbe", NULL); /* ▾: it opens a list */
			gtk_action_set_label(gtk_action_group_get_action(language_actions, "Language"), label);
			g_free(label);
		}
	G_GNUC_END_IGNORE_DEPRECATIONS
}

static void on_language(GtkRadioAction *action, GtkRadioAction *current)
{
	GtkToggleAction *highlight;
	gint lang;

	if (language_updating)
		return;
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	highlight = GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/SyntaxHighlight"));
	lang = gtk_radio_action_get_current_value(current);
	if (lang != HL_LANG_NONE)
		gtk_toggle_action_set_active(highlight, TRUE); /* picking a language means "highlight it" */
	G_GNUC_END_IGNORE_DEPRECATIONS
	syntax_set_language(lang);
	mdtools_set_filename(pub->fi->filename); /* Markdown picked or dropped */
}

/* Markdown tools: their own group, made insensitive for other files (menus and shortcuts). */
static GtkActionEntry markdown_items[] =
{
	{ "Format", NULL, N_("_Markdown"), NULL, NULL, NULL }, /* only for Markdown files */
	{ "MdBold", "format-text-bold", N_("_Bold"), "<control>B", NULL, G_CALLBACK(on_md_bold) },
	{ "MdItalic", "format-text-italic", N_("_Italic"), "<control>I", NULL, G_CALLBACK(on_md_italic) },
	{ "MdStrike", "format-text-strikethrough", N_("_Strikethrough"), NULL, NULL, G_CALLBACK(on_md_strike) },
	{ "MdCode", NULL, N_("_Code"), "<control>grave", NULL, G_CALLBACK(on_md_code) },
	{ "MdLink", "insert-link", N_("_Link"), "<control>K", NULL, G_CALLBACK(on_md_link) },
	{ "MdImage", "insert-image", N_("Insert I_mage..."), "<shift><control>I", NULL, G_CALLBACK(on_md_image) },
	{ "MdHeading", NULL, N_("_Heading"), NULL, NULL, NULL },
	{ "MdSplitLayout", NULL, N_("Spli_t Layout"), NULL, NULL, NULL },
	{ "MdHeading1", NULL, N_("Heading _1"), "<control>1", NULL, G_CALLBACK(on_md_heading) },
	{ "MdHeading2", NULL, N_("Heading _2"), "<control>2", NULL, G_CALLBACK(on_md_heading) },
	{ "MdHeading3", NULL, N_("Heading _3"), "<control>3", NULL, G_CALLBACK(on_md_heading) },
	{ "MdHeading4", NULL, N_("Heading _4"), "<control>4", NULL, G_CALLBACK(on_md_heading) },
	{ "MdHeading5", NULL, N_("Heading _5"), "<control>5", NULL, G_CALLBACK(on_md_heading) },
	{ "MdHeading6", NULL, N_("Heading _6"), "<control>6", NULL, G_CALLBACK(on_md_heading) },
	{ "MdBullet", "view-list-bullet", N_("B_ulleted List"), NULL, NULL, G_CALLBACK(on_md_bullet) },
	{ "MdNumbered", "view-list-ordered", N_("_Numbered List"), NULL, NULL, G_CALLBACK(on_md_numbered) },
	{ "MdTask", "object-select", N_("_Task List"), NULL, NULL, G_CALLBACK(on_md_task) },
	{ "MdQuote", "format-indent-more", N_("_Quote"), NULL, NULL, G_CALLBACK(on_md_quote) },
	{ "MdNoteBlock", NULL, N_("Note Bloc_k"), NULL, NULL, NULL },
	{ "MdNote", "dialog-information", N_("_Note"), NULL, NULL, G_CALLBACK(on_md_note) },
	{ "MdTip", NULL, N_("_Tip"), NULL, NULL, G_CALLBACK(on_md_note) },
	{ "MdWarning", NULL, N_("_Warning"), NULL, NULL, G_CALLBACK(on_md_note) },
	{ "MdCodeBlock", NULL, N_("Code Bl_ock"), NULL, NULL, G_CALLBACK(on_md_code_block) },
	{ "MdRule", "list-remove", N_("Horizontal _Rule"), NULL, NULL, G_CALLBACK(on_md_rule) },
	{ "MdToc", "accessories-dictionary", N_("Insert Table o_f Contents"), NULL, NULL, G_CALLBACK(on_md_toc) },
	{ "MdPasteMarkdown", "edit-paste", N_("Paste as _Markdown"), "<shift><control>V", NULL, G_CALLBACK(on_md_paste_markdown) },
	{ "MdTocRemove", "edit-clear-all", N_("R_emove Table of Contents"), NULL, NULL, G_CALLBACK(on_md_toc_remove) },
	{ "MdTable", "x-office-spreadsheet", N_("Insert T_able..."), NULL, NULL, G_CALLBACK(on_md_table) },
	{ "MdAlignTable", "format-justify-fill", N_("Ali_gn Table"), "<shift><control>T", NULL, G_CALLBACK(on_md_align_table) },
	{ "MdTableRow", NULL, N_("Add Table Ro_w"), NULL, NULL, G_CALLBACK(on_md_table_add_row) }, /* also Ctrl+Enter in a table */
	{ "MdTableColumn", NULL, N_("A_dd Table Column"), NULL, NULL, G_CALLBACK(on_md_table_add_column) },
	{ "MdTableMenu", NULL, N_("T_able"), NULL, NULL, NULL },
	{ "MdTableDeleteRow", NULL, N_("D_elete Row"), NULL, NULL, G_CALLBACK(on_md_table_delete_row) },
	{ "MdTableDeleteColumn", NULL, N_("Delete Colu_mn"), NULL, NULL, G_CALLBACK(on_md_table_delete_column) },
	{ "MdTableColumnLeft", NULL, N_("Move Column _Left"), "<shift><alt>Left", NULL, G_CALLBACK(on_md_table_column_left) },
	{ "MdTableColumnRight", NULL, N_("Move Column _Right"), "<shift><alt>Right", NULL, G_CALLBACK(on_md_table_column_right) },
	{ "MdGotoHeading", "go-jump", N_("Go to _Heading..."), "<shift><control>J", NULL, G_CALLBACK(on_md_goto_heading) },
	{ "MdBrowser", "web-browser", N_("Open in Bro_wser"), "<shift><control>B", NULL, G_CALLBACK(on_md_open_browser) },
	{ "MdExportHtml", "text-html", N_("_Export to HTML..."), "<shift><control>E", NULL, G_CALLBACK(on_md_export_html) },
};

/* Toolbar buttons without a fitting theme icon show a short text instead. */
static const gchar *markdown_short_labels[][2] = {
	{ "MdCode", "</>" }, { "MdCodeBlock", "{ }" },
	{ "MdHeading1", "H1" }, { "MdHeading2", "H2" }, { "MdHeading3", "H3" },
};

/* Toolbar icons: monochrome "-symbolic" ones, which GTK colors like the text of the theme. GTK
 * looks in the user's theme, then in Adwaita (installed with GTK). The first name found is used,
 * else the text, also drawn in the text color. "Aa" has no fitting icon anywhere. */
static const gchar *markdown_icons[][4] = {
	{ "MdOutline", "sidebar-show", "view-list", "☰" },
	{ "MdLive", NULL, NULL, "Aa" },
	{ "MdPreview", "document-print-preview", "x-office-document", "◉" },
	{ "MdSplit", "view-dual", "view-paged", "◫" },
	{ "MdBrowser", "web-browser", "applications-internet", "www" },
	{ "MdBold", "format-text-bold", NULL, "B" },
	{ "MdItalic", "format-text-italic", NULL, "I" },
	{ "MdStrike", "format-text-strikethrough", NULL, "S" },
	{ "MdLink", "insert-link", NULL, "link" },
	{ "MdImage", "image-x-generic", "insert-image", "img" },
	{ "MdBullet", "view-list-bullet", NULL, "•" },
	{ "MdNumbered", "view-list-ordered", NULL, "1." },
	{ "MdTask", "checkbox-checked", "object-select", "☑" },
	{ "MdQuote", "format-indent-more", NULL, "»" },
	{ "MdNote", "dialog-information", NULL, "ℹ" },
	{ "Emoji", "face-smile", NULL, "☺" },
	{ "MdRule", "list-remove", NULL, "—" },
	{ "MdTable", "x-office-spreadsheet", "view-grid", "▦" },
	{ "MdAlignTable", "format-justify-fill", "format-justify-left", "▤" },
	{ "MdGotoHeading", "go-jump", NULL, "§" },
	{ "MdToc", "accessories-dictionary", "text-x-generic", "TOC" },
	{ "MdTocRemove", "edit-clear-all", "edit-delete", "TOC×" },
};

/* `name` + "-symbolic" if the theme (or Adwaita behind it) has it, else NULL. */
static gchar *symbolic_icon(const gchar *name)
{
	gchar *symbolic = name ? g_strconcat(name, "-symbolic", NULL) : NULL;

	if (symbolic && !gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), symbolic))
		g_clear_pointer(&symbolic, g_free);
	return symbolic;
}

static GtkToggleActionEntry markdown_toggles[] =
{
	{ "MdPreview", "document-print-preview", N_("_Preview"), "<shift><control>M", NULL, G_CALLBACK(on_md_preview), FALSE },
	{ "MdSplit", "view-dual", N_("Split _View"), "<shift><control>D", NULL, G_CALLBACK(on_md_split), FALSE },
	{ "MdOutline", "sidebar-show", N_("O_utline"), "<shift><control>O", NULL, G_CALLBACK(on_md_outline), FALSE },
	{ "MdLive", "format-text-rich", N_("Formatted _Editing"), "<shift><control>L", NULL, G_CALLBACK(on_md_live), FALSE },
};

/* Format -> Split Layout: the value is "preview below" */
static GtkRadioActionEntry markdown_layouts[] =
{
	{ "MdSplitRight", NULL, N_("Preview on the _Right"), NULL, NULL, FALSE },
	{ "MdSplitBelow", NULL, N_("Preview _Below"), NULL, NULL, TRUE },
};

static GtkActionGroup *markdown_actions;

/* The Markdown commands that change the text, off while the preview replaces the editor (they
 * would change it unseen), and Formatted Editing and Split View; Go to Heading, the outline and
 * the export stay. */
void menu_set_markdown_editing(gboolean on)
{
	static const gchar *keep[] = { "MdGotoHeading", "MdBrowser", "MdExportHtml", NULL };

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	for (guint i = 0; i < G_N_ELEMENTS(markdown_items); i++)
		if (markdown_items[i].callback && !g_strv_contains(keep, markdown_items[i].name))
			gtk_action_set_sensitive(gtk_action_group_get_action(markdown_actions, markdown_items[i].name), on);
	gtk_action_set_sensitive(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Edit/Emoji"), on);
	/* and the views of the editor, which is not shown */
	gtk_action_set_sensitive(gtk_action_group_get_action(markdown_actions, "MdLive"), on);
	gtk_action_set_sensitive(gtk_action_group_get_action(markdown_actions, "MdSplit"), on);
	gtk_action_set_sensitive(gtk_action_group_get_action(markdown_actions, "MdSplitLayout"), on);
	G_GNUC_END_IGNORE_DEPRECATIONS
}

/* Markdown -> Insert or Remove Table of Contents: only the one that applies. */
void menu_set_toc(gboolean present)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_action_set_visible(gtk_action_group_get_action(markdown_actions, "MdToc"), !present);
	gtk_action_set_visible(gtk_action_group_get_action(markdown_actions, "MdTocRemove"), present);
	G_GNUC_END_IGNORE_DEPRECATIONS
}

void menu_set_markdown_sensitive(gboolean sensitive)
{
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_action_group_set_sensitive(markdown_actions, sensitive);
	gtk_action_set_visible(gtk_action_group_get_action(markdown_actions, "Format"), sensitive);
	gtk_widget_set_visible(gtk_ui_manager_get_widget(pub->mw->menubar, "/MdToolbar"), sensitive);
	G_GNUC_END_IGNORE_DEPRECATIONS
}

static const gchar *ui_info =
"<ui>"
"  <menubar name='M'>"
"    <menu action='File'>"
"      <menuitem action='New'/>"
"      <menuitem action='Open'/>"
"      <menu action='RecentFiles'/>"
"      <menuitem action='Save'/>"
"      <menuitem action='SaveAs'/>"
"      <separator/>"
"      <menuitem action='MdExportHtml'/>"
"      <menuitem action='MdBrowser'/>"
"      <separator/>"
#if ENABLE_STATISTICS
"      <menuitem action='Statistics'/>"
#endif
#if ENABLE_PRINT
"      <menuitem action='PrintPreview'/>"
"      <menuitem action='Print'/>"
"      <separator/>"
#endif
"      <menuitem action='Quit'/>"
"    </menu>"
"    <menu action='Edit'>"
"      <menuitem action='Undo'/>"
"      <menuitem action='Redo'/>"
"      <separator/>"
"      <menuitem action='Cut'/>"
"      <menuitem action='Copy'/>"
"      <menuitem action='Paste'/>"
"      <menuitem action='MdPasteMarkdown'/>"
"      <menuitem action='Delete'/>"
"      <separator/>"
"      <menuitem action='SelectAll'/>"
"      <separator/>"
"      <menuitem action='Comment'/>"
"      <menuitem action='Duplicate'/>"
"      <menuitem action='MoveUp'/>"
"      <menuitem action='MoveDown'/>"
"      <separator/>"
"      <menuitem action='Emoji'/>"
"    </menu>"
"    <menu action='Search'>"
"      <menuitem action='Find'/>"
"      <menuitem action='FindNext'/>"
"      <menuitem action='FindPrevious'/>"
"      <menuitem action='Replace'/>"
"      <separator/>"
"      <menuitem action='JumpTo'/>"
"      <menuitem action='MdGotoHeading'/>"
"    </menu>"
"    <menu action='View'>"
"      <menuitem action='MdOutline'/>"
"      <menuitem action='MdLive'/>"
"      <menuitem action='MdPreview'/>"
"      <menuitem action='MdSplit'/>"
"      <menu action='MdSplitLayout'>"
"        <menuitem action='MdSplitRight'/>"
"        <menuitem action='MdSplitBelow'/>"
"      </menu>"
"      <separator/>"
"      <menuitem action='WordWrap'/>"
"      <menuitem action='LineNumbers'/>"
"      <menuitem action='StatusBar'/>"
"      <menuitem action='SyntaxHighlight'/>"
"      <menu action='McColors'>"
"        <menuitem action='McOff'/>"
"        <menuitem action='McDefault'/>"
"        <menuitem action='McDarkFar'/>"
"      </menu>"
"      <menuitem action='Font'/>"
"      <menuitem action='MarkdownFont'/>"
"    </menu>"
"    <menu action='Format'>"
"      <menuitem action='MdBold'/>"
"      <menuitem action='MdItalic'/>"
"      <menuitem action='MdStrike'/>"
"      <menuitem action='MdCode'/>"
"      <menuitem action='MdLink'/>"
"      <menuitem action='MdImage'/>"
"      <separator/>"
"      <menu action='MdHeading'>"
"        <menuitem action='MdHeading1'/>"
"        <menuitem action='MdHeading2'/>"
"        <menuitem action='MdHeading3'/>"
"        <menuitem action='MdHeading4'/>"
"        <menuitem action='MdHeading5'/>"
"        <menuitem action='MdHeading6'/>"
"      </menu>"
"      <menuitem action='MdBullet'/>"
"      <menuitem action='MdNumbered'/>"
"      <menuitem action='MdTask'/>"
"      <menuitem action='MdQuote'/>"
"      <menu action='MdNoteBlock'>"
"        <menuitem action='MdNote'/>"
"        <menuitem action='MdTip'/>"
"        <menuitem action='MdWarning'/>"
"      </menu>"
"      <menuitem action='MdCodeBlock'/>"
"      <separator/>"
"      <menuitem action='MdRule'/>"
"      <menuitem action='MdToc'/>"
"      <menuitem action='MdTocRemove'/>"
"      <menu action='MdTableMenu'>"
"        <menuitem action='MdTable'/>"
"        <separator/>"
"        <menuitem action='MdTableRow'/>"
"        <menuitem action='MdTableColumn'/>"
"        <menuitem action='MdTableDeleteRow'/>"
"        <menuitem action='MdTableDeleteColumn'/>"
"        <menuitem action='MdTableColumnLeft'/>"
"        <menuitem action='MdTableColumnRight'/>"
"        <separator/>"
"        <menuitem action='MdAlignTable'/>"
"      </menu>"
"    </menu>"
"    <menu action='Options'>"
"      <menuitem action='AutoIndent'/>"
"      <menuitem action='TrimSpaces'/>"
"      <separator/>"
"      <menuitem action='AutoSave'/>"
"      <menuitem action='AutoSaveSameDir'/>"
"      <menuitem action='AutoSaveChars'/>"
"      <menuitem action='AutoSaveSeconds'/>"
"      <menuitem action='SaveOnFocus'/>"
"    </menu>"
"    <menu action='Help'>"
"      <menuitem action='Shortcuts'/>"
"      <menuitem action='About'/>"
"    </menu>"
"    <menu action='Language'>"
"      <menuitem action='LangNone'/>"
"      <separator/>"
"      <menuitem action='LangSh'/>"
"      <menuitem action='LangC'/>"
"      <menuitem action='LangPython'/>"
"      <menuitem action='LangJs'/>"
"      <menuitem action='LangJson'/>"
"      <menuitem action='LangYaml'/>"
"      <menuitem action='LangIni'/>"
"      <menuitem action='LangMarkdown'/>"
"      <menuitem action='LangDiff'/>"
"      <menuitem action='LangMake'/>"
"    </menu>"
"  </menubar>"
"  <toolbar name='MdToolbar'>"
"    <toolitem action='MdOutline'/>"
"    <toolitem action='MdLive'/>"
"    <toolitem action='MdPreview'/>"
"    <toolitem action='MdSplit'/>"
"    <toolitem action='MdBrowser'/>"
"    <separator/>"
"    <toolitem action='MdBold'/>"
"    <toolitem action='MdItalic'/>"
"    <toolitem action='MdStrike'/>"
"    <toolitem action='MdCode'/>"
"    <toolitem action='MdLink'/>"
"    <toolitem action='MdImage'/>"
"    <separator/>"
"    <toolitem action='MdHeading1'/>"
"    <toolitem action='MdHeading2'/>"
"    <toolitem action='MdHeading3'/>"
"    <separator/>"
"    <toolitem action='MdBullet'/>"
"    <toolitem action='MdNumbered'/>"
"    <toolitem action='MdTask'/>"
"    <toolitem action='MdQuote'/>"
"    <toolitem action='MdNote'/>"
"    <toolitem action='Emoji'/>"
"    <toolitem action='MdCodeBlock'/>"
"    <separator/>"
"    <toolitem action='MdRule'/>"
"    <toolitem action='MdTable'/>"
"    <toolitem action='MdAlignTable'/>"
"    <toolitem action='MdGotoHeading'/>"
"    <toolitem action='MdToc'/>"
"    <toolitem action='MdTocRemove'/>"
"  </toolbar>"
"</ui>";

static gchar *menu_translate(const gchar *path, gpointer data)
{
	return _(path);
}

void menu_sensitivity_from_modified_flag(gboolean is_text_modified)
{
	gtk_widget_set_sensitive(menu_item_save, is_text_modified);
}

void menu_sensitivity_from_selection_bound(gboolean is_bound_exist)
{
	gtk_widget_set_sensitive(menu_item_cut,    is_bound_exist);
	gtk_widget_set_sensitive(menu_item_copy,   is_bound_exist);
	gtk_widget_set_sensitive(menu_item_delete, is_bound_exist);
}

void menu_sensitivity_from_clipboard(void)
{
	gtk_widget_set_sensitive(menu_item_paste,
		gtk_clipboard_wait_is_text_available(
			gtk_clipboard_get(GDK_SELECTION_CLIPBOARD)));
}

GtkUIManager *create_menu_bar(GtkWidget *window)
{
	GtkUIManager *ifactory;

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	ifactory = gtk_ui_manager_new();
	GtkActionGroup *actions = gtk_action_group_new("Actions");
	gtk_action_group_set_translate_func(actions, menu_translate, NULL, NULL);
	gtk_action_group_add_actions(actions, menu_items, nmenu_items, NULL);
	gtk_action_group_add_toggle_actions (actions, toggle_entries, n_toggle_entries, NULL);
	gtk_action_group_add_radio_actions(actions, mc_entries, G_N_ELEMENTS(mc_entries), 0, G_CALLBACK(on_option_mc_colors), NULL);
	gtk_ui_manager_insert_action_group(ifactory, actions, 0);
	g_object_unref(actions);
	markdown_actions = gtk_action_group_new("Markdown");
	gtk_action_group_set_translate_func(markdown_actions, menu_translate, NULL, NULL);
	gtk_action_group_add_actions(markdown_actions, markdown_items, G_N_ELEMENTS(markdown_items), NULL);
	gtk_action_group_add_toggle_actions(markdown_actions, markdown_toggles, G_N_ELEMENTS(markdown_toggles), NULL);
	gtk_action_group_add_radio_actions(markdown_actions, markdown_layouts, G_N_ELEMENTS(markdown_layouts), FALSE,
		G_CALLBACK(on_md_split), NULL);
	gtk_action_group_set_sensitive(markdown_actions, FALSE);
	gtk_action_set_visible(gtk_action_group_get_action(markdown_actions, "Format"), FALSE);
	gtk_ui_manager_insert_action_group(ifactory, markdown_actions, 1);
	language_actions = gtk_action_group_new("Language");
	gtk_action_group_set_translate_func(language_actions, menu_translate, NULL, NULL);
	gtk_action_group_add_actions(language_actions, &language_menu, 1, NULL);
	gtk_action_group_add_radio_actions(language_actions, language_entries, G_N_ELEMENTS(language_entries),
		HL_LANG_NONE, G_CALLBACK(on_language), NULL);
	gtk_ui_manager_insert_action_group(ifactory, language_actions, 2);
	for (guint i = 0; i < G_N_ELEMENTS(markdown_short_labels); i++) {
		GtkAction *a = gtk_action_group_get_action(markdown_actions, markdown_short_labels[i][0]);
		gtk_action_set_short_label(a, markdown_short_labels[i][1]);
		gtk_action_set_is_important(a, TRUE); /* the label is shown next to (here: instead of) the icon */
	}
	for (guint i = 0; i < G_N_ELEMENTS(markdown_icons); i++) {
		GtkAction *a = gtk_action_group_get_action(markdown_actions, markdown_icons[i][0]);
		gchar *icon = symbolic_icon(markdown_icons[i][1]);

		if (!a) /* Edit -> Insert Emoji */
			a = gtk_action_group_get_action(actions, markdown_icons[i][0]);
		if (!icon)
			icon = symbolic_icon(markdown_icons[i][2]);
		gtk_action_set_stock_id(a, NULL); /* the entries' "stock_id" is the icon name */
		gtk_action_set_icon_name(a, icon);
		if (!icon) {
			gtk_action_set_short_label(a, markdown_icons[i][3]);
			gtk_action_set_is_important(a, TRUE);
		}
		g_free(icon);
	}
	gtk_ui_manager_add_ui_from_string(ifactory, ui_info, -1, NULL);
	{
		GtkToolbar *bar = GTK_TOOLBAR(gtk_ui_manager_get_widget(ifactory, "/MdToolbar"));
		gtk_toolbar_set_style(bar, GTK_TOOLBAR_BOTH_HORIZ);
		gtk_toolbar_set_icon_size(bar, GTK_ICON_SIZE_SMALL_TOOLBAR);
		for (gint i = 0; i < gtk_toolbar_get_n_items(bar); i++) { /* tooltips: the menu labels */
			GtkToolItem *item = gtk_toolbar_get_nth_item(bar, i);
			GtkAction *a;
			gchar **parts;
			gchar *tip;
			if (!GTK_IS_ACTIVATABLE(item) || !(a = gtk_activatable_get_related_action(GTK_ACTIVATABLE(item))))
				continue;
			parts = g_strsplit(gtk_action_get_label(a), "_", -1);
			tip = g_strjoinv(NULL, parts);
			g_strdelimit(tip, ".", '\0'); /* "Insert Table..." */
			gtk_tool_item_set_tooltip_text(item, tip);
			g_free(tip);
			g_strfreev(parts);
		}
		gtk_widget_set_no_show_all(gtk_ui_manager_get_widget(ifactory, "/M/Format"), TRUE); /* hidden by its action */
		gtk_menu_item_set_right_justified(GTK_MENU_ITEM(gtk_ui_manager_get_widget(ifactory, "/M/Language")), TRUE);
		gtk_widget_hide(GTK_WIDGET(bar)); /* shown for Markdown files */
		gtk_widget_set_no_show_all(GTK_WIDGET(bar), TRUE);
	}
	gtk_window_add_accel_group(GTK_WINDOW(window), accel_group);

	gtk_accel_group_connect(
		accel_group, GDK_W, GDK_CONTROL_MASK, 0,
		g_cclosure_new_swap(G_CALLBACK(on_file_close), NULL, NULL));
	gtk_accel_group_connect(
		accel_group, GDK_T, GDK_CONTROL_MASK, 0,
		g_cclosure_new_swap(G_CALLBACK(on_option_always_on_top), NULL, NULL));
	gtk_accel_group_connect(
		accel_group, GDK_M, GDK_CONTROL_MASK, 0,
		g_cclosure_new_swap(G_CALLBACK(on_option_toggle_menubar), NULL, NULL));

	gtk_widget_add_accelerator(
		gtk_ui_manager_get_widget(ifactory, "/M/Edit/Redo"),
		"activate", accel_group, GDK_Y, GDK_CONTROL_MASK, 0);
	gtk_widget_add_accelerator(
		gtk_ui_manager_get_widget(ifactory, "/M/Search/FindNext"),
		"activate", accel_group, GDK_F3, 0, 0);
	gtk_widget_add_accelerator(
		gtk_ui_manager_get_widget(ifactory, "/M/Search/FindPrevious"),
		"activate", accel_group, GDK_F3, GDK_SHIFT_MASK, 0);
	gtk_widget_add_accelerator(
		gtk_ui_manager_get_widget(ifactory, "/M/Search/Replace"),
		"activate", accel_group, GDK_R, GDK_CONTROL_MASK, 0);

	gtk_widget_set_sensitive(
		gtk_ui_manager_get_widget(ifactory, "/M/Search/FindNext"),
		FALSE);
	gtk_widget_set_sensitive(
		gtk_ui_manager_get_widget(ifactory, "/M/Search/FindPrevious"),
		FALSE);

	menu_item_save   = gtk_ui_manager_get_widget(ifactory, "/M/File/Save");
	menu_item_cut    = gtk_ui_manager_get_widget(ifactory, "/M/Edit/Cut");
	menu_item_copy   = gtk_ui_manager_get_widget(ifactory, "/M/Edit/Copy");
	menu_item_paste  = gtk_ui_manager_get_widget(ifactory, "/M/Edit/Paste");
	menu_item_delete = gtk_ui_manager_get_widget(ifactory, "/M/Edit/Delete");
	menu_sensitivity_from_selection_bound(FALSE);

	GtkWidget *recent_item = gtk_ui_manager_get_widget(ifactory, "/M/File/RecentFiles");
	G_GNUC_END_IGNORE_DEPRECATIONS
	if (recent_item)
		gtk_menu_item_set_submenu(GTK_MENU_ITEM(recent_item), recent_create_menu());

	return ifactory;
}