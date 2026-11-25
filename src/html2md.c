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
 * HTML to Markdown, for Edit -> Paste as Markdown: what a browser, LibreOffice, Word or Google
 * Docs put on the clipboard as text/html. Rules as Turndown's (clipboard2markdown): headings,
 * bold and italic (also set with styles, as Google Docs and Word do), strikethrough, code,
 * code blocks, links, pictures, nested lists, quotes, rules, tables as pipe tables.
 * libxml2's HTML parser reads it.
 */

#include <string.h>
#include <libxml/HTMLparser.h>
#include <libxml/tree.h>
#include <glib.h>
#include "html2md.h"

typedef struct {
	gboolean code;	/* in inline <code>: no escaping */
	gboolean cell;	/* in a table cell: <br> stays <br> */
} Ctx;

static void render_children(xmlNode *n, GString *out, Ctx c);

static gboolean is(xmlNode *n, const gchar *name)
{
	return n->type == XML_ELEMENT_NODE && !g_ascii_strcasecmp((const gchar *)n->name, name);
}

static gchar *attr(xmlNode *n, const gchar *name)
{
	xmlChar *v = xmlGetProp(n, (const xmlChar *)name);
	gchar *s = v ? g_strdup((const gchar *)v) : NULL;

	xmlFree(v);
	return s;
}

static gboolean any_of(xmlNode *n, const gchar * const *names)
{
	for (; *names; names++)
		if (is(n, *names))
			return TRUE;
	return FALSE;
}

/* Trailing spaces off, then exactly a blank line, unless at the very start. */
static void block_sep(GString *out)
{
	while (out->len && out->str[out->len - 1] == ' ')
		g_string_truncate(out, out->len - 1);
	if (!out->len)
		return;
	if (out->str[out->len - 1] != '\n')
		g_string_append_c(out, '\n');
	if (out->len < 2 || out->str[out->len - 2] != '\n')
		g_string_append_c(out, '\n');
}

/* The value of a CSS property in a style attribute, lower case; NULL if not there. */
static gchar *style_value(xmlNode *n, const gchar *property)
{
	gchar *style = attr(n, "style"), **decls, *value = NULL;

	if (!style)
		return NULL;
	decls = g_strsplit(style, ";", -1);
	for (gint i = 0; decls[i] && !value; i++) {
		gchar **kv = g_strsplit(decls[i], ":", 2);
		if (kv[0] && kv[1] && !g_ascii_strcasecmp(g_strstrip(kv[0]), property))
			value = g_ascii_strdown(g_strstrip(kv[1]), -1);
		g_strfreev(kv);
	}
	g_strfreev(decls);
	g_free(style);
	return value;
}

/* Text: white space collapsed as a browser does, Markdown's marks escaped. */
static void text(const gchar *t, GString *out, Ctx c)
{
	for (const gchar *p = t; *p; p++) {
		if (g_ascii_isspace(*p) || ((guchar)p[0] == 0xC2 && (guchar)p[1] == 0xA0 && (p++, TRUE))) { /* also &nbsp; */
			if (out->len && out->str[out->len - 1] != ' ' && out->str[out->len - 1] != '\n')
				g_string_append_c(out, ' ');
			continue;
		}
		if (!c.code && strchr("\\*_`[]", *p))
			g_string_append_c(out, '\\');
		else if (!c.code && *p == '#' && (!out->len || out->str[out->len - 1] == '\n'))
			g_string_append_c(out, '\\'); /* not a heading */
		g_string_append_c(out, *p);
	}
}

