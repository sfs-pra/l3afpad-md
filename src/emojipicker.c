/*
 *  emojipicker - an emoji chooser for GTK 3 that works with any emoji font
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <string.h>
#include "emojipicker.h"

#define MAX_RECENT 21
#define N_SECTIONS 10	/* recent + GTK's emoji groups 0..9 without 2 (skin tones) */

typedef struct {
	GtkWidget *heading, *flow;
	gboolean any;	/* something passed the search */
} Section;

typedef struct {
	GtkWidget *target, *popover, *search, *stack, *scrolled;
	Section sec[N_SECTIONS];
	EmojiPickedFunc func;
	gpointer data;
	GSettings *settings;	/* GTK's recent-emoji, shared with GTK's own chooser */
	gint max_width;
	gchar **terms;
} Picker;

/* GTK's emoji groups: section index 0 is recent */
static const struct { const gchar *title, *icon; } groups[N_SECTIONS] = {
	{ NULL, "emoji-recent-symbolic" },
	{ "Smileys & People", "emoji-people-symbolic" },
	{ "Body & Clothing", "emoji-body-symbolic" },
	{ "Animals & Nature", "emoji-nature-symbolic" },
	{ "Food & Drink", "emoji-food-symbolic" },
	{ "Travel & Places", "emoji-travel-symbolic" },
	{ "Activities", "emoji-activities-symbolic" },
	{ "Objects", "emoji-objects-symbolic" },
	{ "Symbols", "emoji-symbols-symbolic" },
	{ "Flags", "emoji-flags-symbolic" },
};

static gint section_of_group(guint group)
{
	return group < 2 ? group + 1 : group > 2 && group <= 9 ? group : -1;
}

/* the same lookup GTK does: the language's list from GTK's data, else English */
static GBytes *load_emoji_data(void)
{
	gchar *lang = g_strdup(pango_language_to_string(gtk_get_default_language()));
	gchar *path, *file;
	GBytes *bytes;
	const gchar * const *dir;

	lang[strcspn(lang, "-_")] = '\0';
	path = g_strdup_printf("/org/gtk/libgtk/emoji/%s.data", lang);
	file = g_strdup_printf("%s.gresource", lang);
	bytes = g_resources_lookup_data(path, 0, NULL);
	for (dir = g_get_system_data_dirs(); !bytes && *dir; dir++) {
		gchar *name = g_build_filename(*dir, "gtk-3.0", "emoji", file, NULL);
		GResource *res = g_resource_load(name, NULL);

		if (res) {
			bytes = g_resource_lookup_data(res, path, 0, NULL);
			g_resource_unref(res);
		}
		g_free(name);
	}
	g_free(file);
	g_free(path);
	g_free(lang);
	return bytes ? bytes : g_resources_lookup_data("/org/gtk/libgtk/emoji/en.data", 0, NULL);
}

/* codes of GTK's list; 0 stands for a skin tone, left out */
static gchar *emoji_text(GVariant *codes)
{
	GString *s = g_string_new(NULL);
	GVariantIter iter;
	guint32 code, n = 0;

	g_variant_iter_init(&iter, codes);
	while (g_variant_iter_next(&iter, "u", &code))
		if (code) {
			g_string_append_unichar(s, code);
			n++;
		}
	if (n == 1)
		g_string_append_unichar(s, 0xFE0F);	/* draw it as an emoji, not as text */
	return g_string_free(s, FALSE);
}

static GtkWidget *emoji_label(const gchar *text)
{
	GtkWidget *label = gtk_label_new(text);
	PangoAttrList *attrs = pango_attr_list_new();

	pango_attr_list_insert(attrs, pango_attr_scale_new(PANGO_SCALE_X_LARGE));
	gtk_label_set_attributes(GTK_LABEL(label), attrs);
	pango_attr_list_unref(attrs);
	return label;
}

