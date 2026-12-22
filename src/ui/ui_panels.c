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

#include "app/memedit.h"
#include "app/scale.h"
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
	lv_obj_t *tone[2];		/* the selected receiver's tone and TSQL frequency */
	lv_obj_t *tone_btn[2][2];	/* their - / + */
	lv_obj_t *dtcs;			/* the DTCS code and polarity (IC-705, IC-9700) */
	lv_obj_t *dtcs_btn[3];		/* - / + / POL */
	struct { lv_obj_t *slider; enum ctl_id id; } level[8];
	size_t nlevel;
	int active;

	//
	// Memory: the channel table, the channel picked in it, the last read shown
	//
	lv_obj_t *memory_panel;
	lv_obj_t *mem_table;
	lv_obj_t *mem_title;
	int mem_first;
	int mem_count;
	int mem_pick;		/* the channel picked, -1 none (channel 0 exists: MemStart 0, IC-705 / 7110) */
	uint32_t mem_seq_shown;
	bool mem_have_range;

	// The memory editor (2026-12-11): the list rearranged, then written back
	struct memedit mem_edit;
	bool mem_dirty;			/* the table again: an edit */
	bool mem_writing;
	int mem_written;
	int mem_to_write;
	char mem_note[64];		/* why an edit did not go, or the write back's progress */
	lv_obj_t *mem_direct[3];	/* RECALL, WRITE, CLEAR: off while editing */
	lv_obj_t *mem_name;		/* the picked channel's name, set with SET NAME (2026-12-22) */
	lv_obj_t *mem_name_btn;
	lv_obj_t *mem_edit_btn[6];	/* up, down, INSERT, DELETE, WRITE BACK, UNDO */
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

static void on_tone_step(lv_event_t *e)
{
	const int k = (int)(intptr_t)lv_event_get_user_data(e);

	link_tone_step(k / 2 == 0 ? CTL_TONE_FREQ : CTL_TSQL_FREQ, G_P.active, k % 2 == 0 ? -1 : 1);
}