/* `mark`text`mark` around the children, the spaces at their edges kept outside. */
static void wrap(xmlNode *n, GString *out, Ctx c, const gchar *mark)
{
	GString *in = g_string_new(NULL);
	gsize lead, len;

	render_children(n, in, c);
	lead = strspn(in->str, " ");
	len = in->len;
	while (len > lead && in->str[len - 1] == ' ')
		len--;
	if (len > lead) {
		if (lead && out->len && out->str[out->len - 1] != ' ' && out->str[out->len - 1] != '\n')
			g_string_append_c(out, ' ');
		g_string_append(out, mark);
		g_string_append_len(out, in->str + lead, len - lead);
		g_string_append(out, mark);
		if (len < in->len)
			g_string_append_c(out, ' ');
	}
	g_string_free(in, TRUE);
}

/* Lines of `s` after the first indented by `indent` spaces, or prefixed (quotes). */
static void append_indented(GString *out, const gchar *s, const gchar *first, const gchar *rest)
{
	gchar **lines = g_strsplit(s, "\n", -1);

	for (gint i = 0; lines[i]; i++) {
		if (i)
			g_string_append_c(out, '\n');
		if (*lines[i] || !i)
			g_string_append(out, i ? rest : first);
		else if (rest[0] == '>')
			g_string_append_c(out, '>');
		g_string_append(out, lines[i]);
	}
	g_strfreev(lines);
}

static gchar *trimmed(GString *s)
{
	return g_strstrip(g_strdup(s->str));
}

static void render_list(xmlNode *list, GString *out, Ctx c)
{
	gboolean ordered = is(list, "ol");
	gchar *start = attr(list, "start");
	gint number = start ? atoi(start) : 1;

	g_free(start);
	block_sep(out);
	for (xmlNode *li = list->children; li; li = li->next) {
		GString *item;
		gchar *body, *marker, *indent;
		GRegex *blank;

		if (!is(li, "li"))
			continue;
		item = g_string_new(NULL);
		render_children(li, item, c);
		body = trimmed(item);
		blank = g_regex_new("\n{2,}", 0, 0, NULL); /* a tight list */
		{
			gchar *tight = g_regex_replace_literal(blank, body, -1, 0, "\n", 0, NULL);
			g_free(body);
			body = tight;
		}
		g_regex_unref(blank);
		marker = ordered ? g_strdup_printf("%d. ", number++) : g_strdup("- ");
		indent = g_strnfill(strlen(marker), ' ');
		if (out->len && out->str[out->len - 1] != '\n')
			g_string_append_c(out, '\n');
		append_indented(out, body, marker, indent);
		g_string_append_c(out, '\n');
		g_free(indent);
		g_free(marker);
		g_free(body);
		g_string_free(item, TRUE);
	}
	block_sep(out);
}

/* A cell: one line, | escaped, line breaks as <br>. */
static gchar *cell_text(xmlNode *cell, Ctx c)
{
	GString *s = g_string_new(NULL);
	gchar *t, **parts, *joined;

	c.cell = TRUE;
	render_children(cell, s, c);
	t = trimmed(s);
	g_string_free(s, TRUE);
	parts = g_strsplit(t, "|", -1);
	joined = g_strjoinv("\\|", parts);
	g_strfreev(parts);
	g_free(t);
	parts = g_strsplit(joined, "\n", -1);
	g_free(joined);
	for (gint i = 0; parts[i]; i++)
		g_strstrip(parts[i]);
	t = g_strjoinv("<br>", parts);
	g_strfreev(parts);
	return t;
}

static void collect_rows(xmlNode *n, GPtrArray *rows)
{
	for (xmlNode *ch = n->children; ch; ch = ch->next)
		if (is(ch, "tr"))
			g_ptr_array_add(rows, ch);
		else if (is(ch, "thead") || is(ch, "tbody") || is(ch, "tfoot"))
			collect_rows(ch, rows);
}

