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
 * Format -> Export to HTML and Open in Browser, as in mdview: the Markdown document as a
 * standalone HTML page made by md4c's HTML renderer (src/md4c, MIT) in GitHub's style
 * (src/github-markdown-css, MIT, embedded at build time), light or dark as the browser prefers.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "l3afpad.h"
#include "md4c/md4c-html.h"
#include "highlight/highlight.h"

static const char github_css[] =
#include "github-markdown-css/github-markdown.css.h"
;

/* the page layout github-markdown-css suggests, on <body> so its background fills the window,
 * and md4c's admonitions */
static const char page_css[] =
	"html { color-scheme: light dark; }\n"
	".markdown-body { box-sizing: border-box; min-width: 200px; max-width: 980px; margin: 0 auto; padding: 45px; }\n"
	"@media (max-width: 767px) { .markdown-body { padding: 15px; } }\n"
	".markdown-body div[class^=\"admonition-\"] { padding: 0 1em; margin-bottom: 16px; border-left: .25em solid #1f6feb; }\n"
	".markdown-body .admonition-warning, .markdown-body .admonition-caution { border-left-color: #d29922 !important; }\n"
	".markdown-body .admonition-tip { border-left-color: #1a7f37 !important; }\n"
	".markdown-body .admonition-title { font-weight: 600; text-transform: capitalize; margin: .5em 0 0; }\n"
	/* code blocks highlighted as in the editor: Atom One Light, base16-ocean when dark */
	".markdown-body .hl-1 { color: #a626a4; } .markdown-body .hl-2 { color: #50a14f; }\n"
	".markdown-body .hl-3 { color: #a0a1a7; font-style: italic; } .markdown-body .hl-4 { color: #986801; }\n"
	".markdown-body .hl-5 { color: #e45649; } .markdown-body .hl-6 { color: #4078f2; }\n"
	"@media (prefers-color-scheme: dark) {\n"
	" .markdown-body .hl-1 { color: #b48ead; } .markdown-body .hl-2 { color: #a3be8c; }\n"
	" .markdown-body .hl-3 { color: #65737e; } .markdown-body .hl-4 { color: #d08770; }\n"
	" .markdown-body .hl-5 { color: #bf616a; } .markdown-body .hl-6 { color: #8fa1b3; }\n}\n";

static void append(const MD_CHAR *text, MD_SIZE size, void *data)
{
	g_string_append_len(data, text, size);
}

/* `text` with &amp; &lt; &gt; &quot; back to characters (md4c escapes only these). */
static gchar *unescape(const gchar *text, gsize len)
{
	static const gchar *entities[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}};
	GString *out = g_string_new(NULL);

	for (gsize i = 0; i < len; i++) {
		guint e;

		for (e = 0; text[i] == '&' && e < G_N_ELEMENTS(entities); e++)
			if (!strncmp(text + i, entities[e][0], strlen(entities[e][0])))
				break;
		if (text[i] == '&' && e < G_N_ELEMENTS(entities)) {
			g_string_append(out, entities[e][1]);
			i += strlen(entities[e][0]) - 1;
		} else
			g_string_append_c(out, text[i]);
	}
	return g_string_free(out, FALSE);
}

static void append_escaped(GString *out, const gchar *text, gsize len)
{
	gchar *e = g_markup_escape_text(text, len);

	g_string_append(out, e);
	g_free(e);
}

/* md4c's <pre><code class="language-sh"> blocks colored by the highlight module, as in the
 * editor and the preview: spans of class hl-1 (keyword) .. hl-6 (function). A block that names
 * no language is colored if it is a "$ " shell session. */
static void highlight_code(GString *html)
{
	static const gchar open[] = "<pre><code", named[] = " class=\"language-";
	gsize at = 0;

	while (at < html->len) {
		gchar *start = strstr(html->str + at, open), *content, *close, *code;
		hl_lang lang = HL_LANG_NONE;

		if (!start || !(content = strchr(start + strlen(open), '>')) || !(close = strstr(content, "</code></pre>")))
			break;
		content++;
		if (g_str_has_prefix(start + strlen(open), named)) {
			gchar *name = g_strndup(start + strlen(open) + strlen(named), content - 2 - start - strlen(open) - strlen(named));
			lang = hl_lang_from_name(name);
			g_free(name);
		}
		at = close - html->str;
		code = unescape(content, close - content);
		if (start[strlen(open)] == '>')
			lang = hl_lang_guess(code, strlen(code));
		if (lang != HL_LANG_NONE) {
			gsize code_at = content - html->str;
			gchar **lines = g_strsplit(code, "\n", -1);
			GString *out = g_string_new(NULL);
			gint state = 0;

			for (gint i = 0; lines[i]; i++) {
				hl_span spans[256];
				size_t n = hl_line(lang, lines[i], strlen(lines[i]), &state, spans, G_N_ELEMENTS(spans)), pos = 0;

				if (i)
					g_string_append_c(out, '\n');
				for (size_t k = 0; k < n; k++) {
					append_escaped(out, lines[i] + pos, spans[k].start - pos);
					g_string_append_printf(out, "<span class=\"hl-%d\">", spans[k].kind);
					append_escaped(out, lines[i] + spans[k].start, spans[k].length);
					g_string_append(out, "</span>");
					pos = spans[k].start + spans[k].length;
				}
				append_escaped(out, lines[i] + pos, strlen(lines[i]) - pos);
			}
			g_string_erase(html, code_at, at - code_at);
			g_string_insert(html, code_at, out->str);
			at = code_at + out->len;
			g_string_free(out, TRUE);
			g_strfreev(lines);
		}
		g_free(code);
		at += strlen("</code></pre>");
	}
}

