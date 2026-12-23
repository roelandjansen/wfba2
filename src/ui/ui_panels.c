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

#include "app/controls.h"	/* ctl_ctcss, ctl_mode_name: the Memory panel's TONE and MODE */
#include "app/link.h"
#include "app/memedit.h"
#include "app/scale.h"
#include "app/log.h"
#include "ui/ui_sdl.h"	/* the Memory window (2026-12-22) */
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_KEYER_X	96
#define C_KEYER_Y	110
#define C_KEYER_W	572
#define C_KEYER_H	354
#define C_MEM_H		384	/* the Memory panel: its field rows (2026-12-22) */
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
	lv_obj_t *mem_name;		/* the picked channel's fields, written together with SET (2026-12-22) */
	lv_obj_t *mem_freq;
	lv_obj_t *mem_mode;
	lv_obj_t *mem_tone;
	lv_obj_t *mem_ctcss;
	int mem_mode_reg[RIG_MAX_MODES];	/* the MODE list's registers, in its order */
	int mem_mode_n;
	char mem_filled_name[RADIO_MEM_NAME_LEN];	/* NAME and FREQ as last filled in: typed over when they differ */
	char mem_filled_freq[32];
	lv_obj_t *mem_name_btn;
	lv_obj_t *mem_edit_btn[4];	/* up, down, INSERT, DELETE: each written at once (2026-12-22) */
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
// empty), DELETE takes it out (the rest one up); each edit is written at once (2026-12-22;
// was kept until WRITE BACK): the changed channels to the rig as they were read (addition
// 68: every field kept), one a pass, then all read again
//

#define C_MEM_ROWS_MAX	128

static void mem_title(void)
{
	char t[96];
	int n = 0;

	if (G_P.mem_title == NULL)
		return;	/* the Memory window closed (2026-12-22) */
	if (G_P.mem_writing)
		snprintf(t, sizeof(t), "MEMORY   writing %d of %d", G_P.mem_written, G_P.mem_to_write);
	else if (G_P.mem_note[0] != '\0')
		snprintf(t, sizeof(t), "MEMORY   %s", G_P.mem_note);
	else if (G_P.mem_edit.active && (n = memedit_pending(&G_P.mem_edit)) > 0)
		snprintf(t, sizeof(t), "MEMORY   channel %d   %d to write", G_P.mem_pick, n);
	else if (G_P.mem_pick >= 0)
		snprintf(t, sizeof(t), "MEMORY   channel %d", G_P.mem_pick);
	else
		snprintf(t, sizeof(t), "MEMORY");
	lv_label_set_text(G_P.mem_title, t);
}

static void mem_editing(bool on)
{
	if (G_P.memory_panel == NULL)
		return;	/* the Memory window closed: opening it sets them */
	for (int i = 0; i < 3; i++)
		lv_obj_set_state(G_P.mem_direct[i], LV_STATE_DISABLED, on);
	{	/* the fields wait while the edit is written */
		lv_obj_t *const f[] = { G_P.mem_name, G_P.mem_freq, G_P.mem_mode, G_P.mem_tone, G_P.mem_ctcss };

		for (size_t k = 0; k < sizeof(f) / sizeof(f[0]); k++)
			lv_obj_set_state(f[k], LV_STATE_DISABLED, on);
	}
	lv_obj_set_state(G_P.mem_name_btn, LV_STATE_DISABLED, on);
}

// The fields under the table (2026-12-22): the picked channel's name, frequency, mode, tone
// type and CTCSS tone as read; SET writes them together (libx6100_app addition 84), so a
// channel is made or changed here without tuning the rig, MW and naming it after

#define C_MEM_TONES	"KEEP\nOFF\nTONE\nTSQL"	/* KEEP: the channel's own (DTCS and others) */

