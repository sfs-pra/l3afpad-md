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

#ifndef _MDHTML_H
#define _MDHTML_H

void on_md_export_html(void);
void on_md_open_browser(void);
gint mdhtml_convert(const gchar *from, const gchar *to);
void mdhtml_open_uri(const gchar *uri);
gchar *mdhtml_slug(const gchar *heading, GHashTable *used);
gchar *mdhtml_heading_text(const gchar *markdown);

#endif /* _MDHTML_H */
