/*
 *  emojipicker - an emoji chooser for GTK 3 that works with any emoji font
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <string.h>
#include <fontconfig/fontconfig.h>
#include "emojipicker.h"
#include "emojisymbols.h"

#define MAX_RECENT 21
#define N_SECTIONS 10	/* recent + GTK's emoji groups 0..9 without 2 (skin tones) */
#define N_ALL (N_SECTIONS + G_N_ELEMENTS(symbol_groups))	/* then the symbols */
#define ZOOM_MIN 0.75
#define ZOOM_MAX 3.0
#define ZOOM_STEP 0.25

typedef struct {
	GtkWidget *heading, *flow;
	gboolean any;	/* something passed the search */
} Section;

typedef struct {
	GtkWidget *target, *popover;	/* in a program's widget, or else in a window of its own */
	GtkWidget *search, *stack, *scrolled;
	GtkWidget *tones;		/* the skin tones of an emoji, while shown */
	GtkWidget *hover;		/* the emoji under the pointer */
	Section sec[N_ALL];
	EmojiPickedFunc func;
	gpointer data;
	GSettings *settings;	/* GTK's recent-emoji, shared with GTK's own chooser */
	gint max_width;
	gdouble zoom;
	gunichar tone;		/* skin tone for all, 0 or U+1F3FB..U+1F3FF */
	GtkWidget *tone_button;
	GtkWidget *keep;		/* the pin, in a popover: it stays open to put in several */
	gchar **terms;
	GHashTable *english;	/* emoji -> English name and keywords, if the list is in another language */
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

/* symbol names and headings: Russian, else English */
static gboolean russian(void)
{
	return g_str_has_prefix(pango_language_to_string(gtk_get_default_language()), "ru");
}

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

/* ---- zoom and skin tone, kept in ~/.config/emojipicker.conf ------------------------------ */

static gchar *conf_file(void)
{
	return g_build_filename(g_get_user_config_dir(), "emojipicker.conf", NULL);
}

static void conf_load(gdouble *zoom, gunichar *tone)
{
	GKeyFile *kf = g_key_file_new();
	gchar *path = conf_file();

	*zoom = 1.0;
	*tone = 0;
	if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
		*zoom = g_key_file_get_double(kf, "emojipicker", "zoom", NULL);
		*tone = g_key_file_get_integer(kf, "emojipicker", "tone", NULL);
	}
	if (*zoom < ZOOM_MIN || *zoom > ZOOM_MAX)
		*zoom = 1.0;
	if (*tone < 0x1F3FB || *tone > 0x1F3FF)
		*tone = 0;
	g_key_file_free(kf);
	g_free(path);
}

static void conf_save(gdouble zoom, gunichar tone)
{
	GKeyFile *kf = g_key_file_new();
	gchar *path = conf_file();

	g_mkdir_with_parents(g_get_user_config_dir(), 0700);
	g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
	g_key_file_set_double(kf, "emojipicker", "zoom", zoom);
	g_key_file_set_integer(kf, "emojipicker", "tone", tone);
	g_key_file_save_to_file(kf, path, NULL);
	g_key_file_free(kf);
	g_free(path);
}

/* The pin of the popover (a program with its own window has its own). */
static gboolean keep_load(void)
{
	GKeyFile *kf = g_key_file_new();
	gchar *path = conf_file();
	gboolean on = g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)
		&& g_key_file_get_boolean(kf, "emojipicker", "keep-open", NULL);

	g_key_file_free(kf);
	g_free(path);
	return on;
}

static void on_keep_toggled(GtkToggleButton *button)
{
	GKeyFile *kf = g_key_file_new();
	gchar *path = conf_file();

	g_mkdir_with_parents(g_get_user_config_dir(), 0700);
	g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
	g_key_file_set_boolean(kf, "emojipicker", "keep-open", gtk_toggle_button_get_active(button));
	g_key_file_save_to_file(kf, path, NULL);
	g_key_file_free(kf);
	g_free(path);
}

static void label_set_zoom(GtkWidget *label, gdouble zoom)
{
	PangoAttrList *attrs = pango_attr_list_new();

	pango_attr_list_insert(attrs, pango_attr_scale_new(PANGO_SCALE_X_LARGE * zoom));
	gtk_label_set_attributes(GTK_LABEL(label), attrs);
	pango_attr_list_unref(attrs);
}

/* ---- one emoji -------------------------------------------------------------------------- */

/* codes of GTK's list; 0 stands for a skin tone: `modifier`, or left out. A symbol (not an
 * emoji) is left as text: no U+FE0F, which would make ↔ or ™ a colored emoji. */
static gchar *emoji_text(GVariant *codes, gunichar modifier, gboolean symbol)
{
	GString *s = g_string_new(NULL);
	GVariantIter iter;
	guint32 code, n = 0;

	g_variant_iter_init(&iter, codes);
	while (g_variant_iter_next(&iter, "u", &code))
		if (code || modifier) {
			g_string_append_unichar(s, code ? code : modifier);
			n++;
		}
	if (n == 1 && !symbol)
		g_string_append_unichar(s, 0xFE0F);	/* draw it as an emoji, not as text */
	return g_string_free(s, FALSE);
}