// The MODE list from the rig file, the picked channel's mode selected
static void mem_modes_fill(int reg)
{
	const struct rig_def *def = link_session() != NULL ? session_rig_def(link_session()) : NULL;
	char opts[RIG_MAX_MODES * (RIG_NAME_LEN + 1)];
	size_t n = 0;
	int sel = 0;

	opts[0] = '\0';
	G_P.mem_mode_n = 0;
	for (size_t k = 0; def != NULL && k < def->n_modes && G_P.mem_mode_n < RIG_MAX_MODES; k++) {
		const int w = snprintf(opts + n, sizeof(opts) - n, "%s%s", n > 0 ? "\n" : "", def->modes[k].name);

		if (w < 0 || (size_t)w >= sizeof(opts) - n)
			break;
		n += (size_t)w;
		if (def->modes[k].reg == reg)
			sel = G_P.mem_mode_n;
		G_P.mem_mode_reg[G_P.mem_mode_n++] = def->modes[k].reg;
	}
	lv_dropdown_set_options(G_P.mem_mode, G_P.mem_mode_n > 0 ? opts : "-");
	lv_dropdown_set_selected(G_P.mem_mode, (uint32_t)sel);
}

// The CTCSS list position of a tone (88.5 Hz: 885), the 88.5 Hz one when not listed
static uint32_t mem_ctcss_index(int tenths)
{
	uint32_t at = 8;	/* 88.5 */

	for (size_t k = 0; k < ctl_ctcss_count(); k++)
		if (ctl_ctcss((size_t)k) == tenths)
			at = (uint32_t)k;
	return at;
}

static void mem_fields_fill(void)
{
	struct radio_memory m;
	const int max = link_memory_name_len();
	const bool have = G_P.mem_pick >= 0 && link_memory_get(G_P.mem_pick, &m) && !m.empty;
	char f[32];

	lv_textarea_set_max_length(G_P.mem_name, (uint32_t)(max > 0 ? max : 1));
	lv_textarea_set_text(G_P.mem_name, have ? m.name : "");
	snprintf(G_P.mem_filled_name, sizeof(G_P.mem_filled_name), "%s", have ? m.name : "");
	if (have)
		snprintf(f, sizeof(f), "%u.%06u", (unsigned int)(m.freq_hz / 1000000u), (unsigned int)(m.freq_hz % 1000000u));
	else
		f[0] = '\0';	/* an empty channel: give one */
	lv_textarea_set_text(G_P.mem_freq, f);
	snprintf(G_P.mem_filled_freq, sizeof(G_P.mem_filled_freq), "%s", f);
	mem_modes_fill(have ? m.mode_reg : -1);
	lv_dropdown_set_selected(G_P.mem_tone, !have ? 1 : m.tone_type == 0 ? 1 : m.tone_type == 1 ? 2 :
		m.tone_type == 2 ? 3 : 0);
	lv_dropdown_set_selected(G_P.mem_ctcss,
		mem_ctcss_index(have && m.tone_type == 2 && m.tsql_tenths > 0 ? m.tsql_tenths : have ? m.tone_tenths : 885));
}

// "145.5", "145.500", "145.500.000" (the first dot the MHz point, later ones only for
// reading), "7" MHz; 0 when it is no frequency
static uint64_t mem_parse_mhz(const char *s)
{
	uint64_t mhz = 0;
	uint64_t frac = 0;
	int digits = 0;
	bool point = false;

	for (; *s != '\0'; s++) {
		if (*s == '.') {
			point = true;
			continue;
		}
		if (*s < '0' || *s > '9')
			return 0;
		if (!point) {
			mhz = mhz * 10u + (uint64_t)(*s - '0');
			if (mhz > 100000u)
				return 0;
		} else if (digits < 6) {
			frac = frac * 10u + (uint64_t)(*s - '0');
			digits++;
		}
	}
	for (; digits < 6; digits++)
		frac *= 10u;
	return mhz * 1000000u + frac;
}

