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

#define _L3AFPAD_MAIN
#include "l3afpad.h"
#include <glib/gstdio.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

PublicData *pub;

typedef struct {
	gint width;
	gint height;
	gchar *fontname;
	gboolean wordwrap;
	gboolean linenumbers;
	gboolean autoindent;
	gboolean focussave;
	gint tabwidth;
	gboolean autosave;
	guint autosavetimer;
	gboolean autosavesamedir;
	guint autosaveimmediatechanges;
	gboolean syntaxhighlight;
	gint mccolors;                   /* 0 off, 1 mc default skin, 2 darkfar */
	gboolean mdsplit, mdsplitbelow;  /* Format -> Split View, Split Layout */
	gint mdsplitpos;                 /* the editor's share of the split, in thousandths */
	gboolean mdoutline;              /* View -> Outline */
	gboolean mdlive;                 /* View -> Formatted Editing */
	gchar *mdfont;                   /* View -> Markdown Font, "" for the default */
	gboolean trimspaces;             /* Options -> Trim Trailing Spaces on Save */
	gboolean statusbar;              /* View -> Status Bar */
} Conf;

static void load_config_file(Conf *conf)
{
	FILE *fp;
	gchar *path;
	gchar buf[BUFSIZ];
	gchar **num;

	path = g_build_filename(g_get_user_config_dir(),
	    PACKAGE, PACKAGE "rc", NULL);
	fp = fopen(path, "r");
	g_free(path);
	if (!fp)
		return;

	if (fgets(buf, sizeof(buf), fp)) {
		num = g_strsplit(buf, "." , 3);
		if ((atoi(num[0]) >= 1) || ((atoi(num[0]) == 0) && (atoi(num[1]) >= 8) && (atoi(num[2]) >= 0))) {
			fgets(buf, sizeof(buf), fp);
			conf->width = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->height = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			g_free(conf->fontname);
			conf->fontname = g_strdup(g_strchomp(buf));
			fgets(buf, sizeof(buf), fp);
			if (buf[0] == '\n') /* versions 1.0.2-17/18 wrote the font with an extra line break */
				fgets(buf, sizeof(buf), fp);
			conf->wordwrap = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->linenumbers = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->autoindent = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->focussave = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->tabwidth = atoi(buf) > 0 ? atoi(buf) : get_current_tab_width();
			fgets(buf, sizeof(buf), fp);
			conf->autosave = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->autosavetimer = atoi(buf) > 0 ? atoi(buf) : 10000;
			fgets(buf, sizeof(buf), fp);
			conf->autosavesamedir = atoi(buf);
			fgets(buf, sizeof(buf), fp);
			conf->autosaveimmediatechanges = atoi(buf) > 0 ? atoi(buf) : 150;
			if (fgets(buf, sizeof(buf), fp)) /* missing in config files before syntax highlighting */
				conf->syntaxhighlight = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mccolors = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mdsplit = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mdsplitbelow = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mdsplitpos = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mdoutline = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->mdlive = atoi(buf);
			if (fgets(buf, sizeof(buf), fp)) {
				g_free(conf->mdfont);
				conf->mdfont = g_strdup(g_strchomp(buf));
			}
			if (fgets(buf, sizeof(buf), fp))
				conf->trimspaces = atoi(buf);
			if (fgets(buf, sizeof(buf), fp))
				conf->statusbar = atoi(buf);
		}
		g_strfreev(num);
	}
	fclose(fp);
}

