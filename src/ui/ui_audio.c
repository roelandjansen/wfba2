// SPDX-License-Identifier: GPL-3.0-or-later
//
// Option > Audio: two lists, "Default" first, then the SDL devices; a device kept in
// the settings that is not there now (unplugged) stays in the list, marked. OK keeps
// the choice; the link opens it at the next connect (the default when it is gone).
//

#include "ui/ui_audio.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/link.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_X		180
#define C_Y		130
#define C_W		540
#define C_H		300
#define C_DEVICES	32
#define C_OPTIONS	((C_DEVICES + 2) * (AUDIO_SDL_NAME_MAX + 16))

// One list: the names behind its entries (0 "Default", "" the default)
struct list {
	lv_obj_t *dd;
	lv_obj_t *in_use;
	char names[C_DEVICES + 2][AUDIO_SDL_NAME_MAX];
	size_t n;
};

static struct {
	struct prefs *prefs;
	void (*changed)(void);
	lv_obj_t *panel;
	struct list list[2];	/* [0] RX audio output, [1] microphone */
	char options[C_OPTIONS];
} G_A;

//
// The entries of a list: Default, the devices, the kept one if it is gone
//

static void fill(bool capture)
{
	struct list *l = &G_A.list[capture ? 1 : 0];
	const char *kept = capture ? G_A.prefs->audio_in : G_A.prefs->audio_out;
	char found[C_DEVICES][AUDIO_SDL_NAME_MAX];
	const size_t n = link_audio_devices(capture, found, C_DEVICES);
	size_t pick = 0;
	size_t len;

	l->n = 0;
	l->names[l->n++][0] = '\0';
	len = (size_t)snprintf(G_A.options, sizeof(G_A.options), "Default");
	for (size_t i = 0; i < n; i++) {
		memcpy(l->names[l->n], found[i], AUDIO_SDL_NAME_MAX);
		if (strcmp(found[i], kept) == 0)
			pick = l->n;
		if (len < sizeof(G_A.options))
			len += (size_t)snprintf(G_A.options + len, sizeof(G_A.options) - len, "\n%s", found[i]);
		l->n++;
	}
	if (kept[0] != '\0' && pick == 0) {
		snprintf(l->names[l->n], AUDIO_SDL_NAME_MAX, "%.*s", AUDIO_SDL_NAME_MAX - 1, kept);
		pick = l->n++;
		if (len < sizeof(G_A.options))
			snprintf(G_A.options + len, sizeof(G_A.options) - len, "\n%s (not found)", kept);
	}
	lv_dropdown_set_options(l->dd, G_A.options);
	lv_dropdown_set_selected(l->dd, (uint32_t)pick);
}

static void on_refresh(lv_event_t *e)
{
	(void)e;
	fill(false);
	fill(true);
}

static void on_ok(lv_event_t *e)
{
	(void)e;
	for (int c = 0; c < 2; c++) {
		const struct list *l = &G_A.list[c];
		const uint32_t sel = lv_dropdown_get_selected(l->dd);
		char *dst = c == 0 ? G_A.prefs->audio_out : G_A.prefs->audio_in;

		snprintf(dst, PREFS_AUDIO_LEN, "%s", sel < l->n ? l->names[sel] : "");
	}
	link_set_audio_devices(G_A.prefs->audio_out, G_A.prefs->audio_in);
	if (G_A.changed != NULL)
		G_A.changed();
	lv_obj_add_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN);
}

static void on_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *button(lv_obj_t *p, int32_t x, const char *text, lv_event_cb_t cb)
{
	lv_obj_t *b = ui_button(p, x, C_H - 44, 96, 24, text, false);

	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, cb, NULL);
	return b;
}

static void build_list(lv_obj_t *p, int32_t y, const char *title, struct list *l)
{
	ui_text(p, 20, y, title, UI_F_SMALL, UI_C_PANEL_TITLE);
	l->dd = lv_dropdown_create(p);
	lv_obj_set_pos(l->dd, 20, y + 16);
	lv_obj_set_size(l->dd, C_W - 40, 32);
	lv_obj_set_style_text_font(l->dd, UI_F_TEXT, 0);
	lv_obj_set_style_pad_ver(l->dd, 8, 0);
	l->in_use = ui_text(p, 20, y + 54, "", UI_F_SMALL, UI_C_PANEL_TITLE);
}

//
// Interface
//

void ui_audio_create(lv_obj_t *screen, struct prefs *prefs, void (*changed)(void))
{
	lv_obj_t *p;

	memset(&G_A, 0, sizeof(G_A));
	G_A.prefs = prefs;
	G_A.changed = changed;
	p = ui_panel(screen, C_X, C_Y, C_W, C_H, "AUDIO");
	G_A.panel = p;
	build_list(p, 36, "RX AUDIO (OUTPUT)", &G_A.list[0]);
	build_list(p, 116, "TX AUDIO (MICROPHONE)", &G_A.list[1]);
	ui_text(p, 20, 200, "A change applies at the next connect.", UI_F_TEXT, UI_C_PANEL_TITLE);
	button(p, 20, "REFRESH", on_refresh);
	button(p, C_W - 232, "OK", on_ok);
	button(p, C_W - 116, "CLOSE", on_close);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

void ui_audio_toggle(void)
{
	if (G_A.panel == NULL)
		return;
	if (!lv_obj_has_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_add_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	fill(false);
	fill(true);
	lv_obj_remove_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_A.panel);
}

bool ui_audio_open(void)
{
	return G_A.panel != NULL && !lv_obj_has_flag(G_A.panel, LV_OBJ_FLAG_HIDDEN);
}

void ui_audio_update(void)
{
	if (!ui_audio_open())
		return;
	for (int c = 0; c < 2; c++) {
		const char *name = link_audio_opened(c == 1);
		char t[AUDIO_SDL_NAME_MAX + 16];

		if (name == NULL)
			snprintf(t, sizeof(t), "in use: none");
		else
			snprintf(t, sizeof(t), "in use: %s", name[0] != '\0' ? name : "the default");
		if (strcmp(lv_label_get_text(G_A.list[c].in_use), t) != 0)
			lv_label_set_text(G_A.list[c].in_use, t);
	}
}