static gboolean has_tones(GVariant *codes)
{
	GVariantIter iter;
	guint32 code;

	g_variant_iter_init(&iter, codes);
	while (g_variant_iter_next(&iter, "u", &code))
		if (!code)
			return TRUE;
	return FALSE;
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

static void show_tones(Picker *p, GtkWidget *child);

/* "Also in", "and N more": the desktop's language among a few, else English. */
static const gchar *also_text(gint which)
{
	static const gchar *texts[][3] = {
		{ "ru", "Есть также в:", "и ещё %d" },
		{ "uk", "Є також у:", "і ще %d" },
		{ "be", "Ёсць таксама ў:", "і яшчэ %d" },
		{ "", "Also in:", "and %d more" },
	};
	const gchar *lang = pango_language_to_string(gtk_get_default_language());
	guint i;

	for (i = 0; !g_str_has_prefix(lang, texts[i][0]); i++);
	return texts[i][which + 1];
}

#define ALSO_MAX 5

static gint compare_names(gconstpointer a, gconstpointer b)
{
	return g_utf8_collate(*(const gchar **)a, *(const gchar **)b);
}

/* Other installed font families that have every character of `text` (but joiners and
 * variation selectors), not those in `used`; NULL if none. Asked of fontconfig. */
static gchar *other_fonts(const gchar *text, const gchar *used)
{
	FcCharSet *chars = FcCharSetCreate();
	FcPattern *pattern = FcPatternCreate();
	FcObjectSet *os = FcObjectSetBuild(FC_FAMILY, NULL);
	FcFontSet *set;
	GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
	gchar **drawing = g_strsplit(used, ", ", -1);
	GString *s = NULL;
	const gchar *c;
	gint i;

	for (c = text; *c; c = g_utf8_next_char(c)) {
		gunichar u = g_utf8_get_char(c);

		if (u != 0x200D && u != 0xFE0E && u != 0xFE0F)
			FcCharSetAddChar(chars, u);
	}
	FcPatternAddCharSet(pattern, FC_CHARSET, chars);
	set = FcFontList(NULL, pattern, os);
	for (i = 0; set && i < set->nfont; i++) {
		FcChar8 *family;
		guint j;

		if (FcPatternGetString(set->fonts[i], FC_FAMILY, 0, &family) != FcResultMatch
		    || g_strv_contains((const gchar * const *)drawing, (const gchar *)family))
			continue;
		for (j = 0; j < names->len && strcmp(names->pdata[j], (const gchar *)family); j++);
		if (j == names->len)
			g_ptr_array_add(names, g_strdup((const gchar *)family));
	}
	g_ptr_array_sort(names, compare_names);
	for (i = 0; i < (gint)names->len && i < ALSO_MAX; i++) {
		s = s ? s : g_string_new(NULL);
		g_string_append_printf(s, "%s%s", i ? ", " : "", (gchar *)names->pdata[i]);
	}
	if (names->len > ALSO_MAX) {
		g_string_append_c(s, ' ');
		g_string_append_printf(s, also_text(1), names->len - ALSO_MAX);
	}
	if (set)
		FcFontSetDestroy(set);
	FcObjectSetDestroy(os);
	FcPatternDestroy(pattern);
	FcCharSetDestroy(chars);
	g_ptr_array_free(names, TRUE);
	g_strfreev(drawing);
	return s ? g_string_free(s, FALSE) : NULL;
}

/* Built on the first hover only: asking fontconfig for all 2000 would slow the opening. */
static gboolean on_query_tooltip(GtkWidget *label, gint x, gint y, gboolean keyboard, GtkTooltip *tooltip)
{
	gchar *markup = g_object_get_data(G_OBJECT(label), "tip");

	if (!markup) {
		const gchar *name = g_object_get_data(G_OBJECT(label), "tip-name");
		const gchar *font = g_object_get_data(G_OBJECT(label), "tip-font");
		gchar *also = other_fonts(gtk_label_get_text(GTK_LABEL(label)), font);

		markup = also ? g_markup_printf_escaped("%s\n<small>%s\n%s %s</small>", name, font, also_text(0), also)
			: g_markup_printf_escaped("%s\n<small>%s</small>", name, font);
		g_object_set_data_full(G_OBJECT(label), "tip", markup, g_free);
		g_free(also);
	}
	gtk_tooltip_set_markup(tooltip, markup);
	return TRUE;
}

/* The fonts that draw the label: one, or several for a sequence a font lacks. */
static gchar *label_fonts(GtkWidget *label)
{
	PangoLayoutIter *iter = pango_layout_get_iter(gtk_label_get_layout(GTK_LABEL(label)));
	GString *s = g_string_new(NULL);

	do {
		PangoLayoutRun *run = pango_layout_iter_get_run_readonly(iter);
		PangoFontDescription *desc;
		const gchar *family;

		if (!run)
			continue;
		desc = pango_font_describe(run->item->analysis.font);
		family = pango_font_description_get_family(desc);
		if (family && !strstr(s->str, family))
			g_string_append_printf(s, "%s%s", s->len ? ", " : "", family);
		pango_font_description_free(desc);
	} while (pango_layout_iter_next_run(iter));
	pango_layout_iter_free(iter);
	return g_string_free(s, FALSE);
}

static gboolean on_child_popup_menu(GtkWidget *child, Picker *p)
{
	show_tones(p, child);
	return TRUE;
}

/* A box child for the emoji, NULL if the font cannot draw it (measured at zoom 1). */
static GtkWidget *emoji_child(Picker *p, GVariant *codes, gunichar modifier, gboolean symbol,
	const gchar *name, const gchar * const *keywords)
{
	gchar *text = emoji_text(codes, modifier, symbol);
	GtkWidget *label = g_object_ref_sink(gtk_label_new(text));
	GtkWidget *child;
	gboolean drawable;
	gchar *words, *fonts;	/* fonts: kept by the label */

	g_free(text);
	label_set_zoom(label, 1.0);
	if (label_width(label, &drawable) >= 1.5 * p->max_width || !drawable) {
		g_object_unref(label);
		return NULL;
	}
	/* the tooltip: the name, the font that draws it, and other fonts that have it (on hover) */
	fonts = label_fonts(label);
	g_object_set_data_full(G_OBJECT(label), "tip-name", g_strdup(name), g_free);
	g_object_set_data_full(G_OBJECT(label), "tip-font", fonts, g_free);
	gtk_widget_set_has_tooltip(label, TRUE);
	g_signal_connect(label, "query-tooltip", G_CALLBACK(on_query_tooltip), NULL);
	label_set_zoom(label, p->zoom);
	child = gtk_flow_box_child_new();
	gtk_style_context_add_class(gtk_widget_get_style_context(child), "emoji");
	gtk_container_add(GTK_CONTAINER(child), label);
	g_object_unref(label);
	g_object_set_data_full(G_OBJECT(child), "codes", g_variant_ref(codes), (GDestroyNotify)g_variant_unref);
	g_object_set_data(G_OBJECT(child), "modifier", GUINT_TO_POINTER(modifier));
	g_object_set_data(G_OBJECT(child), "symbol", GINT_TO_POINTER(symbol));
	g_object_set_data_full(G_OBJECT(child), "name", g_strdup(name), g_free);
	words = keywords ? g_strjoinv(" ", (gchar **)keywords) : NULL;
	if (p->english) { /* found by its English words too */
		gchar *plain = emoji_text(codes, 0, FALSE);
		const gchar *en = g_hash_table_lookup(p->english, plain);

		text = g_strconcat(name, " ", words ? words : "", " ", en ? en : "", NULL);
		g_free(plain);
	} else
		text = g_strconcat(name, " ", words ? words : "", NULL);
	g_object_set_data_full(G_OBJECT(child), "tokens", g_str_tokenize_and_fold(text, NULL, NULL), (GDestroyNotify)g_strfreev);
	g_free(text);
	g_free(words);
	if (has_tones(codes)) /* the Menu key */
		g_signal_connect(child, "popup-menu", G_CALLBACK(on_child_popup_menu), p);
	gtk_widget_show_all(child);
	return child;
}

static void add_emoji(Picker *p, gint sec, GVariant *codes, gunichar modifier, gboolean symbol,
	const gchar *name, const gchar * const *keywords)
{
	GtkWidget *child = emoji_child(p, codes, modifier, symbol, name, keywords);

	if (!child && modifier) /* the font has it, but not in that tone */
		child = emoji_child(p, codes, 0, symbol, name, keywords);
	if (child)
		gtk_container_add(GTK_CONTAINER(p->sec[sec].flow), child);
}

/* ---- recently used, in GTK's setting --------------------------------------------------- */

static void populate_recent(Picker *p)
{
	GList *old = gtk_container_get_children(GTK_CONTAINER(p->sec[0].flow)), *l;
	GVariant *list, *codes;
	GVariantIter iter;
	const gchar *name, *kind;
	guint32 modifier;

	for (l = old; l; l = l->next)
		gtk_widget_destroy(l->data);
	g_list_free(old);
	if (!p->settings)
		return;
	list = g_settings_get_value(p->settings, "recent-emoji");
	g_variant_iter_init(&iter, list);
	while (g_variant_iter_next(&iter, "((@au&s&s)u)", &codes, &name, &kind, &modifier)) {
		add_emoji(p, 0, codes, modifier, !strcmp(kind, "symbol"), name, NULL);
		g_variant_unref(codes);
	}
	g_variant_unref(list);
}

/* a symbol is marked by "symbol" in the field GTK keeps for a short name and leaves empty */
static void add_recent(Picker *p, GVariant *codes, gunichar modifier, gboolean symbol, const gchar *name)
{
	GVariantBuilder b;
	GVariant *list, *item;
	GVariantIter iter;
	gint n = 1;

	if (!p->settings)
		return;
	g_variant_builder_init(&b, G_VARIANT_TYPE("a((auss)u)"));
	g_variant_builder_add(&b, "((@auss)u)", codes, name, symbol ? "symbol" : "", modifier);
	list = g_settings_get_value(p->settings, "recent-emoji");
	g_variant_iter_init(&iter, list);
	while ((item = g_variant_iter_next_value(&iter))) {
		GVariant *c;
		guint32 m;

		g_variant_get(item, "((@au&s&s)u)", &c, NULL, NULL, &m);
		if (!(g_variant_equal(c, codes) && m == modifier) && n++ < MAX_RECENT)
			g_variant_builder_add_value(&b, item);
		g_variant_unref(c);
		g_variant_unref(item);
	}
	g_variant_unref(list);
	g_settings_set_value(p->settings, "recent-emoji", g_variant_builder_end(&b));
	populate_recent(p);
}

/* ---- picking ---------------------------------------------------------------------------- */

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

typedef struct {
	Picker *p;
	GVariant *codes;
	gunichar modifier;
	gboolean symbol;
	gchar *name;
} Recent;

static gboolean add_recent_later(gpointer data)
{
	Recent *r = data;

	add_recent(r->p, r->codes, r->modifier, r->symbol, r->name);
	g_variant_unref(r->codes);
	g_free(r->name);
	g_free(r);
	return G_SOURCE_REMOVE;
}

/* The popover at the text view's cursor: under its line, or over it in the lower half of the
 * view, not beside it over the text being typed. */
static void point_at_cursor(Picker *p)
{
	GtkTextView *view = GTK_TEXT_VIEW(p->target);
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
	GtkTextIter iter;
	GdkRectangle rect;

	gtk_text_buffer_get_iter_at_mark(buffer, &iter, gtk_text_buffer_get_insert(buffer));
	gtk_text_view_get_iter_location(view, &iter, &rect);
	gtk_text_view_buffer_to_window_coords(view, GTK_TEXT_WINDOW_WIDGET, rect.x, rect.y, &rect.x, &rect.y);
	gtk_popover_set_pointing_to(GTK_POPOVER(p->popover), &rect);
	gtk_popover_set_position(GTK_POPOVER(p->popover), rect.y + rect.height / 2 < gtk_widget_get_allocated_height(p->target) / 2
		? GTK_POS_BOTTOM : GTK_POS_TOP);
}

static void pick(Picker *p, GtkFlowBoxChild *child)
{
	gchar *text = g_strdup(gtk_label_get_text(GTK_LABEL(gtk_bin_get_child(GTK_BIN(child)))));
	Recent *r = g_new(Recent, 1);

	r->p = p;
	r->codes = g_variant_ref(g_object_get_data(G_OBJECT(child), "codes"));
	r->modifier = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(child), "modifier"));
	r->symbol = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(child), "symbol"));
	r->name = g_strdup(g_object_get_data(G_OBJECT(child), "name"));
	if (p->tones)
		gtk_popover_popdown(GTK_POPOVER(p->tones));
	if (p->popover && !(p->keep && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(p->keep))))
		gtk_popover_popdown(GTK_POPOVER(p->popover));
	if (p->func)
		p->func(text, p->data);
	else
		insert_text(p->target, text);
	if (p->popover && gtk_widget_get_visible(p->popover) && GTK_IS_TEXT_VIEW(p->target))
		point_at_cursor(p); /* kept open: it follows the cursor along the line */
	g_free(text);
	/* later: rebuilding the recent ones may take the child away while its box is still busy
	 * with the click. NOTE: the picker lives as long as its widget, so it is still there */
	g_idle_add(add_recent_later, r);
}