/* The font can draw it: no missing glyphs, and not spread over several glyphs
 * (a sequence the font lacks). Measured by advance, not by ink as GTK does. */
static gint label_width(GtkWidget *label, gboolean *drawable)
{
	PangoLayout *layout = gtk_label_get_layout(GTK_LABEL(label));
	PangoRectangle rect;

	pango_layout_get_extents(layout, NULL, &rect);
	if (drawable)
		*drawable = pango_layout_get_unknown_glyphs_count(layout) == 0;
	return rect.width;
}

static void add_emoji(Picker *p, gint sec, GVariant *codes, const gchar *name, const gchar * const *keywords)
{
	gchar *text = emoji_text(codes);
	GtkWidget *label = emoji_label(text);
	GtkWidget *child;
	gboolean drawable;
	gchar *words;

	g_free(text);
	if (label_width(label, &drawable) >= 1.5 * p->max_width || !drawable) {
		gtk_widget_destroy(label);
		return;
	}
	gtk_widget_set_tooltip_text(label, name);
	child = gtk_flow_box_child_new();
	gtk_style_context_add_class(gtk_widget_get_style_context(child), "emoji");
	gtk_container_add(GTK_CONTAINER(child), label);
	g_object_set_data_full(G_OBJECT(child), "codes", g_variant_ref(codes), (GDestroyNotify)g_variant_unref);
	g_object_set_data_full(G_OBJECT(child), "name", g_strdup(name), g_free);
	words = keywords ? g_strjoinv(" ", (gchar **)keywords) : NULL;
	text = g_strconcat(name, " ", words, NULL);
	g_object_set_data_full(G_OBJECT(child), "tokens", g_str_tokenize_and_fold(text, NULL, NULL), (GDestroyNotify)g_strfreev);
	g_free(text);
	g_free(words);
	gtk_widget_show_all(child);
	gtk_container_add(GTK_CONTAINER(p->sec[sec].flow), child);
}

static void populate_recent(Picker *p)
{
	GList *old = gtk_container_get_children(GTK_CONTAINER(p->sec[0].flow)), *l;
	GVariant *list, *codes;
	GVariantIter iter;
	const gchar *name;
	guint32 modifier;

	for (l = old; l; l = l->next)
		gtk_widget_destroy(l->data);
	g_list_free(old);
	if (!p->settings)
		return;
	list = g_settings_get_value(p->settings, "recent-emoji");
	g_variant_iter_init(&iter, list);
	while (g_variant_iter_next(&iter, "((@au&s&s)u)", &codes, &name, NULL, &modifier)) {
		add_emoji(p, 0, codes, name, NULL);
		g_variant_unref(codes);
	}
	g_variant_unref(list);
}

static void add_recent(Picker *p, GVariant *codes, const gchar *name)
{
	GVariantBuilder b;
	GVariant *list, *item;
	GVariantIter iter;
	gint n = 1;

	if (!p->settings)
		return;
	g_variant_builder_init(&b, G_VARIANT_TYPE("a((auss)u)"));
	g_variant_builder_add(&b, "((@auss)u)", codes, name, "", 0);
	list = g_settings_get_value(p->settings, "recent-emoji");
	g_variant_iter_init(&iter, list);
	while ((item = g_variant_iter_next_value(&iter))) {
		GVariant *c;

		g_variant_get(item, "((@au&s&s)u)", &c, NULL, NULL, NULL);
		if (!g_variant_equal(c, codes) && n++ < MAX_RECENT)
			g_variant_builder_add_value(&b, item);
		g_variant_unref(c);
		g_variant_unref(item);
	}
	g_variant_unref(list);
	g_settings_set_value(p->settings, "recent-emoji", g_variant_builder_end(&b));
	populate_recent(p);
}