static void on_dtcs(lv_event_t *e)
{
	link_dtcs_step(G_P.active, (int)(intptr_t)lv_event_get_user_data(e));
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
	lv_obj_t *p = ui_panel(scr, C_KEYER_X, C_KEYER_Y, C_KEYER_W, 408, "SET MODE");

	G_P.setmode = p;
	G_P.setmode_rx = ui_text(p, 20, 30, "MAIN", UI_F_BUTTON, UI_C_PANEL_TITLE);
	level(p, 20, 62, "NR LEVEL", CTL_NR_LEVEL);
	level(p, 20, 108, "NB LEVEL", CTL_NB_LEVEL);
	level(p, 20, 154, "APF LEVEL", CTL_APF_LEVEL);
	level(p, 20, 200, "DIGI-SEL SHIFT", CTL_DIGISEL_SHIFT);
	ui_text(p, 20, 250, "FILTER SHAPE", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_P.shape = panel_button(p, 120, 244, 90, "SHARP", on_shape, NULL);
	for (int k = 0; k < 2; k++) {
		const int32_t y = 282 + k * 36;

		ui_text(p, 20, y + 6, k == 0 ? "TONE FREQ" : "TSQL FREQ", UI_F_SMALL, UI_C_PANEL_TITLE);
		G_P.tone_btn[k][0] = panel_button(p, 120, y, 30, "-", on_tone_step, (void *)(intptr_t)(k * 2));
		G_P.tone[k] = ui_text(p, 158, y + 4, "--", UI_F_TEXT, UI_C_PANEL_TITLE);
		G_P.tone_btn[k][1] = panel_button(p, 236, y, 30, "+", on_tone_step, (void *)(intptr_t)(k * 2 + 1));
	}
	ui_text(p, 20, 360, "DTCS", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_P.dtcs_btn[0] = panel_button(p, 120, 354, 30, "-", on_dtcs, (void *)(intptr_t)-1);
	G_P.dtcs = ui_text(p, 158, 358, "--", UI_F_TEXT, UI_C_PANEL_TITLE);
	G_P.dtcs_btn[1] = panel_button(p, 236, 354, 30, "+", on_dtcs, (void *)(intptr_t)1);
	G_P.dtcs_btn[2] = panel_button(p, 274, 354, 50, "POL", on_dtcs, (void *)(intptr_t)0);

	ui_text(p, 310, 30, "TX", UI_F_BUTTON, UI_C_PANEL_TITLE);
	level(p, 310, 62, "COMP LEVEL", CTL_COMP_LEVEL);
	level(p, 310, 108, "MONI GAIN", CTL_MONI_GAIN);
	level(p, 310, 154, "VOX GAIN", CTL_VOX_GAIN);
	level(p, 310, 200, "ANTI-VOX GAIN", CTL_ANTI_VOX);
	panel_button(p, 460, 318, 90, "CLOSE", on_setmode_close, NULL);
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
	// Tone and TSQL frequency: - / + only where the rig file has the command
	for (int k = 0; k < 2; k++) {
		const enum ctl_id id = k == 0 ? CTL_TONE_FREQ : CTL_TSQL_FREQ;
		const bool has = on && link_has(id);
		char t[24] = "--";

		if (has && ctl_get(&v->radio, id, G_P.active, &val))
			ctl_tone_text(val, t, sizeof(t));
		if (strcmp(lv_label_get_text(G_P.tone[k]), t) != 0)
			lv_label_set_text(G_P.tone[k], t);
		lv_obj_set_state(G_P.tone_btn[k][0], LV_STATE_DISABLED, !has);
		lv_obj_set_state(G_P.tone_btn[k][1], LV_STATE_DISABLED, !has);
	}

	// DTCS code and polarity: where the rig file has the command (IC-705, IC-9700)
	{
		const bool has = on && link_has(CTL_DTCS);
		char t[24] = "--";

		if (has && ctl_get(&v->radio, CTL_DTCS, G_P.active, &val))
			ctl_dtcs_text(val, t, sizeof(t));
		if (strcmp(lv_label_get_text(G_P.dtcs), t) != 0)
			lv_label_set_text(G_P.dtcs, t);
		for (int k = 0; k < 3; k++)
			lv_obj_set_state(G_P.dtcs_btn[k], LV_STATE_DISABLED, !has);
	}
}

//
// Memory: the rig's channels in a table; a row picks a channel for RECALL (to the
// VFO), WRITE (the selected receiver's VFO into it) and CLEAR. READ ALL reads every
// channel again (a few a poll). The edit row (2026-12-11) rearranges the list here: up /
// down move the picked channel, INSERT puts an empty one in before it (the last must be
// empty), DELETE takes it out (the rest one up); changed rows are marked with *. WRITE
// BACK writes the changed channels to the rig as they were read (libx6100_app addition
// 68: every field kept), one a pass, then reads them all again; UNDO drops the edits
//

#define C_MEM_ROWS_MAX	128

static void mem_title(void)
{
	char t[96];
	int n = 0;

	if (G_P.mem_writing)
		snprintf(t, sizeof(t), "MEMORY   writing %d of %d", G_P.mem_written, G_P.mem_to_write);
	else if (G_P.mem_note[0] != '\0')
		snprintf(t, sizeof(t), "MEMORY   %s", G_P.mem_note);
	else if (G_P.mem_edit.active && (n = memedit_pending(&G_P.mem_edit)) > 0)
		snprintf(t, sizeof(t), "MEMORY   channel %d   %d changed: WRITE BACK or UNDO", G_P.mem_pick, n);
	else if (G_P.mem_pick >= 0)
		snprintf(t, sizeof(t), "MEMORY   channel %d", G_P.mem_pick);
	else
		snprintf(t, sizeof(t), "MEMORY");
	lv_label_set_text(G_P.mem_title, t);
}

static void mem_editing(bool on)
{
	for (int i = 0; i < 3; i++)
		lv_obj_set_state(G_P.mem_direct[i], LV_STATE_DISABLED, on);
	lv_obj_set_state(G_P.mem_name, LV_STATE_DISABLED, on);	/* a name goes in after WRITE BACK / UNDO */
	lv_obj_set_state(G_P.mem_name_btn, LV_STATE_DISABLED, on);
}

// The NAME field: the picked channel's name as read, at most as long as the rig takes
static void mem_name_fill(void)
{
	struct radio_memory m;
	const int max = link_memory_name_len();

	lv_textarea_set_max_length(G_P.mem_name, (uint32_t)(max > 0 ? max : 1));
	if (G_P.mem_pick >= 0 && link_memory_get(G_P.mem_pick, &m) && !m.empty)
		lv_textarea_set_text(G_P.mem_name, m.name);
	else
		lv_textarea_set_text(G_P.mem_name, "");
}

// SET NAME or Enter in the field: the picked channel renamed, the rest of it unchanged
// (libx6100_app addition 83); the table shows the name when the rig has it
static void mem_name_set(void)
{
	struct radio_memory m;
	const char *name = lv_textarea_get_text(G_P.mem_name);

	if (G_P.mem_pick < 0)
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "pick a channel first");
	else if (link_memory_name_len() <= 0)
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "this rig keeps no channel names");
	else if (!link_memory_get(G_P.mem_pick, &m) || m.empty)
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d is empty: WRITE it first", G_P.mem_pick);
	else if (link_memory_name(G_P.mem_pick, name) == 0)
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d named %s", G_P.mem_pick, name);
	else
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d: name not sent", G_P.mem_pick);
	mem_title();
}