static void on_child_activated(GtkFlowBox *flow, GtkFlowBoxChild *child, Picker *p)
{
	pick(p, child);
}

/* ---- skin tones ------------------------------------------------------------------------- */

static gboolean destroy_later(gpointer widget)
{
	gtk_widget_destroy(widget);
	g_object_unref(widget);
	return G_SOURCE_REMOVE;
}

/* closed by a pick in it too: its box is still busy with the click, so destroyed later */
static void on_tones_closed(GtkWidget *popover)
{
	g_idle_add(destroy_later, g_object_ref(popover));
}

/* The emoji without and with the five skin tones, at the one clicked. */
static void show_tones(Picker *p, GtkWidget *child)
{
	GVariant *codes;
	GtkWidget *flow;
	gunichar m;

	if (!child || !(codes = g_object_get_data(G_OBJECT(child), "codes")) || !has_tones(codes))
		return;
	if (p->tones)
		gtk_widget_destroy(p->tones);
	p->tones = gtk_popover_new(child);
	gtk_style_context_add_class(gtk_widget_get_style_context(p->tones), "emoji-picker"); /* the theme's emoji size */
	g_signal_connect(p->tones, "destroy", G_CALLBACK(gtk_widget_destroyed), &p->tones);
	g_signal_connect(p->tones, "closed", G_CALLBACK(on_tones_closed), NULL);
	flow = gtk_flow_box_new();
	gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
	gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 6);
	gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 6);
	gtk_container_set_border_width(GTK_CONTAINER(flow), 4);
	gtk_container_add(GTK_CONTAINER(p->tones), flow);
	for (m = 0; m <= 5; m++) { /* none, then U+1F3FB..U+1F3FF */
		GtkWidget *tone = emoji_child(p, codes, m ? 0x1F3FA + m : 0, FALSE, g_object_get_data(G_OBJECT(child), "name"), NULL);

		if (tone)
			gtk_container_add(GTK_CONTAINER(flow), tone);
	}
	g_signal_connect(flow, "child-activated", G_CALLBACK(on_child_activated), p);
	gtk_widget_show_all(flow);
	gtk_popover_popup(GTK_POPOVER(p->tones));
}