static void insert_text(GtkWidget *widget, const gchar *text)
{
	if (GTK_IS_TEXT_VIEW(widget)) {
		GtkTextView *view = GTK_TEXT_VIEW(widget);
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
		gboolean editable = gtk_text_view_get_editable(view);

		gtk_text_buffer_begin_user_action(buffer);
		gtk_text_buffer_delete_selection(buffer, TRUE, editable);
		gtk_text_buffer_insert_interactive_at_cursor(buffer, text, -1, editable);
		gtk_text_buffer_end_user_action(buffer);
		gtk_text_view_scroll_mark_onscreen(view, gtk_text_buffer_get_insert(buffer));
	} else if (GTK_IS_EDITABLE(widget)) {
		GtkEditable *e = GTK_EDITABLE(widget);
		gint pos;

		gtk_editable_delete_selection(e);
		pos = gtk_editable_get_position(e);
		gtk_editable_insert_text(e, text, -1, &pos);
		gtk_editable_set_position(e, pos);
	}
}

static void pick(Picker *p, GtkFlowBoxChild *child)
{
	gchar *text = g_strdup(gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(child)))));

	gtk_popover_popdown(GTK_POPOVER(p->popover));
	if (p->func)
		p->func(text, p->data);
	else
		insert_text(p->target, text);
	g_free(text);
	add_recent(p, g_object_get_data(G_OBJECT(child), "codes"), g_object_get_data(G_OBJECT(child), "name"));	/* last: it rebuilds the recent ones, child may be one */
}

static void on_child_activated(GtkFlowBox *flow, GtkFlowBoxChild *child, Picker *p)
{
	pick(p, child);
}

/* every search word starts some word of the name or the keywords */
static gboolean filter(GtkFlowBoxChild *child, gpointer data)
{
	Section *sec = data;
	Picker *p = g_object_get_data(G_OBJECT(sec->flow), "picker");
	gchar **tokens = g_object_get_data(G_OBJECT(child), "tokens");
	gchar **t, **w;

	for (t = p->terms; t && *t; t++) {
		for (w = tokens; *w && !g_str_has_prefix(*w, *t); w++);
		if (!*w)
			return FALSE;
	}
	sec->any = TRUE;
	return TRUE;
}

static void on_search_changed(GtkSearchEntry *entry, Picker *p)
{
	gboolean found = FALSE;
	gint i;

	g_strfreev(p->terms);
	p->terms = g_str_tokenize_and_fold(gtk_entry_get_text(GTK_ENTRY(entry)), NULL, NULL);
	for (i = 0; i < N_SECTIONS; i++) {
		Section *sec = &p->sec[i];

		sec->any = FALSE;
		gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(sec->flow));
		gtk_widget_set_visible(sec->flow, sec->any);
		if (sec->heading)
			gtk_widget_set_visible(sec->heading, sec->any);
		found |= sec->any;
	}
	gtk_stack_set_visible_child_name(GTK_STACK(p->stack), found ? "list" : "empty");
}

/* Enter in the search picks the first emoji shown */
static void on_search_activate(GtkEntry *entry, Picker *p)
{
	gint i;

	for (i = 0; i < N_SECTIONS; i++) {
		GList *children = gtk_container_get_children(GTK_CONTAINER(p->sec[i].flow)), *l;

		for (l = children; l && !gtk_widget_get_child_visible(l->data); l = l->next);
		if (l)
			pick(p, l->data);
		g_list_free(children);
		if (l)
			return;
	}
}

static void on_section_clicked(GtkButton *button, Picker *p)
{
	Section *sec = &p->sec[GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "section"))];
	GtkAllocation alloc = { 0 };

	if (sec->heading)
		gtk_widget_get_allocation(sec->heading, &alloc);
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled)), alloc.y);
}

static GtkWidget *empty_page(void)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	GtkWidget *label = gtk_label_new(g_dgettext("gtk30", "No Results Found"));
	PangoAttrList *attrs = pango_attr_list_new();

	pango_attr_list_insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
	gtk_label_set_attributes(GTK_LABEL(label), attrs);
	pango_attr_list_unref(attrs);
	gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
	gtk_box_pack_start(GTK_BOX(box), gtk_image_new_from_icon_name("edit-find-symbolic", GTK_ICON_SIZE_DIALOG), FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(g_dgettext("gtk30", "Try a different search")), FALSE, FALSE, 0);
	gtk_widget_set_sensitive(box, FALSE);
	return box;
}

