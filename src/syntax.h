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

#ifndef _SYNTAX_H
#define _SYNTAX_H

void syntax_init(GtkWidget *view);
#include "highlight/highlight.h"

void syntax_set_filename(const gchar *filename);
void syntax_set_language(hl_lang l);
hl_lang syntax_get_language(void);
void syntax_set_enabled(gboolean on);
/* Options -> Midnight Commander Colors */
enum { MC_COLORS_OFF, MC_COLORS_DEFAULT, MC_COLORS_DARKFAR };
void syntax_set_mc_colors(gint scheme);
const gchar *syntax_mc_css(gint scheme);
const gchar *syntax_code_color(gint kind);

#endif /* _SYNTAX_H */
