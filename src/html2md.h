/*
 *  L3afpad - GTK+ based simple text editor
 *  Copyright (C) 2026 sfslinux
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef _HTML2MD_H
#define _HTML2MD_H

/* HTML (UTF-8) as Markdown; free with g_free(). */
gchar *html_to_markdown(const gchar *html);

#endif /* _HTML2MD_H */