static void on_flow_pressed(GtkGesture *gesture, gint n_press, gdouble x, gdouble y, Picker *p)
{
	GtkWidget *flow = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));

	show_tones(p, GTK_WIDGET(gtk_flow_box_get_child_at_pos(GTK_FLOW_BOX(flow), x, y)));
}

static void on_flow_long_pressed(GtkGesture *gesture, gdouble x, gdouble y, Picker *p)
{
	on_flow_pressed(gesture, 1, x, y, p);
}

/* ✋ in a skin tone */
static gchar *hand(gunichar tone)
{
	GString *s = g_string_new("\xe2\x9c\x8b");

	g_string_append_unichar(s, tone ? tone : 0xFE0F);
	return g_string_free(s, FALSE);
}

/* The tone button's tooltip; it says right click too, as nothing else shows that. The module has
 * no translations of its own and GTK 3 has none for this: the few languages here, else English. */
static const gchar *tone_tooltip(void)
{
	const gchar *lang = pango_language_to_string(gtk_get_default_language());

	if (g_str_has_prefix(lang, "ru"))
		return "Оттенок кожи для всех эмодзи. Для одного эмодзи: правая кнопка на нём";
	if (g_str_has_prefix(lang, "uk"))
		return "Відтінок шкіри для всіх емодзі. Для одного емодзі: права кнопка на ньому";
	if (g_str_has_prefix(lang, "be"))
		return "Адценне скуры для ўсіх эмодзі. Для аднаго эмодзі: правая кнопка на ім";
	return "Skin tone for all emoji. For one emoji: right click on it";
}

static const gchar *keep_tooltip(void)
{
	const gchar *lang = pango_language_to_string(gtk_get_default_language());

	if (g_str_has_prefix(lang, "ru"))
		return "Не закрывать: вставить несколько эмодзи подряд";
	if (g_str_has_prefix(lang, "uk"))
		return "Не закривати: вставити кілька емодзі поспіль";
	if (g_str_has_prefix(lang, "be"))
		return "Не закрываць: уставіць некалькі эмодзі запар";
	return "Keep it open: put in several emoji";
}

/* The tone of every emoji that has tones, but the recent ones, which keep theirs. */
static void set_tone(Picker *p, gunichar tone)
{
	gchar *text;
	gint i;

	p->tone = tone;
	for (i = 1; i < N_SECTIONS; i++) { /* the emoji ones */
		GList *children = gtk_container_get_children(GTK_CONTAINER(p->sec[i].flow)), *l;

		for (l = children; l; l = l->next) {
			GVariant *codes = g_object_get_data(G_OBJECT(l->data), "codes");
			GtkWidget *label = gtk_bin_get_child(GTK_BIN(l->data));

			if (!has_tones(codes))
				continue;
			text = emoji_text(codes, tone, FALSE);
			gtk_label_set_text(GTK_LABEL(label), text);
			g_object_set_data_full(G_OBJECT(label), "tip-font", label_fonts(label), g_free); /* the tone's */
			g_object_set_data(G_OBJECT(label), "tip", NULL);
			g_object_set_data(G_OBJECT(l->data), "modifier", GUINT_TO_POINTER(tone));
			g_free(text);
		}
		g_list_free(children);
	}
	conf_save(p->zoom, tone);
}