/* id="anchor" on md4c's <h1>..<h6>, as GitHub names them, so links to "#anchor" work. */
static void add_heading_ids(GString *html)
{
	GHashTable *used = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gsize at = 0;

	while (at < html->len) {
		gchar *h = strstr(html->str + at, "<h"), *close;
		const gchar *end;
		GString *text;
		gchar *slug, *id;
		if (!h)
			break;
		at = h - html->str + 2;
		if (h[2] < '1' || h[2] > '6' || h[3] != '>' || !(close = strstr(h, "</h")))
			continue;
		text = g_string_new(NULL);
		for (const gchar *p = h + 4; p < close; p++) { /* the text without tags and entities */
			if (*p == '<' && (end = strchr(p, '>')) && end < close)
				p = end;
			else if (*p == '&' && (end = strchr(p, ';')) && end < close) {
				static const gchar *entities[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}};
				for (guint i = 0; i < G_N_ELEMENTS(entities); i++)
					if (!strncmp(p, entities[i][0], end - p + 1))
						g_string_append(text, entities[i][1]);
				p = end;
			} else
				g_string_append_c(text, *p);
		}
		slug = mdhtml_slug(text->str, used);
		id = g_strdup_printf(" id=\"%s\"", slug);
		g_string_insert(html, h - html->str + 3, id);
		at += strlen(id);
		g_free(id);
		g_free(slug);
		g_string_free(text, TRUE);
	}
	g_hash_table_destroy(used);
}

/* The links and pictures of the page (href="..", src=".."):
 * - "#anchor" spelled out as the heading ids are (md4c writes %D1%80.. for "р", which some
 *   browsers, Pale Moon for one, do not match with id="р..");
 * - relative ones made absolute from `base_dir` if given: a <base> would also send "#anchor"
 *   to that directory instead of this page. */
static void fix_urls(GString *html, const gchar *base_dir)
{
	gchar *base = base_dir ? g_filename_to_uri(base_dir, NULL, NULL) : NULL;
	gchar *body = strstr(html->str, "<body");
	gsize at = body ? body - html->str : 0;

	while (at < html->len) {
		gchar *href = strstr(html->str + at, "href=\""), *src = strstr(html->str + at, "src=\"");
		gchar *attr = href && (!src || href < src) ? href : src, *value, *end, *old, *new = NULL;

		if (!attr || !(end = strchr(value = strchr(attr, '"') + 1, '"')))
			break;
		old = g_strndup(value, end - value);
		if (*old == '#') {
			gchar *decoded = g_uri_unescape_string(old, NULL);
			if (decoded && g_utf8_validate(decoded, -1, NULL))
				new = g_markup_escape_text(decoded, -1);
			g_free(decoded);
		} else if (base && *old && *old != '/' && *old != '?' && !strstr(old, "://")
		           && !g_str_has_prefix(old, "mailto:") && !g_str_has_prefix(old, "data:")) {
			new = g_strconcat(base, "/", old, NULL);
		}
		at = end - html->str + 1;
		if (new) {
			gsize from = value - html->str;

			g_string_erase(html, from, end - value);
			g_string_insert(html, from, new);
			at = from + strlen(new) + 1;
		}
		g_free(new);
		g_free(old);
	}
	g_free(base);
}

/* Markdown `text` as an HTML page titled `name`; relative links and images are taken from
 * `base_dir` if given. */