void save_config_file(void)
{
	FILE *fp;
	gchar *path;
	gint width, height, tabwidth;
	guint autosavetimer, autosaveimmediatechanges;
	gchar *fontname;
	gboolean wordwrap, linenumbers, autoindent, autosave, autosavesamedir, focussave, syntaxhighlight;
	gint mccolors;
	gboolean mdsplit, mdsplitbelow, mdoutline, mdlive, trimspaces, statusbar;

	gtk_window_get_size(GTK_WINDOW(pub->mw->window), &width, &height);
	fontname = g_strdup(font_get_editor()); /* not the one Formatted Editing shows */
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	wordwrap = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/View/WordWrap")));
	linenumbers = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/View/LineNumbers")));
	autoindent = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/Options/AutoIndent")));
	syntaxhighlight = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/View/SyntaxHighlight")));
	mccolors = gtk_radio_action_get_current_value(
		GTK_RADIO_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/View/McColors/McOff")));
	focussave = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/Options/SaveOnFocus")));
	mdsplit = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplit")));
	mdoutline = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdOutline")));
	mdlive = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdLive")));
	trimspaces = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/Options/TrimSpaces")));
	statusbar = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/StatusBar")));
	mdsplitbelow = gtk_radio_action_get_current_value(
		GTK_RADIO_ACTION(gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplitLayout/MdSplitRight")));
	tabwidth = get_current_tab_width();
	autosave = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/Options/AutoSave")));
	autosavetimer = autosave_get_timer();
	autosavesamedir = gtk_toggle_action_get_active(
		GTK_TOGGLE_ACTION(gtk_ui_manager_get_action(pub->mw->menubar,
			"/M/Options/AutoSaveSameDir")));
	G_GNUC_END_IGNORE_DEPRECATIONS
	autosaveimmediatechanges = autosave_get_immediate_changes();

	path = g_build_filename(g_get_user_config_dir(), PACKAGE, NULL);
	if (!g_file_test(path, G_FILE_TEST_IS_DIR))
		g_mkdir_with_parents(path, 0700);
	g_free(path);
	path = g_build_filename(g_get_user_config_dir(),
	    PACKAGE, PACKAGE "rc", NULL);
	fp = fopen(path, "w");
	if (!fp) {
		g_print("%s: can't save config file - %s\n", PACKAGE, path);
		return;
	}
	g_free(path);

	fprintf(fp, "%s\n", PACKAGE_VERSION);
	fprintf(fp, "%d\n", width);
	fprintf(fp, "%d\n", height);
	fprintf(fp, "%s\n", fontname);
	fprintf(fp, "%d\n", wordwrap);
	fprintf(fp, "%d\n", linenumbers);
	fprintf(fp, "%d\n", autoindent);
	fprintf(fp, "%d\n", focussave);
	fprintf(fp, "%d\n", tabwidth);
	fprintf(fp, "%d\n", autosave);
	fprintf(fp, "%u\n", autosavetimer);
	fprintf(fp, "%d\n", autosavesamedir);
	fprintf(fp, "%u\n", autosaveimmediatechanges);
	fprintf(fp, "%d\n", syntaxhighlight);
	fprintf(fp, "%d\n", mccolors);
	fprintf(fp, "%d\n", mdsplit);
	fprintf(fp, "%d\n", mdsplitbelow);
	fprintf(fp, "%d\n", mdpreview_get_split_position());
	fprintf(fp, "%d\n", mdoutline);
	fprintf(fp, "%d\n", mdlive);
	fprintf(fp, "%s\n", font_get_markdown());
	fprintf(fp, "%d\n", trimspaces);
	fprintf(fp, "%d\n", statusbar);
	fclose(fp);

	g_free(fontname);
}

gint jump_linenum = 0;
GtkClipboard *selection_primary = NULL;

static void parse_args(gint argc, gchar **argv, FileInfo *fi)
{
	EncArray *encarray;
	gint i;
	GError *error = NULL;

	GOptionContext *context;
	gchar *opt_codeset = NULL;
	gint opt_tab_width = 0;
	gboolean opt_jump = 0;
	gboolean opt_version = FALSE;
	gboolean opt_html = FALSE;
	GOptionEntry entries[] =
	{
		{ "codeset", 0, 0, G_OPTION_ARG_STRING, &opt_codeset, "Set codeset to open file", "CODESET" },
		{ "tab-width", 0, 0, G_OPTION_ARG_INT, &opt_tab_width, "Set tab width", "WIDTH" },
		{ "jump", 0, 0, G_OPTION_ARG_INT, &opt_jump, "Jump to specified line", "LINENUM" },
		{ "version", 0, 0, G_OPTION_ARG_NONE, &opt_version, "Show version number", NULL },
		{ "html", 0, 0, G_OPTION_ARG_NONE, &opt_html, "Convert Markdown to HTML and exit: --html FROM.md [TO.html] (standard output without TO.html); must come first", NULL },
		{ NULL, 0, 0, G_OPTION_ARG_NONE, NULL, NULL, NULL }
	};

	context = g_option_context_new("[filename]");
	g_option_context_add_main_entries(context, entries, PACKAGE);
	g_option_context_add_group(context, gtk_get_option_group(TRUE));
	g_option_context_set_ignore_unknown_options(context, FALSE);
	g_option_context_parse(context, &argc, &argv, &error);
	g_option_context_free(context);

	if (error) {
		g_print("%s: %s\n", PACKAGE, error->message);
		g_error_free(error);
		exit(-1);
	}
	if (opt_html) { /* main() handles "--html FROM [TO]" as the first arguments */
		g_printerr("%s: usage: %s --html FROM.md [TO.html]\n", PACKAGE, PACKAGE);
		exit(1);
	}
	if (opt_version) {
		g_print("%s\n", PACKAGE_STRING);
		exit(0);
	}
	if (opt_codeset) {
		g_convert("TEST", -1, "UTF-8", opt_codeset, NULL, NULL, &error);
		if (error) {
			g_error_free(error);
			error = NULL;
		} else {
			g_free(fi->charset);
			fi->charset = g_strdup(opt_codeset);
		}
	}
	if (opt_tab_width)
		indent_set_default_tab_width(opt_tab_width);
	if (opt_jump)
		jump_linenum = opt_jump;

	if (fi->charset
		&& (g_ascii_strcasecmp(fi->charset, get_default_charset()) != 0)
		&& (g_ascii_strcasecmp(fi->charset, "UTF-8") != 0)) {
		encarray = get_encoding_items(get_encoding_code());
		for (i = 0; i < ENCODING_MAX_ITEM_NUM; i++)
			if (encarray->item[i])
				if (g_ascii_strcasecmp(fi->charset, encarray->item[i]) == 0)
					break;
		if (i == ENCODING_MAX_ITEM_NUM)
			fi->charset_flag = TRUE;
	}

	if (argc >= 2)
		fi->filename = parse_file_uri(argv[1]);
}

gint main(gint argc, gchar **argv)
{
	Conf *conf;
	gchar *stdin_data = NULL;

	srand((unsigned int) time(NULL));

	bindtextdomain(PACKAGE, LOCALEDIR);
	bind_textdomain_codeset(PACKAGE, "UTF-8");
	textdomain(PACKAGE);

	pub = g_malloc(sizeof(PublicData));
	pub->fi = g_malloc(sizeof(FileInfo));
	pub->fi->filename     = NULL;
	pub->fi->charset      = NULL;
	pub->fi->charset_flag = FALSE;
	pub->fi->lineend      = LF;

	/* before the GTK options, which need a display */
	if (argc >= 3 && argc <= 4 && !strcmp(argv[1], "--html")) {
		setlocale(LC_ALL, ""); /* gtk_init() does it otherwise; for translated messages */
		return mdhtml_convert(argv[2], argc == 4 ? argv[3] : NULL);
	}
	parse_args(argc, argv, pub->fi);

#if !ENABLE_XINPUT2
	gdk_disable_multidevice();
#endif

	gtk_init(&argc, &argv);
	g_set_application_name(PACKAGE_NAME);

	selection_primary = gtk_clipboard_get(GDK_SELECTION_PRIMARY);

	pub->mw = create_main_window();

	conf = g_malloc(sizeof(Conf));
	conf->width       = 600;
	conf->height      = 400;
	conf->fontname    = g_strdup("Monospace 12");
	conf->wordwrap    = FALSE;
	conf->linenumbers = FALSE;
	conf->autoindent  = FALSE;
	conf->statusbar   = TRUE;
	conf->focussave   = FALSE;
	conf->tabwidth    = get_current_tab_width();
	conf->autosave    = FALSE;
	conf->autosavetimer = 10000;
	conf->autosavesamedir = FALSE;
	conf->autosaveimmediatechanges = 150;
	conf->syntaxhighlight = TRUE;
	conf->mccolors = 0;
	conf->mdsplit = FALSE;
	conf->mdsplitbelow = FALSE;
	conf->mdsplitpos = 500;
	conf->mdoutline = FALSE;
	conf->mdlive = TRUE; /* the main way to edit Markdown */
	conf->mdfont = g_strdup("");

	load_config_file(conf);

	gtk_window_set_default_size(
		GTK_WINDOW(pub->mw->window), conf->width, conf->height);
	font_set_markdown(conf->mdfont);
	set_text_font_by_name(pub->mw->view, conf->fontname);

	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/View/WordWrap")),
		conf->wordwrap);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/View/LineNumbers")),
		conf->linenumbers);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/View/SyntaxHighlight")),
		conf->syntaxhighlight);
	syntax_set_enabled(conf->syntaxhighlight);
	gtk_radio_action_set_current_value(GTK_RADIO_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/McColors/McOff")),
		conf->mccolors);
	mdpreview_set_split_position(conf->mdsplitpos);
	gtk_radio_action_set_current_value(GTK_RADIO_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplitLayout/MdSplitRight")),
		conf->mdsplitbelow != 0);
	gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdSplit")),
		conf->mdsplit);
	gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdOutline")),
		conf->mdoutline);
	gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/MdLive")),
		conf->mdlive);
	indent_set_default_tab_width(conf->tabwidth);
	indent_refresh_tab_width(pub->mw->view);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Options/AutoIndent")),
		conf->autoindent);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Options/AutoSave")),
		conf->autosave);
	autosave_set_state(conf->autosave);
	autosave_set_timer(conf->autosavetimer);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Options/AutoSaveSameDir")),
		conf->autosavesamedir);
	autosave_set_same_dir(conf->autosavesamedir);
	autosave_set_immediate_changes(conf->autosaveimmediatechanges);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Options/SaveOnFocus")),
		conf->focussave);
	gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Options/TrimSpaces")),
		conf->trimspaces);
	gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(
		gtk_ui_manager_get_action(pub->mw->menubar, "/M/View/StatusBar")), conf->statusbar);
	statusbar_show(conf->statusbar); /* also when it is off: the toggle did not change */

	gtk_widget_show_all(pub->mw->window);
	g_free(conf->fontname);
	g_free(conf->mdfont);
	g_free(conf);