static void on_tone_clicked(GtkButton *button, Picker *p)
{
	gtk_popover_popdown(GTK_POPOVER(gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_POPOVER)));
	set_tone(p, GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "tone")));
}

/* A monochrome theme icon (or GTK's own), the first of `icons` there is; else `text`. */
static GtkWidget *icon_or_text(const gchar * const *icons, const gchar *text)
{
	for (; *icons; icons++)
		if (gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), *icons))
			return gtk_image_new_from_icon_name(*icons, GTK_ICON_SIZE_BUTTON);
	return gtk_label_new(text);
}

/* A button with a hand (GTK's own icon); it opens the six tones to choose from. */
static GtkWidget *tone_button(Picker *p)
{
	GtkWidget *button = gtk_menu_button_new(), *popover = gtk_popover_new(button);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gunichar m;

	gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
	gtk_widget_set_focus_on_click(button, FALSE);
	gtk_widget_set_tooltip_text(button, tone_tooltip());
	gtk_container_remove(GTK_CONTAINER(button), gtk_bin_get_child(GTK_BIN(button))); /* the arrow */
	gtk_container_add(GTK_CONTAINER(button), icon_or_text((const gchar *[]){ "emoji-body-symbolic", NULL },
		"\xe2\x9c\x8b")); /* ✋ */
	gtk_menu_button_set_popover(GTK_MENU_BUTTON(button), popover);
	gtk_container_add(GTK_CONTAINER(popover), box);
	for (m = 0; m <= 5; m++) {
		gunichar tone = m ? 0x1F3FA + m : 0;
		gchar *text = hand(tone);
		GtkWidget *b = gtk_button_new_with_label(text);

		g_free(text);
		label_set_zoom(gtk_bin_get_child(GTK_BIN(b)), 1.0);
		gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
		g_object_set_data(G_OBJECT(b), "tone", GUINT_TO_POINTER(tone));
		g_signal_connect(b, "clicked", G_CALLBACK(on_tone_clicked), p);
		gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
	}
	gtk_widget_show_all(box);
	return button;
}

/* ---- zoom ------------------------------------------------------------------------------- */

static void set_zoom(Picker *p, gdouble zoom)
{
	gint i;

	zoom = CLAMP(zoom, ZOOM_MIN, ZOOM_MAX);
	if (zoom == p->zoom)
		return;
	p->zoom = zoom;
	for (i = 0; i < N_ALL; i++) {
		GList *children = gtk_container_get_children(GTK_CONTAINER(p->sec[i].flow)), *l;

		for (l = children; l; l = l->next)
			label_set_zoom(gtk_bin_get_child(GTK_BIN(l->data)), zoom);
		g_list_free(children);
	}
	conf_save(zoom, p->tone);
}

static void on_zoom_clicked(GtkButton *button, Picker *p)
{
	set_zoom(p, p->zoom + GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "step")) * ZOOM_STEP);
}

/* Ctrl+wheel */
static gboolean on_scroll(GtkWidget *widget, GdkEventScroll *event, Picker *p)
{
	gdouble dx, dy;

	if (!(event->state & GDK_CONTROL_MASK))
		return FALSE;
	if (event->direction == GDK_SCROLL_UP)
		set_zoom(p, p->zoom + ZOOM_STEP);
	else if (event->direction == GDK_SCROLL_DOWN)
		set_zoom(p, p->zoom - ZOOM_STEP);
	else if (gdk_event_get_scroll_deltas((GdkEvent *)event, &dx, &dy) && dy != 0)
		set_zoom(p, p->zoom + (dy < 0 ? ZOOM_STEP : -ZOOM_STEP));
	return TRUE;
}

/* ---- the pointer ------------------------------------------------------------------------- */

/* The emoji under the pointer is marked hovered (for the CSS): flow box children are not, by
 * themselves. As GTK's own chooser does it. */
static gboolean on_flow_motion(GtkWidget *flow, GdkEventMotion *event, Picker *p)
{
	GtkWidget *child = GTK_WIDGET(gtk_flow_box_get_child_at_pos(GTK_FLOW_BOX(flow), event->x, event->y));

	if (child != p->hover) {
		if (p->hover)
			gtk_widget_unset_state_flags(p->hover, GTK_STATE_FLAG_PRELIGHT);
		if (child)
			gtk_widget_set_state_flags(child, GTK_STATE_FLAG_PRELIGHT, FALSE);
		g_set_weak_pointer(&p->hover, child); /* recent ones are rebuilt, tones go away */
	}
	return FALSE;
}

static gboolean on_flow_leave(GtkWidget *flow, GdkEventCrossing *event, Picker *p)
{
	if (p->hover && event->detail != GDK_NOTIFY_INFERIOR) {
		gtk_widget_unset_state_flags(p->hover, GTK_STATE_FLAG_PRELIGHT);
		g_clear_weak_pointer(&p->hover);
	}
	return FALSE;
}

/* ---- keyboard ---------------------------------------------------------------------------- */

/* The first (or last) emoji shown in section i, NULL if it shows none. */
static GtkWidget *edge_child(Picker *p, gint i, gboolean last)
{
	GList *children, *l;
	GtkWidget *found = NULL;

	if (!gtk_widget_get_visible(p->sec[i].flow))
		return NULL;
	children = gtk_container_get_children(GTK_CONTAINER(p->sec[i].flow));
	for (l = children; l; l = l->next)
		if (gtk_widget_get_child_visible(l->data)) {
			found = l->data;
			if (!last)
				break;
		}
	g_list_free(children);
	return found;
}

/* From section i on (step 1 or -1), focus the first emoji shown (the last going up). */
static gboolean focus_section(Picker *p, gint i, gint step)
{
	for (; i >= 0 && i < (gint)N_ALL; i += step) {
		GtkWidget *child = edge_child(p, i, step < 0);

		if (child) {
			gtk_widget_grab_focus(child);
			return TRUE;
		}
	}
	return FALSE;
}