// SET (or Enter in NAME / FREQ): the fields written to the picked channel
static void mem_fields_set(void)
{
	struct radio_memory m;
	struct radio_mem_edit e;
	const bool have = G_P.mem_pick >= 0 && link_memory_get(G_P.mem_pick, &m) && !m.empty;
	const uint32_t tone = lv_dropdown_get_selected(G_P.mem_tone);
	const uint32_t mode = lv_dropdown_get_selected(G_P.mem_mode);
	const char *name = lv_textarea_get_text(G_P.mem_name);
	const char *freq = lv_textarea_get_text(G_P.mem_freq);

	memset(&e, 0, sizeof(e));
	e.mode_reg = e.filter = e.data = e.tone_type = e.tone_tenths = e.tsql_tenths = -1;
	if (G_P.mem_pick < 0) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "pick a channel first");
		mem_title();
		return;
	}
	e.freq_hz = mem_parse_mhz(freq);
	if (freq[0] != '\0' && e.freq_hz == 0) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "FREQ in MHz, as 145.500 or 7.074");
		mem_title();
		return;
	}
	if (!have && e.freq_hz == 0) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d is empty: give it a FREQ", G_P.mem_pick);
		mem_title();
		return;
	}
	if ((int)mode < G_P.mem_mode_n)
		e.mode_reg = G_P.mem_mode_reg[mode];
	if (!have) {	/* a new channel: filter 1, no data mode */
		e.filter = 1;
		e.data = 0;
	} else if (e.mode_reg != m.mode_reg) {
		e.data = 0;	/* another mode: no data mode carried over */
	}
	if (tone >= 1) {	/* OFF, TONE, TSQL; KEEP leaves the channel's own */
		const int t = ctl_ctcss((size_t)lv_dropdown_get_selected(G_P.mem_ctcss));

		e.tone_type = (int)tone - 1;
		if (e.tone_type > 0 && t > 0)
			e.tone_tenths = e.tsql_tenths = t;	/* the one tone for TONE and TSQL */
	}
	if (link_memory_name_len() > 0) {
		e.set_name = true;
		snprintf(e.name, sizeof(e.name), "%s", name);
	}
	if (link_memory_edit(G_P.mem_pick, &e) == 0) {
		// What was typed is the channel now: the read-back may fill the fields again
		snprintf(G_P.mem_filled_name, sizeof(G_P.mem_filled_name), "%s", name);
		snprintf(G_P.mem_filled_freq, sizeof(G_P.mem_filled_freq), "%s", freq);
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d set", G_P.mem_pick);
	} else {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "channel %d: not sent", G_P.mem_pick);
	}
	mem_title();
}

static void on_mem_set(lv_event_t *e)
{
	(void)e;
	mem_fields_set();
}

// The picked row grey, its text white (2026-12-22: the pick showed only on the title line)
#define C_MEM_PICK_BG	0x505050

static void on_mem_table_draw(lv_event_t *e)
{
	lv_draw_task_t *dt = lv_event_get_draw_task(e);
	const lv_draw_dsc_base_t *base = lv_draw_task_get_draw_dsc(dt);

	if (base == NULL || base->part != LV_PART_ITEMS || G_P.mem_pick < 0 ||
			(int)base->id1 != G_P.mem_pick - G_P.mem_first + 1)
		return;
	if (lv_draw_task_get_type(dt) == LV_DRAW_TASK_TYPE_FILL) {
		lv_draw_fill_dsc_t *f = lv_draw_task_get_fill_dsc(dt);

		f->color = lv_color_hex(C_MEM_PICK_BG);
		f->opa = LV_OPA_COVER;
	} else if (lv_draw_task_get_type(dt) == LV_DRAW_TASK_TYPE_LABEL) {
		lv_draw_label_dsc_t *l = lv_draw_task_get_label_dsc(dt);

		l->color = lv_color_hex(0xffffff);
	}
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
	lv_obj_invalidate(G_P.mem_table);	/* the grey row moves */
	mem_fields_fill();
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

// The editor from the channels as read, at the first edit; false (and why, in the title and
// the log) when it cannot start
static bool mem_edit_on(void)
{
	int first;
	int count;
	int unread = 0;
	int first_unread = -1;
	struct radio_memory m;

	if (G_P.mem_writing) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "still writing the last edit");
		mem_title();
		return false;
	}
	if (G_P.mem_edit.active)
		return true;
	if (!link_memory_range(&first, &count)) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "no memory channels on this rig");
		mem_title();
		return false;
	}
	if (count > MEMEDIT_MAX)
		count = MEMEDIT_MAX;
	// 2026-12-22: which channel is missing said (it was "READ ALL first" only)
	for (int i = 0; i < count; i++)
		if (!link_memory_get(first + i, &m) || !m.valid || m.raw_len == 0) {
			if (first_unread < 0)
				first_unread = first + i;
			unread++;
		}
	if (unread > 0 || !memedit_begin(&G_P.mem_edit, first, count, link_memory_get)) {
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "%d channels not read (first %d): READ ALL", unread,
			first_unread);
		log_msg("memory edit: %d of %d channels not read yet (first %d)", unread, count, first_unread);
		mem_title();
		return false;
	}
	mem_editing(true);
	return true;
}