#if ENABLE_EMACS
	check_emacs_key_theme(GTK_WINDOW(pub->mw->window), pub->mw->menubar);
#endif

	hlight_init(pub->mw->buffer);
	syntax_init(pub->mw->view);
	undo_init(pub->mw->view,
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Edit/Undo"),
		gtk_ui_manager_get_widget(pub->mw->menubar, "/M/Edit/Redo"));
//	hlight_init(pub->mw->buffer);
	G_GNUC_END_IGNORE_DEPRECATIONS
	dnd_init(pub->mw->view);

	if (pub->fi->filename) {
		if (!file_open_real(pub->mw->view, pub->fi))
			recent_add_file(pub->fi->filename);
	}
#ifdef G_OS_UNIX
	else
		stdin_data = gedit_utils_get_stdin();
#endif
	if (stdin_data) {
		gchar *str;
		GtkTextIter iter;

		str = g_convert(stdin_data, -1, "UTF-8",
			get_default_charset(), NULL, NULL, NULL);
		g_free(stdin_data);

//		gtk_text_buffer_set_text(buffer, "", 0);
		gtk_text_buffer_get_start_iter(pub->mw->buffer, &iter);
		gtk_text_buffer_insert(pub->mw->buffer, &iter, str, strlen(str));
		gtk_text_buffer_get_start_iter(pub->mw->buffer, &iter);
		gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
		gtk_text_buffer_set_modified(pub->mw->buffer, FALSE);
		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(pub->mw->view), &iter, 0, FALSE, 0, 0);
		g_free(str);
	}

	if (jump_linenum) {
		GtkTextIter iter;

		gtk_text_buffer_get_iter_at_line(pub->mw->buffer, &iter, jump_linenum - 1);
		gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
//		gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(textview), &iter, 0.1, FALSE, 0.5, 0.5);
		scroll_to_cursor(pub->mw->buffer, 0.25);
	}

	set_main_window_title();
	indent_refresh_tab_width(pub->mw->view);
//	hlight_apply_all(pub->mw->buffer);

	gtk_main();

	return 0;
}