static void on_mem_name(lv_event_t *e)
{
	(void)e;
	mem_name_set();
}

static void on_mem_pick(lv_event_t *e)
{
	uint32_t row;
	uint32_t col;

	(void)e;
	lv_table_get_selected_cell(G_P.mem_table, &row, &col);
	if (row == LV_TABLE_CELL_NONE || row == 0 || (int)row > G_P.mem_count)
		return;
	G_P.mem_pick = G_P.mem_first + (int)row - 1;
	mem_name_fill();
	G_P.mem_note[0] = '\0';
	mem_title();
}

static void on_mem_read_all(lv_event_t *e)
{
	(void)e;
	link_memory_read_all();
}

static void on_mem_recall(lv_event_t *e)
{
	(void)e;
	if (G_P.mem_pick >= 0)
		link_memory_recall(G_P.mem_pick);
}

static void on_mem_write(lv_event_t *e)
{
	(void)e;
	if (G_P.mem_pick >= 0)
		link_memory_write(G_P.mem_pick);
}

static void on_mem_clear(lv_event_t *e)
{
	(void)e;
	if (G_P.mem_pick >= 0)
		link_memory_clear(G_P.mem_pick);
}

// The editor from the channels as read, at the first edit; false (and why) when it
// cannot start
static bool mem_edit_on(void)
{
	int first;
	int count;

	if (G_P.mem_writing)
		return false;
	if (G_P.mem_edit.active)
		return true;
	if (!link_memory_range(&first, &count) ||
			!memedit_begin(&G_P.mem_edit, first, count > MEMEDIT_MAX ? MEMEDIT_MAX : count, link_memory_get)) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "READ ALL first: every channel read");
		mem_title();
		return false;
	}
	mem_editing(true);
	return true;
}

static void on_mem_edit(lv_event_t *e)
{
	const int op = (int)(intptr_t)lv_event_get_user_data(e);
	const int pos = G_P.mem_pick - G_P.mem_first;

	G_P.mem_note[0] = '\0';
	if (G_P.mem_pick < 0) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "pick a channel first");
		mem_title();
		return;
	}
	if (!mem_edit_on())
		return;
	switch (op) {
	case 0:
	case 1:
		G_P.mem_pick = G_P.mem_first + memedit_move(&G_P.mem_edit, pos, op == 0 ? -1 : 1);
		lv_table_set_selected_cell(G_P.mem_table, (uint16_t)(G_P.mem_pick - G_P.mem_first + 1), 0);
		break;
	case 2:
		if (!memedit_insert(&G_P.mem_edit, pos))
			snprintf(G_P.mem_note, sizeof(G_P.mem_note), "INSERT: the last channel is used");
		break;
	default:
		memedit_delete(&G_P.mem_edit, pos);
		break;
	}
	G_P.mem_dirty = true;
	mem_title();
}

static void on_mem_write_back(lv_event_t *e)
{
	(void)e;
	if (!G_P.mem_edit.active || G_P.mem_writing)
		return;
	G_P.mem_to_write = memedit_pending(&G_P.mem_edit);
	if (G_P.mem_to_write == 0) {
		memedit_end(&G_P.mem_edit);
		mem_editing(false);
		G_P.mem_dirty = true;
		mem_title();
		return;
	}
	G_P.mem_written = 0;
	G_P.mem_writing = true;
	memedit_write_start(&G_P.mem_edit);
	mem_title();
}

static void on_mem_undo(lv_event_t *e)
{
	(void)e;
	if (G_P.mem_writing)
		return;
	memedit_end(&G_P.mem_edit);
	mem_editing(false);
	G_P.mem_note[0] = '\0';
	G_P.mem_dirty = true;
	mem_title();
}

static void on_mem_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_P.memory_panel, LV_OBJ_FLAG_HIDDEN);
}