/* the popover belongs to the target widget and goes away with it */
static void picker_free(Picker *p)
{
	g_clear_object(&p->settings);
	g_strfreev(p->terms);
	g_free(p);
}

static Picker *picker_new(GtkWidget *target)
{
	Picker *p = g_new0(Picker, 1);
	GtkWidget *vbox, *list, *bar, *smile;
	GSettingsSchema *schema = g_settings_schema_source_lookup(g_settings_schema_source_get_default(),
		"org.gtk.Settings.EmojiChooser", TRUE);
	GVariant *data, *codes, *keywords;
	GVariantIter iter;
	const gchar *name;
	guint group;
	gint i;

	p->target = target;
	if (schema) {
		p->settings = g_settings_new("org.gtk.Settings.EmojiChooser");
		g_settings_schema_unref(schema);
	}
	p->popover = gtk_popover_new(target);
	gtk_style_context_add_class(gtk_widget_get_style_context(p->popover), "emoji-picker");
	vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(p->popover), vbox);

	p->search = gtk_search_entry_new();
	g_object_set(p->search, "margin", 6, NULL);
	gtk_box_pack_start(GTK_BOX(vbox), p->search, FALSE, FALSE, 0);
	g_signal_connect(p->search, "search-changed", G_CALLBACK(on_search_changed), p);
	g_signal_connect(p->search, "activate", G_CALLBACK(on_search_activate), p);

	p->stack = gtk_stack_new();
	gtk_box_pack_start(GTK_BOX(vbox), p->stack, TRUE, TRUE, 0);
	p->scrolled = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(p->scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(p->scrolled), 250);
	gtk_stack_add_named(GTK_STACK(p->stack), p->scrolled, "list");
	gtk_stack_add_named(GTK_STACK(p->stack), empty_page(), "empty");
	list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(p->scrolled), list);

	bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_box_pack_end(GTK_BOX(vbox), bar, FALSE, FALSE, 0);

	for (i = 0; i < N_SECTIONS; i++) {
		Section *sec = &p->sec[i];
		GtkWidget *button = gtk_button_new_from_icon_name(groups[i].icon, GTK_ICON_SIZE_BUTTON);

		if (groups[i].title) {
			sec->heading = gtk_label_new(i == 7 ? g_dpgettext2("gtk30", "emoji category", groups[i].title)
				: g_dgettext("gtk30", groups[i].title));
			gtk_label_set_xalign(GTK_LABEL(sec->heading), 0);
			g_object_set(sec->heading, "margin-start", 8, "margin-top", 6, NULL);
			gtk_box_pack_start(GTK_BOX(list), sec->heading, FALSE, FALSE, 0);
		}
		sec->flow = gtk_flow_box_new();
		g_object_set_data(G_OBJECT(sec->flow), "picker", p);
		gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(sec->flow), TRUE);
		gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(sec->flow), GTK_SELECTION_NONE);
		gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(sec->flow), 7);
		gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(sec->flow), 7);
		gtk_flow_box_set_filter_func(GTK_FLOW_BOX(sec->flow), filter, sec, NULL);
		g_signal_connect(sec->flow, "child-activated", G_CALLBACK(on_child_activated), p);
		gtk_box_pack_start(GTK_BOX(list), sec->flow, FALSE, FALSE, 0);

		gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
		gtk_widget_set_focus_on_click(button, FALSE);	/* typing keeps going to the search */
		gtk_style_context_add_class(gtk_widget_get_style_context(button), "emoji-section");
		g_object_set_data(G_OBJECT(button), "section", GINT_TO_POINTER(i));
		g_signal_connect(button, "clicked", G_CALLBACK(on_section_clicked), p);
		gtk_box_pack_start(GTK_BOX(bar), button, TRUE, TRUE, 0);
	}
	gtk_widget_show_all(vbox);

	smile = g_object_ref_sink(emoji_label("\xf0\x9f\x99\x82\xef\xb8\x8f"));	/* 🙂 */
	p->max_width = label_width(smile, NULL);
	g_object_unref(smile);

	data = g_variant_ref_sink(g_variant_new_from_bytes(G_VARIANT_TYPE("a(ausasu)"), load_emoji_data(), TRUE));
	g_variant_iter_init(&iter, data);
	while (g_variant_iter_next(&iter, "(@au&s@asu)", &codes, &name, &keywords, &group)) {
		const gchar **words = g_variant_get_strv(keywords, NULL);

		if (section_of_group(group) > 0)
			add_emoji(p, section_of_group(group), codes, name, words);
		g_free(words);
		g_variant_unref(keywords);
		g_variant_unref(codes);
	}
	g_variant_unref(data);
	populate_recent(p);
	return p;
}