/* A pipe table; the first row is the header, as GitHub and Pandoc need one. */
static void render_table(xmlNode *table, GString *out, Ctx c)
{
	GPtrArray *rows = g_ptr_array_new(), *cells = g_ptr_array_new_with_free_func((GDestroyNotify)g_ptr_array_unref);
	guint columns = 0;

	collect_rows(table, rows);
	for (guint r = 0; r < rows->len; r++) {
		GPtrArray *row = g_ptr_array_new_with_free_func(g_free);
		for (xmlNode *td = ((xmlNode *)rows->pdata[r])->children; td; td = td->next)
			if (is(td, "td") || is(td, "th"))
				g_ptr_array_add(row, cell_text(td, c));
		columns = MAX(columns, row->len);
		g_ptr_array_add(cells, row);
	}
	block_sep(out);
	for (guint r = 0; r < cells->len && columns; r++) {
		GPtrArray *row = cells->pdata[r];
		g_string_append(out, "|");
		for (guint i = 0; i < columns; i++)
			g_string_append_printf(out, " %s |", i < row->len ? (gchar *)row->pdata[i] : "");
		g_string_append_c(out, '\n');
		if (!r) {
			g_string_append(out, "|");
			for (guint i = 0; i < columns; i++)
				g_string_append(out, " --- |");
			g_string_append_c(out, '\n');
		}
	}
	block_sep(out);
	g_ptr_array_unref(cells);
	g_ptr_array_unref(rows);
}

/* The language of a code block: class="language-x" (or lang-x) on <pre> or its <code>. */
static gchar *code_language(xmlNode *pre)
{
	for (xmlNode *n = pre; n; n = n == pre ? pre->children : n->next) {
		gchar *cls = (n == pre || is(n, "code")) ? attr(n, "class") : NULL, **words, *lang = NULL;

		if (!cls)
			continue;
		words = g_strsplit(cls, " ", -1);
		for (gint i = 0; words[i] && !lang; i++)
			if (g_str_has_prefix(words[i], "language-") || g_str_has_prefix(words[i], "lang-"))
				lang = g_strdup(strchr(words[i], '-') + 1);
		g_strfreev(words);
		g_free(cls);
		if (lang)
			return lang;
	}
	return g_strdup("");
}

