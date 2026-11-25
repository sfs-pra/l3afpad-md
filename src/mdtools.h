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

#ifndef _MDTOOLS_H
#define _MDTOOLS_H

void mdtools_set_filename(const gchar *filename);
gboolean mdtools_key_press(GtkWidget *view, GdkEventKey *event);
void on_md_bold(void);
void on_md_italic(void);
void on_md_strike(void);
void on_md_code(void);
void on_md_link(void);
void on_md_image(void);
void on_md_heading(GtkAction *action);
void on_md_bullet(void);
void on_md_numbered(void);
void on_md_task(void);
void on_md_quote(void);
void on_md_note(GtkAction *action);
void on_md_code_block(void);
void on_md_rule(void);
void on_md_toc(void);
void on_md_paste_markdown(void);
void on_md_toc_remove(void);
void on_md_table(void);
void on_md_align_table(void);
void on_md_table_add_row(void);
void on_md_table_add_column(void);
void on_md_table_delete_row(void);
void on_md_table_delete_column(void);
void on_md_table_column_left(void);
void on_md_table_column_right(void);
void on_md_goto_heading(void);
gboolean mdtools_drop_files(gchar **uris, gint x, gint y);
GtkWidget *mdtools_outline_create(void);
void on_md_outline(void);

#endif /* _MDTOOLS_H */
