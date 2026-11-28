// SPDX-License-Identifier: GPL-3.0-or-later
//
// CW Keyer and Voice panels.
//
// CW: each memory is a one-line text field; SEND (or Enter in the field) has the
// rig key it (Send CW, through the link), STOP stops it and drops what is still
// waiting. An edited memory is copied into the settings when it loses focus or is
// sent. KEY SPEED is the rig's (6-48 WPM).
//
// Voice: T1-T8 play the rig's voice TX memories (the rig keys itself), STOP stops.
//

#include "ui/ui_panels.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_KEYER_X	96
#define C_KEYER_Y	110
#define C_KEYER_W	572
#define C_KEYER_H	354
#define C_VOICE_X	180
#define C_VOICE_Y	150
#define C_VOICE_W	388
#define C_VOICE_H	150

struct panels {
	struct prefs *prefs;
	void (*changed)(void);

	//
	// CW Keyer
	//
	lv_obj_t *keyer;
	lv_obj_t *memory[PREFS_KEYER_N];
	lv_obj_t *speed;
	lv_obj_t *speed_text;
	int speed_shown;

	//
	// Voice
	//
	lv_obj_t *voice;

	//
	// Set Mode: sliders bound to controls (left: the selected receiver, right: the rig)
	//
	lv_obj_t *setmode;
	lv_obj_t *setmode_rx;
	lv_obj_t *shape;
	struct { lv_obj_t *slider; enum ctl_id id; } level[8];
	size_t nlevel;
	int active;
};

static struct panels G_P;

//
// Helpers
//

static void toggle(lv_obj_t *panel)
{
	if (lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_remove_flag(panel, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(panel);
	} else {
		lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
	}
}

static lv_obj_t *panel_button(lv_obj_t *p, int32_t x, int32_t y, int32_t w, const char *text, lv_event_cb_t cb,
		void *user)
{
	lv_obj_t *b = ui_button(p, x, y, w, 24, text, false);

	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, cb, user);
	return b;
}

//
// CW Keyer
//

// A memory field's text into the settings (saved by the caller of changed)
static void keep_memory(int i)
{
	const char *text = lv_textarea_get_text(G_P.memory[i]);

	if (strcmp(G_P.prefs->keyer[i], text) == 0)
		return;
	snprintf(G_P.prefs->keyer[i], sizeof(G_P.prefs->keyer[i]), "%s", text);
	if (G_P.changed != NULL)
		G_P.changed();
}

static void send_memory(int i)
{
	keep_memory(i);
	link_send_cw(G_P.prefs->keyer[i]);
}