/* Up or down off the edge of a section's grid: on to the next one, or back to the search. */
static gboolean on_keynav_failed(GtkWidget *flow, GtkDirectionType direction, Picker *p)
{
	gint i;

	for (i = 0; p->sec[i].flow != flow; i++);
	if (direction == GTK_DIR_DOWN)
		return focus_section(p, i + 1, 1);
	if (direction == GTK_DIR_UP) {
		if (!focus_section(p, i - 1, -1))
			gtk_entry_grab_focus_without_selecting(GTK_ENTRY(p->search));
		return TRUE;
	}
	return FALSE;
}

/* In the search: Down goes to the emoji; Esc empties it first, and only then closes. */
static gboolean on_search_key_press(GtkWidget *entry, GdkEventKey *event, Picker *p)
{
	if (event->keyval == GDK_KEY_Down || event->keyval == GDK_KEY_KP_Down)
		return focus_section(p, 0, 1);
	if (event->keyval == GDK_KEY_Escape && *gtk_entry_get_text(GTK_ENTRY(entry))) {
		gtk_entry_set_text(GTK_ENTRY(entry), "");
		return TRUE;
	}
	return FALSE;
}

/* On the emoji: typing goes on in the search, Esc empties it first. Ctrl+plus, Ctrl+minus,
 * Ctrl+0: zoom. */
static gboolean on_key_press(GtkWidget *widget, GdkEventKey *event, Picker *p)
{
	GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(gtk_widget_get_toplevel(widget)));

	if (event->keyval == GDK_KEY_Escape && *gtk_entry_get_text(GTK_ENTRY(p->search))) {
		gtk_entry_set_text(GTK_ENTRY(p->search), "");
		gtk_entry_grab_focus_without_selecting(GTK_ENTRY(p->search));
		return TRUE;
	}
	if (GTK_IS_FLOW_BOX_CHILD(focus) && gtk_widget_is_ancestor(focus, widget)) {
		if (!(event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) && (gdk_keyval_to_unicode(event->keyval) > ' '
		    || event->keyval == GDK_KEY_BackSpace)) {
			gtk_entry_grab_focus_without_selecting(GTK_ENTRY(p->search));
			return gtk_widget_event(p->search, (GdkEvent *)event);
		}
	}
	if (!(event->state & GDK_CONTROL_MASK))
		return FALSE;
	switch (event->keyval) {
	case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add:
		set_zoom(p, p->zoom + ZOOM_STEP);
		return TRUE;
	case GDK_KEY_minus: case GDK_KEY_KP_Subtract:
		set_zoom(p, p->zoom - ZOOM_STEP);
		return TRUE;
	case GDK_KEY_0: case GDK_KEY_KP_0:
		set_zoom(p, 1.0);
		return TRUE;
	}
	return FALSE;
}

/* ---- search ----------------------------------------------------------------------------- */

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
	for (i = 0; i < N_ALL; i++) {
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

	on_search_changed(GTK_SEARCH_ENTRY(entry), p); /* the entry tells of a change only after a pause */

	for (i = 0; i < N_ALL; i++) {
		GList *children = gtk_container_get_children(GTK_CONTAINER(p->sec[i].flow)), *l;

		for (l = children; l && !gtk_widget_get_child_visible(l->data); l = l->next);
		if (l)
			pick(p, l->data);
		g_list_free(children);
		if (l)
			return;
	}
}

/* the search entry's own Ctrl+. would open GTK's chooser on top of this one */
static void on_search_insert_emoji(GtkWidget *entry)
{
	g_signal_stop_emission_by_name(entry, "insert-emoji");
}

static void on_section_clicked(GtkButton *button, Picker *p)
{
	Section *sec = &p->sec[GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "section"))];
	GtkAllocation alloc = { 0 };

	if (sec->heading)
		gtk_widget_get_allocation(sec->heading, &alloc);
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled)), alloc.y);
}

/* ---- building --------------------------------------------------------------------------- */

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

static GtkWidget *flat_button(const gchar *icon)
{
	GtkWidget *button = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);

	gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
	gtk_widget_set_focus_on_click(button, FALSE);	/* typing keeps going to the search */
	return button;
}

/* the widgets belong to the popover's target widget or the window, and go away with them */
static void picker_free(Picker *p)
{
	g_clear_weak_pointer(&p->hover);
	g_clear_object(&p->settings);
	g_strfreev(p->terms);
	if (p->english)
		g_hash_table_destroy(p->english);
	g_free(p);
}