static gchar *page_html(const gchar *text, const gchar *name, const gchar *base_dir)
{
	GString *out = g_string_new("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
		"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n");
	gchar *title = g_markup_escape_text(name, -1);
	const gchar *md = text, *fm_end;

	if (g_str_has_prefix(md, "\xef\xbb\xbf"))
		md += 3; /* UTF-8 BOM */
	if (g_str_has_prefix(md, "---\n") && (fm_end = strstr(md + 4, "\n---")) && (!fm_end[4] || fm_end[4] == '\n'))
		md = fm_end + 4; /* front matter is metadata, not text */
	g_string_append_printf(out, "<title>%s</title>\n", title);
	g_string_append_printf(out, "<style>\n%s%s</style>\n</head>\n<body class=\"markdown-body\">\n",
		github_css, page_css);
	md_html(md, strlen(md), append, out,
		MD_DIALECT_GITHUB | MD_FLAG_HIGHLIGHT | MD_FLAG_LATEXMATHSPANS | MD_FLAG_WIKILINKS, 0);
	highlight_code(out);
	add_heading_ids(out);
	fix_urls(out, base_dir);
	g_string_append(out, "</body>\n</html>\n");
	g_free(title);
	return g_string_free(out, FALSE);
}

/* The document in the editor as an HTML page. */
static gchar *to_html(const gchar *base_dir)
{
	GtkTextIter start, end;
	gchar *text, *name, *html;

	gtk_text_buffer_get_bounds(pub->mw->buffer, &start, &end);
	text = gtk_text_buffer_get_text(pub->mw->buffer, &start, &end, FALSE);
	name = pub->fi->filename ? g_path_get_basename(pub->fi->filename) : g_strdup(_("Untitled"));
	html = page_html(text, name, base_dir);
	g_free(name);
	g_free(text);
	return html;
}

/* l3afpad --html FROM.md [TO.html]: converts without a window; no TO (or "-") writes to standard
 * output. Returns the exit status. */
gint mdhtml_convert(const gchar *from, const gchar *to)
{
	gchar *text, *name, *html, *from_dir, *to_dir = NULL, *base = NULL;
	GError *error = NULL;
	gsize len;
	gint status = 0;
	gboolean to_stdout = !to || !strcmp(to, "-");

	if (!g_file_get_contents(from, &text, &len, &error)) {
		g_printerr("%s: %s\n", PACKAGE, error->message);
		g_error_free(error);
		return 1;
	}
	if (!g_utf8_validate(text, len, NULL)) {
		g_printerr("%s: %s: %s\n", PACKAGE, from, _("not UTF-8 text"));
		g_free(text);
		return 1;
	}
	from_dir = g_path_get_dirname(from);
	if (!to_stdout)
		to_dir = g_path_get_dirname(to);
	/* relative links point next to FROM: they need a base unless TO is in the same directory */
	if (to_stdout || strcmp(from_dir, to_dir))
		base = g_canonicalize_filename(from_dir, NULL);
	name = g_path_get_basename(from);
	html = page_html(text, name, base);
	if (to_stdout)
		status = fputs(html, stdout) < 0 || fflush(stdout) != 0;
	else if (!g_file_set_contents(to, html, -1, &error)) {
		g_printerr("%s: %s\n", PACKAGE, error->message);
		g_error_free(error);
		status = 1;
	}
	g_free(html);
	g_free(name);
	g_free(base);
	g_free(to_dir);
	g_free(from_dir);
	g_free(text);
	return status;
}

static gboolean write_html(const gchar *path, const gchar *base_dir)
{
	gchar *html = to_html(base_dir);
	GError *error = NULL;
	gboolean ok = g_file_set_contents(path, html, -1, &error);

	if (!ok) {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_ERROR, "%s", error->message);
		g_error_free(error);
	}
	g_free(html);
	return ok;
}

/* "notes.md" -> "notes.html" */
static gchar *html_name(void)
{
	gchar *base = pub->fi->filename ? g_path_get_basename(pub->fi->filename) : g_strdup("untitled.md");
	gchar *dot = strrchr(base, '.');
	gchar *name;

	if (dot && dot != base)
		*dot = '\0';
	name = g_strconcat(base, ".html", NULL);
	g_free(base);
	return name;
}

void on_md_export_html(void)
{
	GtkWidget *dialog = gtk_file_chooser_dialog_new(_("Export to HTML"), GTK_WINDOW(pub->mw->window),
		GTK_FILE_CHOOSER_ACTION_SAVE, _("_Cancel"), GTK_RESPONSE_CANCEL, _("_Save"), GTK_RESPONSE_ACCEPT, NULL);
	gchar *name = html_name();
	gchar *md_dir = pub->fi->filename ? g_path_get_dirname(pub->fi->filename) : NULL;

	gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
	if (md_dir)
		gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), md_dir);
	gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), name);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
		gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
		gchar *dir = g_path_get_dirname(path);
		/* next to the document relative links work as they are; elsewhere they need a base */
		write_html(path, md_dir && strcmp(dir, md_dir) ? md_dir : NULL);
		g_free(dir);
		g_free(path);
	}
	gtk_widget_destroy(dialog);
	g_free(md_dir);
	g_free(name);
}