static void render_node(xmlNode *n, GString *out, Ctx c)
{
	static const gchar *skip[] = { "script", "style", "head", "title", "meta", "link", "noscript", "template", NULL };
	static const gchar *block[] = { "p", "div", "section", "article", "header", "footer", "main", "nav", "aside",
		"figure", "figcaption", "address", "center", "form", "fieldset", "details", "summary", "dl", "dt", "dd", NULL };
	gchar *weight = NULL, *slant = NULL, *line = NULL;
	gboolean bold, italic, strike;

	if (n->type == XML_TEXT_NODE || n->type == XML_CDATA_SECTION_NODE) {
		text((const gchar *)n->content, out, c);
		return;
	}
	if (n->type != XML_ELEMENT_NODE || any_of(n, skip))
		return;
	if (is(n, "br")) {
		while (out->len && out->str[out->len - 1] == ' ')
			g_string_truncate(out, out->len - 1);
		g_string_append(out, c.cell ? "<br>" : "  \n");
		return;
	}
	if (is(n, "hr")) {
		block_sep(out);
		g_string_append(out, "---");
		block_sep(out);
		return;
	}
	if (strlen((const gchar *)n->name) == 2 && g_ascii_tolower(n->name[0]) == 'h' && n->name[1] >= '1' && n->name[1] <= '6') {
		GString *h = g_string_new(NULL);
		gchar *t;

		render_children(n, h, c);
		t = trimmed(h);
		block_sep(out);
		if (*t)
			g_string_append_printf(out, "%s %s", (const gchar *)"######" + 6 - (n->name[1] - '0'), t);
		block_sep(out);
		g_free(t);
		g_string_free(h, TRUE);
		return;
	}
	if (is(n, "ul") || is(n, "ol")) {
		render_list(n, out, c);
		return;
	}
	if (is(n, "table")) {
		render_table(n, out, c);
		return;
	}
	if (is(n, "blockquote")) {
		GString *q = g_string_new(NULL);
		gchar *t;

		render_children(n, q, c);
		t = trimmed(q);
		block_sep(out);
		append_indented(out, t, "> ", "> ");
		block_sep(out);
		g_free(t);
		g_string_free(q, TRUE);
		return;
	}
	if (is(n, "pre")) {
		xmlChar *content = xmlNodeGetContent(n);
		gchar *lang = code_language(n), *code = g_strdup((const gchar *)content);
		gsize len = strlen(code);

		while (len && code[len - 1] == '\n')
			code[--len] = '\0';
		block_sep(out);
		g_string_append_printf(out, "```%s\n%s\n```", lang, code);
		block_sep(out);
		g_free(code);
		g_free(lang);
		xmlFree(content);
		return;
	}
	if (is(n, "code") || is(n, "kbd") || is(n, "samp") || is(n, "tt")) {
		xmlChar *content = xmlNodeGetContent(n);
		const gchar *mark = strchr((const gchar *)content, '`') ? "``" : "`";
		Ctx in = c;

		in.code = TRUE;
		xmlFree(content);
		wrap(n, out, in, mark);
		return;
	}
	if (is(n, "a")) {
		gchar *href = attr(n, "href");
		GString *label = g_string_new(NULL);
		gchar *t;

		render_children(n, label, c);
		t = trimmed(label);
		if (href && *t && !g_str_has_prefix(href, "javascript:"))
			g_string_append_printf(out, "[%s](%s)", t, href);
		else
			g_string_append(out, label->str);
		g_free(t);
		g_free(href);
		g_string_free(label, TRUE);
		return;
	}
	if (is(n, "img")) {
		gchar *src = attr(n, "src"), *alt = attr(n, "alt");

		if (src)
			g_string_append_printf(out, "![%s](%s)", alt ? alt : "", src);
		g_free(src);
		g_free(alt);
		return;
	}
	if (any_of(n, block)) {
		block_sep(out);
		render_children(n, out, c);
		block_sep(out);
		return;
	}
	/* inline: by its tag, or by its style (Google Docs, Word) */
	weight = style_value(n, "font-weight");
	slant = style_value(n, "font-style");
	line = style_value(n, "text-decoration");
	bold = (is(n, "b") || is(n, "strong") || (weight && (!strcmp(weight, "bold") || !strcmp(weight, "bolder")
		|| (atoi(weight) >= 600)))) && !(weight && (!strcmp(weight, "normal") || (atoi(weight) > 0 && atoi(weight) < 600)));
	italic = (is(n, "i") || is(n, "em") || is(n, "cite") || (slant && !strcmp(slant, "italic")))
		&& !(slant && !strcmp(slant, "normal"));
	strike = is(n, "s") || is(n, "strike") || is(n, "del") || (line && strstr(line, "line-through"));
	g_free(weight);
	g_free(slant);
	g_free(line);
	if (bold || italic || strike) {
		const gchar *mark = bold && italic ? "***" : bold ? "**" : italic ? "*" : "~~";
		wrap(n, out, c, mark);
		return;
	}
	render_children(n, out, c);
}

static void render_children(xmlNode *n, GString *out, Ctx c)
{
	for (xmlNode *ch = n->children; ch; ch = ch->next)
		render_node(ch, out, c);
}

gchar *html_to_markdown(const gchar *html)
{
	htmlDocPtr doc = htmlReadMemory(html, strlen(html), NULL, "UTF-8",
		HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_NONET);
	GString *out = g_string_new(NULL);
	Ctx c = { FALSE, FALSE };
	GRegex *blank = g_regex_new("\n{3,}", 0, 0, NULL);
	gchar *md;

	if (!doc) {
		g_regex_unref(blank);
		return g_strdup("");
	}
	render_children((xmlNode *)doc, out, c);
	xmlFreeDoc(doc);
	md = g_regex_replace_literal(blank, g_strstrip(out->str), -1, 0, "\n\n", 0, NULL); /* one blank line */
	g_string_free(out, TRUE);
	g_regex_unref(blank);
	return md;
}