void emoji_picker_popup(GtkWidget *widget, EmojiPickedFunc func, gpointer data)
{
	Picker *p = g_object_get_data(G_OBJECT(widget), "emoji-picker");

	if (!p) {
		p = picker_new(widget);
		g_object_set_data_full(G_OBJECT(widget), "emoji-picker", p, (GDestroyNotify)picker_free);
	}
	p->func = func;
	p->data = data;
	if (GTK_IS_TEXT_VIEW(widget)) {
		GtkTextView *view = GTK_TEXT_VIEW(widget);
		GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
		GtkTextIter iter;
		GdkRectangle rect;

		gtk_text_buffer_get_iter_at_mark(buffer, &iter, gtk_text_buffer_get_insert(buffer));
		gtk_text_view_get_iter_location(view, &iter, &rect);
		gtk_text_view_buffer_to_window_coords(view, GTK_TEXT_WINDOW_WIDGET, rect.x, rect.y, &rect.x, &rect.y);
		gtk_popover_set_pointing_to(GTK_POPOVER(p->popover), &rect);
	}
	gtk_entry_set_text(GTK_ENTRY(p->search), "");
	on_search_changed(GTK_SEARCH_ENTRY(p->search), p);
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled)), 0);
	gtk_popover_popup(GTK_POPOVER(p->popover));
	gtk_widget_grab_focus(p->search);
}

static void popup_at(GtkWidget *widget)
{
	emoji_picker_popup(widget, NULL, NULL);
}

static void on_insert_emoji(GtkWidget *widget)
{
	g_signal_stop_emission_by_name(widget, "insert-emoji");
	popup_at(widget);
}

/* GTK's context menu item calls its chooser directly, not through the signal */
static void on_populate_popup(GtkWidget *widget, GtkWidget *menu)
{
	const gchar *label = g_dgettext("gtk30", "Insert _Emoji");
	GList *items, *l;

	if (!GTK_IS_MENU(menu))
		return;
	items = gtk_container_get_children(GTK_CONTAINER(menu));
	for (l = items; l; l = l->next)
		if (GTK_IS_MENU_ITEM(l->data) && !g_strcmp0(gtk_menu_item_get_label(l->data), label)) {
			g_signal_handlers_disconnect_matched(l->data, G_SIGNAL_MATCH_DATA, 0, 0, NULL, NULL, widget);
			g_signal_connect_swapped(l->data, "activate", G_CALLBACK(popup_at), widget);
		}
	g_list_free(items);
}

void emoji_picker_attach(GtkWidget *widget)
{
	g_signal_connect(widget, "insert-emoji", G_CALLBACK(on_insert_emoji), NULL);
	g_signal_connect(widget, "populate-popup", G_CALLBACK(on_populate_popup), NULL);
}