// The edits go to the rig at once (2026-12-22): they were kept until WRITE BACK, and
// meanwhile RECALL / WRITE / CLEAR and the fields stood grey (the user took it for broken)
static void on_mem_write_back(lv_event_t *e);

static void on_mem_edit(lv_event_t *e)
{
	static const char *const C_OPS[] = { "UP", "DOWN", "INSERT", "DELETE" };
	const int op = (int)(intptr_t)lv_event_get_user_data(e);
	const int pos = G_P.mem_pick - G_P.mem_first;
	const int picked = G_P.mem_pick;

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
		break;
	case 2:
		if (!memedit_insert(&G_P.mem_edit, pos))
			snprintf(G_P.mem_note, sizeof(G_P.mem_note), "INSERT: the last channel is used");
		break;
	default:
		memedit_delete(&G_P.mem_edit, pos);
		break;
	}
	log_msg("memory %s at channel %d: %d channels to write", C_OPS[op & 3], picked,
		memedit_pending(&G_P.mem_edit));
	if (G_P.mem_note[0] == '\0' && memedit_pending(&G_P.mem_edit) == 0)	/* 2026-12-22: it was silent */
		snprintf(G_P.mem_note, sizeof(G_P.mem_note), "%s channel %d: nothing changes (empty after it)",
			C_OPS[op & 3], picked);
	G_P.mem_dirty = true;
	mem_title();
	on_mem_write_back(NULL);	/* at once: grey only while the rig is written */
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

//
// The Memory window (2026-12-22): the panel on a window of its own, so it can go anywhere on
// the screen, off the main window; its place is kept as the other windows' (main.c). CLOSE
// asks main.c, which closes it outside the window's own event
//

static struct {
	bool open;
	bool close_req;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	lv_indev_t *kbd;
	lv_group_t *group;
} G_MW;

static void on_mem_close(lv_event_t *e)
{
	(void)e;
	G_MW.close_req = true;
}

// The Memory window's dropdowns open upward, over the table (2026-12-22: down they had the
// 80 pixels under the row, the window's edge; CW and the rest took scrolling). LVGL weighs
// the room by the main window's height (LV_VER_RES, the default display), so it turned them
// down again: the list is put above here once open (READY), as tall as the room there
static void mem_dropdown_place(void *ud)
{
	lv_obj_t *dd = ud;
	lv_obj_t *list = lv_obj_is_valid(dd) ? lv_dropdown_get_list(dd) : NULL;	/* the window may have closed */
	lv_area_t a;
	int32_t room;

	if (list == NULL || !lv_dropdown_is_open(dd))
		return;
	lv_obj_update_layout(dd);
	lv_obj_get_coords(dd, &a);
	room = a.y1 - 4;
	lv_obj_set_height(list, LV_SIZE_CONTENT);
	lv_obj_set_style_max_height(list, room > 40 ? room : 40, 0);
	lv_obj_update_layout(list);
	lv_obj_align_to(list, dd, LV_ALIGN_OUT_TOP_LEFT, 0, 0);
}