/* The chooser's content in `container`: a popover or a window. */
static Picker *picker_new(GtkWidget *container)
{
	Picker *p = g_new0(Picker, 1);
	GtkWidget *vbox, *top, *zoom, *list, *bar, *smile;
	GtkCssProvider *css = gtk_css_provider_new();
	GSettingsSchema *schema = g_settings_schema_source_lookup(g_settings_schema_source_get_default(),
		"org.gtk.Settings.EmojiChooser", TRUE);
	GVariant *data, *codes, *keywords;
	GVariantIter iter;
	const gchar *name;
	guint group;
	gint i;

	if (schema) {
		p->settings = g_settings_new("org.gtk.Settings.EmojiChooser");
		g_settings_schema_unref(schema);
	}
	conf_load(&p->zoom, &p->tone);
	gtk_style_context_add_class(gtk_widget_get_style_context(container), "emoji-picker");
	g_signal_connect(container, "key-press-event", G_CALLBACK(on_key_press), p);
	/* a soft rounded highlight under the pointer and on the keyboard's emoji, whatever the theme */
	gtk_css_provider_load_from_data(css,
		".emoji-picker flowboxchild.emoji { border-radius: 6px; outline-style: none; }\n"
		".emoji-picker flowboxchild.emoji:hover { background-color: alpha(@theme_selected_bg_color, 0.25); }\n"
		".emoji-picker flowboxchild.emoji:focus { background-color: alpha(@theme_selected_bg_color, 0.45); }", -1, NULL);
	gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(container), GTK_STYLE_PROVIDER(css),
		GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css);
	vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(container), vbox);

	top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	g_object_set(top, "margin", 6, NULL);
	gtk_box_pack_start(GTK_BOX(vbox), top, FALSE, FALSE, 0);
	p->search = gtk_search_entry_new();
	gtk_box_pack_start(GTK_BOX(top), p->search, TRUE, TRUE, 0);
	g_signal_connect(p->search, "search-changed", G_CALLBACK(on_search_changed), p);
	g_signal_connect(p->search, "activate", G_CALLBACK(on_search_activate), p);
	g_signal_connect(p->search, "insert-emoji", G_CALLBACK(on_search_insert_emoji), NULL);
	g_signal_connect(p->search, "key-press-event", G_CALLBACK(on_search_key_press), p);
	if (GTK_IS_POPOVER(container)) { /* the pin, as emoji-picker's: in the accent color while down */
		GtkCssProvider *pin = gtk_css_provider_new();

		p->keep = gtk_toggle_button_new();
		gtk_container_add(GTK_CONTAINER(p->keep), icon_or_text((const gchar *[]){
			"view-pin-symbolic", "changes-prevent-symbolic", NULL }, "\xf0\x9f\x93\x8c")); /* 📌 */
		gtk_button_set_relief(GTK_BUTTON(p->keep), GTK_RELIEF_NONE);
		gtk_widget_set_focus_on_click(p->keep, FALSE);
		gtk_widget_set_tooltip_text(p->keep, keep_tooltip());
		gtk_style_context_add_class(gtk_widget_get_style_context(p->keep), "pin");
		gtk_css_provider_load_from_data(pin, ".emoji-picker button.pin:checked image, .emoji-picker button.pin:checked label "
			"{ color: @theme_selected_bg_color; }", -1, NULL);
		gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(container), GTK_STYLE_PROVIDER(pin),
			GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		g_object_unref(pin);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(p->keep), keep_load());
		g_signal_connect(p->keep, "toggled", G_CALLBACK(on_keep_toggled), NULL);
		gtk_box_pack_start(GTK_BOX(top), p->keep, FALSE, FALSE, 0);
	}
	p->tone_button = tone_button(p);
	gtk_box_pack_start(GTK_BOX(top), p->tone_button, FALSE, FALSE, 0);
	zoom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); /* zoom out, zoom in: one block */
	gtk_style_context_add_class(gtk_widget_get_style_context(zoom), "linked");
	g_object_set(zoom, "margin-start", 4, NULL);
	gtk_box_pack_start(GTK_BOX(top), zoom, FALSE, FALSE, 0);
	for (i = -1; i <= 1; i += 2) {
		GtkWidget *button = gtk_button_new_from_icon_name(i < 0 ? "zoom-out-symbolic" : "zoom-in-symbolic",
			GTK_ICON_SIZE_BUTTON);

		gtk_widget_set_focus_on_click(button, FALSE);
		g_object_set_data(G_OBJECT(button), "step", GINT_TO_POINTER(i));
		g_signal_connect(button, "clicked", G_CALLBACK(on_zoom_clicked), p);
		gtk_box_pack_start(GTK_BOX(zoom), button, FALSE, FALSE, 0);
	}

	p->stack = gtk_stack_new();
	gtk_box_pack_start(GTK_BOX(vbox), p->stack, TRUE, TRUE, 0);
	p->scrolled = gtk_scrolled_window_new(NULL, NULL);
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(p->scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(p->scrolled), 250);
	g_signal_connect(p->scrolled, "scroll-event", G_CALLBACK(on_scroll), p);
	gtk_stack_add_named(GTK_STACK(p->stack), p->scrolled, "list");
	gtk_stack_add_named(GTK_STACK(p->stack), empty_page(), "empty");
	list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_container_add(GTK_CONTAINER(p->scrolled), list);

	bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
	gtk_box_pack_end(GTK_BOX(vbox), bar, FALSE, FALSE, 0);

	for (i = 0; i < N_ALL; i++) {
		Section *sec = &p->sec[i];
		GtkWidget *button = NULL;
		GtkGesture *gesture;

		if (i < N_SECTIONS) /* emoji: GTK's titles and icons */
			button = flat_button(groups[i].icon);
		else if (i == N_SECTIONS) { /* symbols: one button to the first of them */
			button = gtk_button_new();
			gtk_container_add(GTK_CONTAINER(button), icon_or_text((const gchar *[]){
				"accessories-character-map-symbolic", "font-x-generic-symbolic", NULL }, "\xce\xa9")); /* Ω */
			gtk_widget_set_tooltip_text(button, russian() ? "Символы: стрелки, математика, буквы, валюты…"
				: "Symbols: arrows, math, letters, currencies…");
			gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
			gtk_widget_set_focus_on_click(button, FALSE);
		}
		if (i == 0 || i >= N_SECTIONS) {
			sec->heading = gtk_label_new(!i ? g_dgettext("gtk30", "Recent")
				: russian() ? symbol_groups[i - N_SECTIONS].ru : symbol_groups[i - N_SECTIONS].en);
			gtk_label_set_xalign(GTK_LABEL(sec->heading), 0);
			g_object_set(sec->heading, "margin-start", 8, "margin-top", 6, NULL);
			gtk_box_pack_start(GTK_BOX(list), sec->heading, FALSE, FALSE, 0);
		} else if (groups[i].title) {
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
		g_signal_connect(sec->flow, "keynav-failed", G_CALLBACK(on_keynav_failed), p);
		gtk_widget_add_events(sec->flow, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
		g_signal_connect(sec->flow, "motion-notify-event", G_CALLBACK(on_flow_motion), p);
		g_signal_connect(sec->flow, "leave-notify-event", G_CALLBACK(on_flow_leave), p);
		gtk_container_set_focus_vadjustment(GTK_CONTAINER(sec->flow),
			gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled))); /* keeps it in view */
		gesture = gtk_gesture_multi_press_new(sec->flow); /* right click: skin tones */
		gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), GDK_BUTTON_SECONDARY);
		g_signal_connect(gesture, "pressed", G_CALLBACK(on_flow_pressed), p);
		g_object_set_data_full(G_OBJECT(sec->flow), "right-click", gesture, g_object_unref);
		gesture = gtk_gesture_long_press_new(sec->flow); /* and a long press */
		g_signal_connect(gesture, "pressed", G_CALLBACK(on_flow_long_pressed), p);
		g_object_set_data_full(G_OBJECT(sec->flow), "long-press", gesture, g_object_unref);
		gtk_box_pack_start(GTK_BOX(list), sec->flow, FALSE, FALSE, 0);

		if (!button)
			continue;
		gtk_style_context_add_class(gtk_widget_get_style_context(button), "emoji-section");
		g_object_set_data(G_OBJECT(button), "section", GINT_TO_POINTER(i));
		g_signal_connect(button, "clicked", G_CALLBACK(on_section_clicked), p);
		gtk_box_pack_start(GTK_BOX(bar), button, TRUE, TRUE, 0);
	}
	gtk_widget_show_all(vbox);

	smile = g_object_ref_sink(gtk_label_new("\xf0\x9f\x99\x82\xef\xb8\x8f"));	/* 🙂 */
	label_set_zoom(smile, 1.0);
	p->max_width = label_width(smile, NULL);
	g_object_unref(smile);

	if (!g_str_has_prefix(pango_language_to_string(gtk_get_default_language()), "en")) {
		GBytes *en = g_resources_lookup_data("/org/gtk/libgtk/emoji/en.data", 0, NULL); /* in GTK itself */

		p->english = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
		if (en) {
			data = g_variant_ref_sink(g_variant_new_from_bytes(G_VARIANT_TYPE("a(ausasu)"), en, TRUE));
			g_variant_iter_init(&iter, data);
			while (g_variant_iter_next(&iter, "(@au&s@asu)", &codes, &name, &keywords, &group)) {
				gchar **words = (gchar **)g_variant_get_strv(keywords, NULL);
				gchar *joined = g_strjoinv(" ", words);

				g_hash_table_replace(p->english, emoji_text(codes, 0, FALSE), g_strconcat(name, " ", joined, NULL));
				g_free(joined);
				g_free(words);
				g_variant_unref(keywords);
				g_variant_unref(codes);
			}
			g_variant_unref(data);
			g_bytes_unref(en);
		}
	}
	data = g_variant_ref_sink(g_variant_new_from_bytes(G_VARIANT_TYPE("a(ausasu)"), load_emoji_data(), TRUE));
	g_variant_iter_init(&iter, data);
	while (g_variant_iter_next(&iter, "(@au&s@asu)", &codes, &name, &keywords, &group)) {
		const gchar **words = g_variant_get_strv(keywords, NULL);

		if (section_of_group(group) > 0)
			add_emoji(p, section_of_group(group), codes, has_tones(codes) ? p->tone : 0, FALSE, name, words);
		g_free(words);
		g_variant_unref(keywords);
		g_variant_unref(codes);
	}
	g_variant_unref(data);
	for (i = 0; i < (gint)G_N_ELEMENTS(symbol_groups); i++) {
		const Symbol *sym;

		for (sym = symbol_groups[i].symbols; sym->c; sym++) {
			const gchar *words[] = { sym->en, sym->ru, symbol_groups[i].en, symbol_groups[i].ru, NULL };
			guint32 c = sym->c;

			codes = g_variant_ref_sink(g_variant_new_fixed_array(G_VARIANT_TYPE_UINT32, &c, 1, sizeof c));
			add_emoji(p, N_SECTIONS + i, codes, 0, TRUE, russian() ? sym->ru : sym->en, words);
			g_variant_unref(codes);
		}
	}
	populate_recent(p);
	on_search_changed(GTK_SEARCH_ENTRY(p->search), p);
	return p;
}

