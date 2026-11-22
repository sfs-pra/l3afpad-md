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
 * The cursor's place in each file, kept in ~/.config/l3afpad/positions ("offset<TAB>path" lines,
 * the most recent first, at most POSITIONS_MAX), so a file opens where it was left.
 */

#include <stdlib.h>
#include <string.h>
#include "l3afpad.h"

#define POSITIONS_MAX 200

static gchar *positions_path(void)
{
	return g_build_filename(g_get_user_config_dir(), PACKAGE, "positions", NULL);
}

/* The file's lines, without the one for `path` (absolute). */
static GPtrArray *read_others(const gchar *path)
{
	GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
	gchar *file = positions_path(), *contents = NULL;

	if (g_file_get_contents(file, &contents, NULL, NULL)) {
		gchar **all = g_strsplit(contents, "\n", -1);
		for (gchar **l = all; *l; l++) {
			const gchar *tab = strchr(*l, '\t');
			if (tab && strcmp(tab + 1, path))
				g_ptr_array_add(lines, g_strdup(*l));
		}
		g_strfreev(all);
		g_free(contents);
	}
	g_free(file);
	return lines;
}

/* Remembers where the cursor is in the current file. */
void position_remember(void)
{
	GtkTextIter cursor;
	GPtrArray *lines;
	GString *out;
	gchar *path, *file, *dir;

	if (!pub->fi->filename)
		return;
	path = g_canonicalize_filename(pub->fi->filename, NULL);
	lines = read_others(path);
	gtk_text_buffer_get_iter_at_mark(pub->mw->buffer, &cursor, gtk_text_buffer_get_insert(pub->mw->buffer));
	out = g_string_new(NULL);
	g_string_append_printf(out, "%d\t%s\n", gtk_text_iter_get_offset(&cursor), path);
	for (guint i = 0; i < lines->len && i + 1 < POSITIONS_MAX; i++)
		g_string_append_printf(out, "%s\n", (gchar *)lines->pdata[i]);
	file = positions_path();
	dir = g_path_get_dirname(file);
	g_mkdir_with_parents(dir, 0700);
	g_file_set_contents(file, out->str, -1, NULL);
	g_free(dir);
	g_free(file);
	g_string_free(out, TRUE);
	g_ptr_array_unref(lines);
	g_free(path);
}

/* Puts the cursor where it was left in `filename`, if it is remembered; else at the start. */
void position_restore(const gchar *filename)
{
	gchar *path = g_canonicalize_filename(filename, NULL), *file = positions_path(), *contents = NULL;
	GtkTextIter iter;
	gint offset = 0;

	if (g_file_get_contents(file, &contents, NULL, NULL)) {
		gchar **all = g_strsplit(contents, "\n", -1);
		for (gchar **l = all; *l; l++) {
			const gchar *tab = strchr(*l, '\t');
			if (tab && !strcmp(tab + 1, path)) {
				offset = atoi(*l);
				break;
			}
		}
		g_strfreev(all);
		g_free(contents);
	}
	gtk_text_buffer_get_iter_at_offset(pub->mw->buffer, &iter, MAX(offset, 0)); /* past the end: the end */
	gtk_text_buffer_place_cursor(pub->mw->buffer, &iter);
	gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(pub->mw->view), gtk_text_buffer_get_insert(pub->mw->buffer),
		0, TRUE, 0, offset ? 0.3 : 0);
	g_free(file);
	g_free(path);
}