// READY comes before LVGL places the list: placed after it, at the next timer pass
static void on_mem_dropdown_open(lv_event_t *e)
{
	lv_async_call(mem_dropdown_place, lv_event_get_target(e));
}

static void mem_dropdown_up(lv_obj_t *dd)
{
	lv_dropdown_set_dir(dd, LV_DIR_TOP);
	lv_dropdown_set_symbol(dd, LV_SYMBOL_UP);
	lv_obj_add_event_cb(dd, on_mem_dropdown_open, LV_EVENT_READY, NULL);
}

static void build_memory(lv_obj_t *scr)
{
	lv_obj_t *p = ui_panel(scr, 0, 0, C_KEYER_W, C_MEM_H, NULL);	/* the whole Memory window (2026-12-22) */
	lv_obj_t *t;

	G_P.memory_panel = p;
	// The whole window: nothing to scroll (2026-12-22: a scroll bar stood along its right edge)
	lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_scrollbar_mode(p, LV_SCROLLBAR_MODE_OFF);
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
	lv_obj_add_flag(t, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);	/* the picked row grey */
	lv_obj_add_event_cb(t, on_mem_table_draw, LV_EVENT_DRAW_TASK_ADDED, NULL);
	G_P.mem_table = t;

	// The picked channel's fields (2026-12-22): NAME and FREQ (MHz), MODE, TONE and its CTCSS
	// frequency; SET (or Enter in NAME / FREQ) writes them together, the rest of the channel as
	// the rig holds it; an empty channel is made. Fixed places, nothing moves with the content
	{
		static char accepted[0x7f - 0x20 + 1];
		char tones[64 * 8];
		size_t n = 0;

		for (int c = 0x20; c < 0x7f; c++)
			accepted[c - 0x20] = (char)c;
		ui_text(p, 14, 246, "NAME", UI_F_BUTTON, UI_C_PANEL_TITLE);
		G_P.mem_name = lv_textarea_create(p);
		lv_obj_set_pos(G_P.mem_name, 70, 240);
		lv_obj_set_size(G_P.mem_name, 230, 28);
		lv_textarea_set_one_line(G_P.mem_name, true);
		lv_textarea_set_accepted_chars(G_P.mem_name, accepted);
		lv_textarea_set_max_length(G_P.mem_name, 16);
		lv_obj_set_style_text_font(G_P.mem_name, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_name, 5, 0);
		lv_obj_add_event_cb(G_P.mem_name, on_mem_set, LV_EVENT_READY, NULL);

		ui_text(p, 314, 246, "FREQ", UI_F_BUTTON, UI_C_PANEL_TITLE);
		G_P.mem_freq = lv_textarea_create(p);
		lv_obj_set_pos(G_P.mem_freq, 370, 240);
		lv_obj_set_size(G_P.mem_freq, 186, 28);
		lv_textarea_set_one_line(G_P.mem_freq, true);
		lv_textarea_set_accepted_chars(G_P.mem_freq, "0123456789.");
		lv_textarea_set_max_length(G_P.mem_freq, 14);
		lv_textarea_set_placeholder_text(G_P.mem_freq, "MHz");
		lv_obj_set_style_text_font(G_P.mem_freq, UI_F_TEXT, 0);
		lv_obj_set_style_text_align(G_P.mem_freq, LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_freq, 5, 0);
		lv_obj_add_event_cb(G_P.mem_freq, on_mem_set, LV_EVENT_READY, NULL);

		ui_text(p, 14, 280, "MODE", UI_F_BUTTON, UI_C_PANEL_TITLE);
		G_P.mem_mode = lv_dropdown_create(p);
		lv_obj_set_pos(G_P.mem_mode, 70, 274);
		lv_obj_set_size(G_P.mem_mode, 110, 28);
		lv_obj_set_style_text_font(G_P.mem_mode, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_mode, 4, 0);
		lv_dropdown_set_options(G_P.mem_mode, "-");
		mem_dropdown_up(G_P.mem_mode);

		ui_text(p, 194, 280, "TONE", UI_F_BUTTON, UI_C_PANEL_TITLE);
		G_P.mem_tone = lv_dropdown_create(p);
		lv_obj_set_pos(G_P.mem_tone, 250, 274);
		lv_obj_set_size(G_P.mem_tone, 90, 28);
		lv_obj_set_style_text_font(G_P.mem_tone, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_tone, 4, 0);
		lv_dropdown_set_options(G_P.mem_tone, C_MEM_TONES);
		lv_dropdown_set_selected(G_P.mem_tone, 1);
		mem_dropdown_up(G_P.mem_tone);

		tones[0] = '\0';
		for (size_t k = 0; k < ctl_ctcss_count(); k++) {
			const int tt = ctl_ctcss(k);
			const int w = snprintf(tones + n, sizeof(tones) - n, "%s%d.%d", k > 0 ? "\n" : "", tt / 10, tt % 10);

			if (w < 0 || (size_t)w >= sizeof(tones) - n)
				break;
			n += (size_t)w;
		}
		G_P.mem_ctcss = lv_dropdown_create(p);
		lv_obj_set_pos(G_P.mem_ctcss, 346, 274);
		lv_obj_set_size(G_P.mem_ctcss, 100, 28);
		lv_obj_set_style_text_font(G_P.mem_ctcss, UI_F_TEXT, 0);
		lv_obj_set_style_pad_ver(G_P.mem_ctcss, 4, 0);
		lv_dropdown_set_options(G_P.mem_ctcss, tones);
		lv_dropdown_set_selected(G_P.mem_ctcss, mem_ctcss_index(885));
		mem_dropdown_up(G_P.mem_ctcss);

		G_P.mem_name_btn = panel_button(p, 460, 274, 96, "SET", on_mem_set, NULL);
	}

	// The edit row
	G_P.mem_edit_btn[0] = panel_button(p, 14, 312, 40, LV_SYMBOL_UP, on_mem_edit, (void *)(intptr_t)0);
	G_P.mem_edit_btn[1] = panel_button(p, 58, 312, 40, LV_SYMBOL_DOWN, on_mem_edit, (void *)(intptr_t)1);
	G_P.mem_edit_btn[2] = panel_button(p, 112, 312, 86, "INSERT", on_mem_edit, (void *)(intptr_t)2);
	G_P.mem_edit_btn[3] = panel_button(p, 204, 312, 86, "DELETE", on_mem_edit, (void *)(intptr_t)3);

	panel_button(p, 14, 346, 96, "READ ALL", on_mem_read_all, NULL);
	G_P.mem_direct[0] = panel_button(p, 124, 346, 96, "RECALL", on_mem_recall, NULL);
	G_P.mem_direct[1] = panel_button(p, 234, 346, 96, "WRITE", on_mem_write, NULL);
	G_P.mem_direct[2] = panel_button(p, 344, 346, 96, "CLEAR", on_mem_clear, NULL);
	panel_button(p, 476, 346, 80, "CLOSE", on_mem_close, NULL);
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
		if (link_memory_write_raw(channel, raw, len) != 0)	/* 2026-12-22: said, was ignored */
			log_msg("memory %d: %s not sent", channel, raw == NULL ? "clear" : "write");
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

	// The fields after the picked channel as the table now has it (2026-12-22: after a DELETE
	// they still showed the channel that went), not over what was typed into NAME or FREQ
	if (strcmp(lv_textarea_get_text(G_P.mem_name), G_P.mem_filled_name) == 0 &&
			strcmp(lv_textarea_get_text(G_P.mem_freq), G_P.mem_filled_freq) == 0)
		mem_fields_fill();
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
	/* Memory: a window of its own, opened from main.c (2026-12-22) */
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
	else
		mem_write_step();	/* an edit being written goes on with the window closed */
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

// The Memory window's display scales with the window (ui_sdl); the layout stays
static void mem_window_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)w;
	(void)h;
	(void)user;
}