void emoji_picker_popup(GtkWidget *widget, EmojiPickedFunc func, gpointer data)
{
	Picker *p = g_object_get_data(G_OBJECT(widget), "emoji-picker");

	if (!p) {
		GtkWidget *popover = gtk_popover_new(widget);

		p = picker_new(popover);
		p->popover = popover;
		p->target = widget;
		g_object_set_data_full(G_OBJECT(widget), "emoji-picker", p, (GDestroyNotify)picker_free);
	}
	p->func = func;
	p->data = data;
	if (GTK_IS_TEXT_VIEW(widget))
		point_at_cursor(p);
	gtk_entry_set_text(GTK_ENTRY(p->search), "");
	on_search_changed(GTK_SEARCH_ENTRY(p->search), p);
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled)), 0);
	gtk_popover_popup(GTK_POPOVER(p->popover));
	gtk_widget_grab_focus(p->search);
}

/* shown again: fresh, as the popover is each time */
static void on_window_map(GtkWidget *window, Picker *p)
{
	gtk_entry_set_text(GTK_ENTRY(p->search), "");
	gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scrolled)), 0);
	gtk_widget_grab_focus(p->search);
}

GtkWidget *emoji_picker_window_new(EmojiPickedFunc func, gpointer data)
{
	GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	Picker *p = picker_new(window);
	GtkCssProvider *css = gtk_css_provider_new();

	/* what themes give "popover.emoji-picker .emoji" (Adwaita's), for the window */
	gtk_css_provider_load_from_data(css, "window.emoji-picker .emoji { font-size: x-large; padding: 6px; }", -1, NULL);
	gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(window), GTK_STYLE_PROVIDER(css),
		GTK_STYLE_PROVIDER_PRIORITY_FALLBACK);
	g_object_unref(css);
	/* a wide (maximized) window: more emoji per line, not wider gaps; and not as wide as all of
	 * them in one line to begin with */
	for (gint i = 0; i < N_ALL; i++)
		gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(p->sec[i].flow), 100);
	gtk_window_set_default_size(GTK_WINDOW(window), 420, 470);
	p->func = func;
	p->data = data;
	g_object_set_data_full(G_OBJECT(window), "emoji-picker", p, (GDestroyNotify)picker_free);
	g_signal_connect(window, "map", G_CALLBACK(on_window_map), p);
	gtk_widget_grab_focus(p->search);
	return window;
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
