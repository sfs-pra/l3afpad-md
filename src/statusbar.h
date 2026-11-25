/*
 *  L3afpad - GTK+ based simple text editor
 *  Copyright (C) 2026 sfslinux
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef _STATUSBAR_H
#define _STATUSBAR_H

GtkWidget *statusbar_create(void);
void statusbar_attach(GtkTextBuffer *buffer);
void statusbar_show(gboolean on);
void on_option_statusbar(void);

#endif /* _STATUSBAR_H */