static bool mem_window_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G_MW.open)
		return true;
	memset(&G_MW, 0, sizeof(G_MW));
	G_MW.disp = lv_sdl_window_create(C_KEYER_W, C_MEM_H);
	if (G_MW.disp == NULL)
		return false;
	G_MW.open = true;
	lv_sdl_window_set_title(G_MW.disp, "Memory");
	ui_sdl_scalable(G_MW.disp, C_KEYER_W, C_MEM_H, mem_window_fit, NULL);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G_MW.disp));
	G_MW.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

	// Its own pointer and keyboard (NAME and FREQ are typed into), as the CW decoder window
	G_MW.mouse = lv_sdl_mouse_create();
	if (G_MW.mouse != NULL)
		lv_indev_set_display(G_MW.mouse, G_MW.disp);
	G_MW.group = lv_group_create();
	G_MW.kbd = lv_sdl_keyboard_create();
	if (G_MW.kbd != NULL) {
		lv_indev_set_display(G_MW.kbd, G_MW.disp);
		lv_indev_set_group(G_MW.kbd, G_MW.group);
	}

	scr = lv_display_get_screen_active(G_MW.disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_PANEL_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	build_memory(scr);
	lv_group_add_obj(G_MW.group, G_P.mem_name);
	lv_group_add_obj(G_MW.group, G_P.mem_freq);
	if (G_P.mem_edit.active)	/* an edit still being written */
		mem_editing(true);
	G_P.mem_have_range = false;	/* the table at the next update */
	mem_fields_fill();
	mem_title();
	return true;
}