/* The anchor of a heading as GitHub makes it: lower case, letters (any script), digits, "-"
 * and "_" kept, spaces to "-", the rest dropped; "-1", "-2" for repeated ones (`used` collects
 * them, may be NULL). "Привет, мир!" -> "привет-мир". */
static int plain_text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *data)
{
	if (type != MD_TEXT_HTML && type != MD_TEXT_NULLCHAR)
		g_string_append_len(data, text, size);
	return 0;
}

static int plain_block(MD_BLOCKTYPE type, void *detail, void *data) { return 0; }
static int plain_span(MD_SPANTYPE type, void *detail, void *data) { return 0; }

/* A heading's Markdown as the text the preview and the HTML show (emphasis marks gone, code and
 * underscores kept, a link's address dropped), for its anchor. Read by md4c as a heading, so
 * "1. Text" is not taken for a list. */
gchar *mdhtml_heading_text(const gchar *markdown)
{
	MD_PARSER parser = { .flags = MD_DIALECT_GITHUB | MD_FLAG_LATEXMATHSPANS | MD_FLAG_WIKILINKS,
		.enter_block = plain_block, .leave_block = plain_block, .enter_span = plain_span,
		.leave_span = plain_span, .text = plain_text };
	gchar *md = g_strconcat("# ", markdown, NULL);
	GString *out = g_string_new(NULL);

	md_parse(md, strlen(md), &parser, out);
	g_free(md);
	return g_string_free(out, FALSE);
}

gchar *mdhtml_slug(const gchar *heading, GHashTable *used)
{
	gchar *lower = g_utf8_strdown(heading, -1), *slug;
	GString *out = g_string_new(NULL);

	for (const gchar *p = g_strstrip(lower); *p; p = g_utf8_next_char(p)) {
		gunichar c = g_utf8_get_char(p);
		if (g_unichar_isalnum(c) || c == '-' || c == '_')
			g_string_append_unichar(out, c);
		else if (c == ' ')
			g_string_append_c(out, '-');
	}
	g_free(lower);
	slug = g_string_free(out, FALSE);
	if (used) {
		gchar *base = slug;
		slug = g_strdup(base);
		for (gint n = 1; g_hash_table_contains(used, slug); n++) {
			g_free(slug);
			slug = g_strdup_printf("%s-%d", base, n);
		}
		g_free(base);
		g_hash_table_add(used, g_strdup(slug));
	}
	return slug;
}

/* Opens a page or link: $BROWSER (a command, may have arguments) if set, else xdg-open, else
 * GIO's default. xdg-open before GIO: for a .desktop file whose Exec line has no %u (as in
 * "Exec=soft-add firefox"), GIO passes local files but drops web addresses, which opens an
 * empty browser window; xdg-open appends the address in any case. */
void mdhtml_open_uri(const gchar *uri)
{
	const gchar *browser = g_getenv("BROWSER");
	gchar *xdg_open = g_find_program_in_path("xdg-open");
	GError *error = NULL;
	gchar **argv;
	gint argc;

	if ((browser && *browser && g_shell_parse_argv(browser, &argc, &argv, NULL))
		|| (xdg_open && g_shell_parse_argv("xdg-open", &argc, &argv, NULL))) {
		argv = g_renew(gchar *, argv, argc + 2);
		argv[argc] = g_strdup(uri);
		argv[argc + 1] = NULL;
		g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error);
		g_strfreev(argv);
	} else
		gtk_show_uri_on_window(GTK_WINDOW(pub->mw->window), uri, GDK_CURRENT_TIME, &error);
	g_free(xdg_open);
	if (error) {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_ERROR, "%s", error->message);
		g_error_free(error);
	}
}

void on_md_open_browser(void)
{
	/* shortcut: one private directory per run, left in the temporary directory after exit */
	static gchar *dir;
	gchar *name, *path, *uri, *md_dir;

	if (!dir && !(dir = g_dir_make_tmp("l3afpad-XXXXXX", NULL))) {
		run_dialog_message(pub->mw->window, GTK_MESSAGE_ERROR, "%s", g_strerror(errno));
		return;
	}
	name = html_name();
	path = g_build_filename(dir, name, NULL);
	md_dir = pub->fi->filename ? g_path_get_dirname(pub->fi->filename) : NULL;
	if (write_html(path, md_dir)) {
		uri = g_filename_to_uri(path, NULL, NULL);
		mdhtml_open_uri(uri);
		g_free(uri);
	}
	g_free(md_dir);
	g_free(path);
	g_free(name);
}