static void on_send(lv_event_t *e)
{
	send_memory((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_memory_event(lv_event_t *e)
{
	const int i = (int)(intptr_t)lv_event_get_user_data(e);
	const lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_READY)
		send_memory(i);		/* Enter in the field */
	else if (code == LV_EVENT_DEFOCUSED)
		keep_memory(i);
}

static void on_stop_cw(lv_event_t *e)
{
	(void)e;
	link_stop_cw();
}

static void on_speed(lv_event_t *e)
{
	(void)e;
	link_control_set(CTL_KEY_SPEED, 0, (int)lv_slider_get_value(G_P.speed));
}

static void on_keyer_close(lv_event_t *e)
{
	(void)e;
	for (int i = 0; i < PREFS_KEYER_N; i++)
		keep_memory(i);
	lv_obj_add_flag(G_P.keyer, LV_OBJ_FLAG_HIDDEN);
}

static void build_keyer(lv_obj_t *scr)
{
	lv_obj_t *p = ui_panel(scr, C_KEYER_X, C_KEYER_Y, C_KEYER_W, C_KEYER_H, "CW KEYER");

	G_P.keyer = p;
	for (int i = 0; i < PREFS_KEYER_N; i++) {
		const int32_t y = 30 + i * 34;
		char label[8];
		lv_obj_t *ta;

		snprintf(label, sizeof(label), "M%d", i + 1);
		ui_text(p, 14, y + 6, label, UI_F_BUTTON, UI_C_PANEL_TITLE);
		ta = lv_textarea_create(p);
		lv_obj_set_pos(ta, 50, y);
		lv_obj_set_size(ta, 420, 28);
		lv_textarea_set_one_line(ta, true);
		lv_textarea_set_max_length(ta, PREFS_KEYER_LEN - 1);
		lv_textarea_set_text(ta, G_P.prefs->keyer[i]);
		lv_obj_set_style_text_font(ta, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(ta, 5, 0);
		lv_obj_add_event_cb(ta, on_memory_event, LV_EVENT_READY, (void *)(intptr_t)i);
		lv_obj_add_event_cb(ta, on_memory_event, LV_EVENT_DEFOCUSED, (void *)(intptr_t)i);
		G_P.memory[i] = ta;
		panel_button(p, 480, y + 2, 76, "SEND", on_send, (void *)(intptr_t)i);
	}

	G_P.speed_text = ui_text(p, 14, 314, "KEY SPEED -- WPM", UI_F_TEXT, UI_C_PANEL_TITLE);
	G_P.speed = ui_slider(p, 150, 322, 180, 20);
	lv_slider_set_range(G_P.speed, 6, 48);
	lv_slider_set_value(G_P.speed, 20, LV_ANIM_OFF);
	lv_obj_add_event_cb(G_P.speed, on_speed, LV_EVENT_VALUE_CHANGED, NULL);
	panel_button(p, 380, 312, 80, "STOP", on_stop_cw, NULL);
	panel_button(p, 476, 312, 80, "CLOSE", on_keyer_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

//
// Voice
//

static void on_voice(lv_event_t *e)
{
	link_voice((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_voice_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_P.voice, LV_OBJ_FLAG_HIDDEN);
}

static void build_voice(lv_obj_t *scr)
{
	lv_obj_t *p = ui_panel(scr, C_VOICE_X, C_VOICE_Y, C_VOICE_W, C_VOICE_H, "VOICE TX");

	G_P.voice = p;
	for (int i = 0; i < 8; i++) {
		char label[4];

		snprintf(label, sizeof(label), "T%d", i + 1);
		panel_button(p, 14 + (i % 4) * 92, 32 + (i / 4) * 34, 84, label, on_voice, (void *)(intptr_t)(i + 1));
	}
	panel_button(p, 14, 110, 84, "STOP", on_voice, (void *)(intptr_t)0);
	panel_button(p, 290, 110, 84, "CLOSE", on_voice_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

//
// Set Mode: the rig's levels; the left column acts on the selected receiver
//

static void on_level(lv_event_t *e)
{
	const size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (i < G_P.nlevel)
		link_control_set(G_P.level[i].id, ctl_per_receiver(G_P.level[i].id) ? G_P.active : 0,
			(int)lv_slider_get_value(G_P.level[i].slider));
}

static void on_shape(lv_event_t *e)
{
	(void)e;
	link_control_press(CTL_FILTER_SHAPE, G_P.active);
}

static void on_setmode_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_P.setmode, LV_OBJ_FLAG_HIDDEN);
}

static void level(lv_obj_t *p, int32_t x, int32_t y, const char *title, enum ctl_id id)
{
	lv_obj_t *s;

	if (G_P.nlevel >= sizeof(G_P.level) / sizeof(G_P.level[0]))
		return;
	ui_text(p, x, y, title, UI_F_SMALL, UI_C_PANEL_TITLE);
	s = ui_slider(p, x, y + 18, 230, 128);
	lv_obj_add_event_cb(s, on_level, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)G_P.nlevel);
	G_P.level[G_P.nlevel].slider = s;
	G_P.level[G_P.nlevel].id = id;
	G_P.nlevel++;
}

static void build_setmode(lv_obj_t *scr)
{
	lv_obj_t *p = ui_panel(scr, C_KEYER_X, C_KEYER_Y, C_KEYER_W, 300, "SET MODE");

	G_P.setmode = p;
	G_P.setmode_rx = ui_text(p, 20, 30, "MAIN", UI_F_BUTTON, UI_C_PANEL_TITLE);
	level(p, 20, 62, "NR LEVEL", CTL_NR_LEVEL);
	level(p, 20, 108, "NB LEVEL", CTL_NB_LEVEL);
	level(p, 20, 154, "APF LEVEL", CTL_APF_LEVEL);
	level(p, 20, 200, "DIGI-SEL SHIFT", CTL_DIGISEL_SHIFT);
	ui_text(p, 20, 250, "FILTER SHAPE", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_P.shape = panel_button(p, 120, 244, 90, "SHARP", on_shape, NULL);

	ui_text(p, 310, 30, "TX", UI_F_BUTTON, UI_C_PANEL_TITLE);
	level(p, 310, 62, "COMP LEVEL", CTL_COMP_LEVEL);
	level(p, 310, 108, "MONI GAIN", CTL_MONI_GAIN);
	level(p, 310, 154, "VOX GAIN", CTL_VOX_GAIN);
	level(p, 310, 200, "ANTI-VOX GAIN", CTL_ANTI_VOX);
	panel_button(p, 460, 244, 90, "CLOSE", on_setmode_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

static void update_setmode(const struct link_view *v)
{
	const bool on = v != NULL && v->connected;
	int val;

	G_P.active = on && v->radio.rx_selected.valid && v->radio.rx_selected.value == 1 && v->radio.receivers > 1 ? 1 : 0;
	if (lv_obj_has_flag(G_P.setmode, LV_OBJ_FLAG_HIDDEN))
		return;
	if (strcmp(lv_label_get_text(G_P.setmode_rx), G_P.active == 0 ? "MAIN" : "SUB") != 0)
		lv_label_set_text(G_P.setmode_rx, G_P.active == 0 ? "MAIN" : "SUB");
	for (size_t i = 0; i < G_P.nlevel; i++) {
		const enum ctl_id id = G_P.level[i].id;
		lv_obj_t *s = G_P.level[i].slider;

		if (on && ctl_get(&v->radio, id, ctl_per_receiver(id) ? G_P.active : 0, &val) &&
				!lv_obj_has_state(s, LV_STATE_PRESSED) && lv_slider_get_value(s) != val)
			lv_slider_set_value(s, val, LV_ANIM_OFF);
	}
	val = 0;
	if (on)
		ctl_get(&v->radio, CTL_FILTER_SHAPE, G_P.active, &val);
	if (strcmp(lv_label_get_text(lv_obj_get_child(G_P.shape, 0)), val != 0 ? "SOFT" : "SHARP") != 0)
		lv_label_set_text(lv_obj_get_child(G_P.shape, 0), val != 0 ? "SOFT" : "SHARP");
}

//
// Interface
//

void ui_panels_create(lv_obj_t *screen, struct prefs *prefs, void (*changed)(void))
{
	memset(&G_P, 0, sizeof(G_P));
	G_P.prefs = prefs;
	G_P.changed = changed;
	G_P.speed_shown = -1;
	build_keyer(screen);
	build_voice(screen);
	build_setmode(screen);
}

void ui_panels_keyer_toggle(void)
{
	if (ui_panels_keyer_open()) {
		on_keyer_close(NULL);
		return;
	}
	toggle(G_P.keyer);
}

void ui_panels_voice_toggle(void)
{
	toggle(G_P.voice);
}

bool ui_panels_keyer_open(void)
{
	return G_P.keyer != NULL && !lv_obj_has_flag(G_P.keyer, LV_OBJ_FLAG_HIDDEN);
}

bool ui_panels_voice_open(void)
{
	return G_P.voice != NULL && !lv_obj_has_flag(G_P.voice, LV_OBJ_FLAG_HIDDEN);
}

static void update_keyer(const struct link_view *v);

void ui_panels_update(const struct link_view *v)
{
	if (G_P.setmode != NULL)
		update_setmode(v);
	update_keyer(v);
}

// The rig's key speed on the slider and its label (not while the slider is held)
static void update_keyer(const struct link_view *v)
{
	int wpm = -1;

	if (G_P.keyer == NULL)
		return;
	if (v != NULL && v->connected)
		ctl_get(&v->radio, CTL_KEY_SPEED, 0, &wpm);
	if (lv_obj_has_state(G_P.speed, LV_STATE_PRESSED))
		wpm = (int)lv_slider_get_value(G_P.speed);
	if (wpm == G_P.speed_shown)
		return;
	G_P.speed_shown = wpm;
	if (wpm > 0) {
		char t[32];

		snprintf(t, sizeof(t), "KEY SPEED %d WPM", wpm);
		lv_label_set_text(G_P.speed_text, t);
		lv_slider_set_value(G_P.speed, wpm, LV_ANIM_OFF);
	} else {
		lv_label_set_text(G_P.speed_text, "KEY SPEED -- WPM");
	}
}

void ui_panels_setmode_toggle(void)
{
	toggle(G_P.setmode);
}

bool ui_panels_setmode_open(void)
{
	return G_P.setmode != NULL && !lv_obj_has_flag(G_P.setmode, LV_OBJ_FLAG_HIDDEN);
}