void ui_panels_memory_close(void)
{
	if (!G_MW.open)
		return;
	if (G_MW.mouse != NULL)
		lv_indev_delete(G_MW.mouse);
	if (G_MW.kbd != NULL)
		lv_indev_delete(G_MW.kbd);
	if (G_MW.group != NULL)
		lv_group_delete(G_MW.group);
	ui_sdl_forget(G_MW.disp);
	lv_display_delete(G_MW.disp);	/* the SDL window and its widgets go with it */
	memset(&G_MW, 0, sizeof(G_MW));

	// No widget left to point at; the channel picked, the edit and the table cache stay
	G_P.memory_panel = NULL;
	G_P.mem_title = NULL;
	G_P.mem_table = NULL;
	G_P.mem_name = NULL;
	G_P.mem_freq = NULL;
	G_P.mem_mode = NULL;
	G_P.mem_tone = NULL;
	G_P.mem_ctcss = NULL;
	G_P.mem_name_btn = NULL;
	memset(G_P.mem_edit_btn, 0, sizeof(G_P.mem_edit_btn));
	memset(G_P.mem_direct, 0, sizeof(G_P.mem_direct));
}

// Opening Memory reads the channels the first time; called from the main loop (main.c)
void ui_panels_memory_toggle(void)
{
	int first;
	int count;
	struct radio_memory m;

	if (G_MW.open) {
		ui_panels_memory_close();
		return;
	}
	if (!mem_window_open())
		return;
	if (link_memory_range(&first, &count) && !link_memory_get(first, &m))
		link_memory_read_all();
}

bool ui_panels_memory_open(void)
{
	return G_MW.open;
}

bool ui_panels_memory_take_close(void)
{
	const bool req = G_MW.open && G_MW.close_req;

	G_MW.close_req = false;
	return req;
}

bool ui_panels_memory_window(uint32_t sdl_window_id)
{
	return G_MW.open && sdl_window_id != 0 && sdl_window_id == G_MW.win_id;
}

bool ui_panels_memory_position(int *x, int *y)
{
	SDL_Window *sw = G_MW.open ? SDL_GetWindowFromID(G_MW.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_panels_memory_size(int *w, int *h)
{
	if (!G_MW.open)
		return false;
	ui_sdl_get_size(G_MW.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_panels_memory_place(int x, int y, int w, int h)
{
	SDL_Window *sw = G_MW.open ? SDL_GetWindowFromID(G_MW.win_id) : NULL;

	if (sw == NULL)
		return;
	SDL_SetWindowPosition(sw, x, y);
	ui_sdl_set_size(G_MW.disp, w, h);
}