static void build_memory(lv_obj_t *scr)
{
	lv_obj_t *p = ui_panel(scr, C_KEYER_X, C_KEYER_Y, C_KEYER_W, C_KEYER_H, NULL);
	lv_obj_t *t;

	G_P.memory_panel = p;
	G_P.mem_title = ui_text(p, 14, 6, "MEMORY", UI_F_BUTTON, UI_C_PANEL_TITLE);
	t = lv_table_create(p);
	lv_obj_set_pos(t, 10, 30);
	lv_obj_set_size(t, C_KEYER_W - 20, 204);	/* one row less for NAME (2026-12-22) */
	lv_table_set_column_count(t, 4);
	lv_table_set_column_width(t, 0, 56);
	lv_table_set_column_width(t, 1, 140);
	lv_table_set_column_width(t, 2, 90);
	lv_table_set_column_width(t, 3, 236);
	lv_obj_set_style_text_font(t, UI_F_TEXT, LV_PART_ITEMS);
	lv_obj_set_style_pad_ver(t, 3, LV_PART_ITEMS);
	lv_table_set_cell_value(t, 0, 0, "CH");
	lv_table_set_cell_value(t, 0, 1, "FREQUENCY");
	lv_table_set_cell_value(t, 0, 2, "MODE");
	lv_table_set_cell_value(t, 0, 3, "NAME");
	lv_obj_add_event_cb(t, on_mem_pick, LV_EVENT_VALUE_CHANGED, NULL);
	G_P.mem_table = t;

	// The picked channel's name (2026-12-22): Enter or SET NAME writes it, the rest of the
	// channel as the rig holds it. Printable ASCII only, as long as the rig takes
	{
		static char accepted[0x7f - 0x20 + 1];

		for (int c = 0x20; c < 0x7f; c++)
			accepted[c - 0x20] = (char)c;
		ui_text(p, 14, 246, "NAME", UI_F_BUTTON, UI_C_PANEL_TITLE);
		G_P.mem_name = lv_textarea_create(p);
		lv_obj_set_pos(G_P.mem_name, 70, 240);
		lv_obj_set_size(G_P.mem_name, 300, 28);
		lv_textarea_set_one_line(G_P.mem_name, true);
		lv_textarea_set_accepted_chars(G_P.mem_name, accepted);
		lv_textarea_set_max_length(G_P.mem_name, 16);
		lv_obj_set_style_text_font(G_P.mem_name, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_name, 5, 0);
		lv_obj_add_event_cb(G_P.mem_name, on_mem_name, LV_EVENT_READY, NULL);
		G_P.mem_name_btn = panel_button(p, 380, 240, 110, "SET NAME", on_mem_name, NULL);
	}

	// The edit row
	G_P.mem_edit_btn[0] = panel_button(p, 14, 278, 40, LV_SYMBOL_UP, on_mem_edit, (void *)(intptr_t)0);
	G_P.mem_edit_btn[1] = panel_button(p, 58, 278, 40, LV_SYMBOL_DOWN, on_mem_edit, (void *)(intptr_t)1);
	G_P.mem_edit_btn[2] = panel_button(p, 112, 278, 86, "INSERT", on_mem_edit, (void *)(intptr_t)2);
	G_P.mem_edit_btn[3] = panel_button(p, 204, 278, 86, "DELETE", on_mem_edit, (void *)(intptr_t)3);
	G_P.mem_edit_btn[4] = panel_button(p, 304, 278, 120, "WRITE BACK", on_mem_write_back, NULL);
	G_P.mem_edit_btn[5] = panel_button(p, 430, 278, 80, "UNDO", on_mem_undo, NULL);

	panel_button(p, 14, 312, 96, "READ ALL", on_mem_read_all, NULL);
	G_P.mem_direct[0] = panel_button(p, 124, 312, 96, "RECALL", on_mem_recall, NULL);
	G_P.mem_direct[1] = panel_button(p, 234, 312, 96, "WRITE", on_mem_write, NULL);
	G_P.mem_direct[2] = panel_button(p, 344, 312, 96, "CLEAR", on_mem_clear, NULL);
	panel_button(p, 476, 312, 80, "CLOSE", on_mem_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

// Write back: one channel a pass; at the end every channel read again
static void mem_write_step(void)
{
	const uint8_t *raw;
	size_t len;
	int channel;

	if (!G_P.mem_writing)
		return;
	channel = memedit_write_next(&G_P.mem_edit, &raw, &len);
	if (channel >= 0) {
		link_memory_write_raw(channel, raw, len);
		G_P.mem_written++;
		mem_title();
		return;
	}
	G_P.mem_writing = false;
	memedit_end(&G_P.mem_edit);
	mem_editing(false);
	snprintf(G_P.mem_note, sizeof(G_P.mem_note), "%d written, reading back", G_P.mem_written);
	link_memory_read_all();
	G_P.mem_dirty = true;
	mem_title();
}

// The table again when channels were read (or the rig is new), or edited
static void update_memory(const struct link_view *v)
{
	const bool on = v != NULL && v->connected;
	const uint32_t seq = on ? link_memory_seq() : 0;
	int first = 0;
	int count = 0;

	if (lv_obj_has_flag(G_P.memory_panel, LV_OBJ_FLAG_HIDDEN))
		return;
	if (!on && G_P.mem_edit.active) {
		G_P.mem_writing = false;
		memedit_end(&G_P.mem_edit);	/* disconnected: the edits go */
		mem_editing(false);
	}
	mem_write_step();
	if (!on || !link_memory_range(&first, &count))
		count = 0;
	if (count > C_MEM_ROWS_MAX - 1)
		count = C_MEM_ROWS_MAX - 1;
	if (count == G_P.mem_count && first == G_P.mem_first && seq == G_P.mem_seq_shown && G_P.mem_have_range &&
			!G_P.mem_dirty)
		return;
	G_P.mem_first = first;
	G_P.mem_count = count;
	G_P.mem_seq_shown = seq;
	G_P.mem_have_range = true;
	G_P.mem_dirty = false;
	lv_table_set_row_count(G_P.mem_table, (uint32_t)count + 1);
	for (int i = 0; i < count; i++) {
		const uint32_t row = (uint32_t)i + 1;
		const struct radio_memory *edited = memedit_shown(&G_P.mem_edit, i);
		struct radio_memory read;
		const struct radio_memory *m = edited;
		char t[32];

		if (m == NULL && link_memory_get(first + i, &read))
			m = &read;
		snprintf(t, sizeof(t), "%d%s", first + i, memedit_changed(&G_P.mem_edit, i) ? "*" : "");
		lv_table_set_cell_value(G_P.mem_table, row, 0, t);
		if (m == NULL) {
			lv_table_set_cell_value(G_P.mem_table, row, 1, "---");
			lv_table_set_cell_value(G_P.mem_table, row, 2, "");
			lv_table_set_cell_value(G_P.mem_table, row, 3, "");
		} else if (m->empty) {
			lv_table_set_cell_value(G_P.mem_table, row, 1, "(empty)");
			lv_table_set_cell_value(G_P.mem_table, row, 2, "");
			lv_table_set_cell_value(G_P.mem_table, row, 3, "");
		} else {
			const char *mode = ctl_mode_name(link_session() != NULL ? session_rig_def(link_session()) : NULL,
				m->mode_reg);
			char name[64];
			char r1[9];
			size_t k;

			scale_freq_text(m->freq_hz, true, t, sizeof(t));
			lv_table_set_cell_value(G_P.mem_table, row, 1, t);
			lv_table_set_cell_value(G_P.mem_table, row, 2, mode);
			// DV: the repeater (R1) after the name, or alone (2026-12-12)
			snprintf(r1, sizeof(r1), "%s", m->r1);
			for (k = strlen(r1); k > 0 && r1[k - 1] == ' '; k--)
				r1[k - 1] = '\0';
			if (strcmp(mode, "DV") == 0 && r1[0] != '\0')
				snprintf(name, sizeof(name), "%s%s%s", m->name, m->name[0] != '\0' ? "  " : "", r1);
			else
				snprintf(name, sizeof(name), "%s", m->name);
			lv_table_set_cell_value(G_P.mem_table, row, 3, name);
		}
	}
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
	G_P.mem_pick = -1;
	build_keyer(screen);
	build_voice(screen);
	build_setmode(screen);
	build_memory(screen);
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
	if (G_P.memory_panel != NULL)
		update_memory(v);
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

// Opening Memory reads the channels the first time
void ui_panels_memory_toggle(void)
{
	int first;
	int count;
	struct radio_memory m;

	toggle(G_P.memory_panel);
	if (!ui_panels_memory_open())
		return;
	G_P.mem_have_range = false;		/* shown again at the next update */
	if (link_memory_range(&first, &count) && !link_memory_get(first, &m))
		link_memory_read_all();
}

bool ui_panels_memory_open(void)
{
	return G_P.memory_panel != NULL && !lv_obj_has_flag(G_P.memory_panel, LV_OBJ_FLAG_HIDDEN);
}
