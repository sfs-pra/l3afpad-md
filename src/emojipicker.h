/*
 *  emojipicker - an emoji chooser for GTK 3 that works with any emoji font
 *
 *  GTK 3's own chooser hides every emoji whose drawn (ink) size is zero, which is
 *  what fonts like Twemoji Mozilla report, so with them it stays empty. This one
 *  only leaves out what the font cannot draw. It uses GTK's emoji list and GTK's
 *  translations, keeps the recently used ones in GTK's own setting, and needs
 *  nothing else: copy emojipicker.c and emojipicker.h into another program.
 *
 *  The hand by the search sets the skin tone of all emoji that have tones; a right
 *  click (or the Menu key, or a long press) on one shows its tones. Ctrl+wheel, Ctrl+plus/minus/0 and the buttons by the search zoom;
 *  size and tone are kept in ~/.config/emojipicker.conf for every program using this.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef _EMOJIPICKER_H
#define _EMOJIPICKER_H

#include <gtk/gtk.h>

typedef void (*EmojiPickedFunc)(const gchar *emoji, gpointer data);

/* Pops the chooser up at widget, at the cursor of a GtkTextView. The emoji is passed
 * to func, or with func NULL typed into the GtkTextView or GtkEntry (GtkEditable). */
void emoji_picker_popup(GtkWidget *widget, EmojiPickedFunc func, gpointer data);

/* Makes a GtkTextView or GtkEntry use this chooser instead of GTK's own for its
 * Ctrl+. and Ctrl+; keys, the "insert-emoji" signal and the context menu item. */
void emoji_picker_attach(GtkWidget *widget);

/* The chooser in a window of its own (not shown yet), for a program that is only
 * that; each emoji picked is passed to func. */
GtkWidget *emoji_picker_window_new(EmojiPickedFunc func, gpointer data);

#endif /* _EMOJIPICKER_H */
