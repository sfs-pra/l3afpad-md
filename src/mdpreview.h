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

#ifndef _MDPREVIEW_H
#define _MDPREVIEW_H

GtkWidget *mdpreview_create(void);
void mdpreview_show(gboolean on);
void mdpreview_show_cursor(void);
void on_md_preview(void);
void mdpreview_set_mc_colors(gint scheme);
void mdpreview_apply_font(void);
void on_md_split(void);
void mdpreview_set_active(gboolean markdown);
gint mdpreview_get_split_position(void);
void mdpreview_set_split_position(gint permille);

#endif /* _MDPREVIEW_H */
