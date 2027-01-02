// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window, laid out as RS-BA1 v2. Coordinates follow the RS-BA1
// screenshot (IC-7610): menu 0-20, toolbar 20-90, body 90-740, status 740-760.
//
// Controls: each button or slider that stands for a rig value is bound to a
// control (app/controls.h) and a receiver: the selected one (the left column, the
// MODE and BAND keys), MAIN or SUB (the FILTER panel and the gain panels) or the
// rig. A press steps the control through the link; every poll shows the rig's
// value again (LEDs, slider positions, the LCD tags). Keys the rig has no command for
// (memo pad, VSC, GROUP) are drawn disabled.
//

#include "ui/ui_main.h"

#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app/controls.h"
#include "app/log.h"
#include "core/rig.h"	/* rig_rx_busy: the RX lamp */
#include "app/scale.h"
#include "core/dv.h"
#include "core/dv_card.h"
#include "ui/ui_about.h"
#include "ui/ui_arc.h"
#include "ui/ui_ascope.h"
#include "ui/ui_audio.h"
#include "ui/ui_cwdec.h"
#include "ui/ui_c4fm.h"
#include "ui/ui_fdv.h"
#include "core/c4fm.h"
#include "core/fdv.h"
#include "ui/ui_dstar.h"
#include "ui/ui_panels.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_MENU_H	20
#define C_MENU_COUNT	4		/* File, View, Option, Help */
#define C_TOOLBAR_Y	20
#define C_TOOLBAR_H	70
#define C_BODY_Y	90
#define C_BODY_H	650
#define C_STATUS_Y	740
#define C_STATUS_H	20

#define C_LCD_X		100
#define C_LCD_Y		2
#define C_LCD_W		664
#define C_LCD_H		366
#define C_SUB_X		340		/* SUB half of the LCD */
#define C_ARC_W		234		/* the arc meters: width, places (under MEMO, GROUP hidden) */
#define C_ARC_Y		232		/* clear of MEMO's border (ends at 230); 232 + 133 high: the LCD's 366 */
#define C_ARC_X_MAIN	34
#define C_ARC_X_SUB	(C_SUB_X + 46)

#define C_METER_TICKS	60
#define C_BINDS		64
#define C_DIALS		3		/* MAIN, SUB, RIT */
#define C_DIAL_RIT	2

enum bind_rx {
	B_ACTIVE,		/* the selected receiver */
	B_MAIN,
	B_SUB,
	B_RIG
};

struct bind {
	lv_obj_t *obj;
	enum ctl_id id;
	enum bind_rx rx;
	bool slider;
};

struct rx_lcd {
	lv_obj_t *freq;
	lv_obj_t *mode;
	lv_obj_t *filter;
	lv_obj_t *step;
	lv_obj_t *bw;
	lv_obj_t *sft;
	lv_obj_t *ant;
	lv_obj_t *pamp;
	lv_obj_t *att;
	lv_obj_t *notch;
	lv_obj_t *agc;
	lv_obj_t *nb;
	lv_obj_t *nr;
	lv_obj_t *vsc;
	lv_obj_t *ovf;		/* OVF (2026-12-24): the rig's ADC overflow, held 2 s, in the active half */
	bool ovf_lit;
	lv_obj_t *memo;		/* the memory channel and its name */
	lv_obj_t *group_tag;		/* GROUP row: hidden with the arc meters (they take its place) */
	lv_obj_t *group_val;
};

struct ui_main {
	const struct ui_main_events *ev;

	//
	// Toolbar
	//
	lv_obj_t *tool_connect_tile;
	lv_obj_t *tool_cw;		/* the toolbar CW tile: its drop-down opens under it */
	lv_obj_t *tool_remote;		/* the toolbar Remote tile: the rig on / off */
	lv_obj_t *tool_remote_text;
	bool rig_on;			/* connected and the rig answering (its rig file in) */
	uint32_t remote_confirm;	/* lv tick of the first click to standby, 0 none */
	bool power_on_sent;		/* switched on from Remote: "switching on" until the rig answers */
	lv_obj_t *tool_scope_tile[2];
	lv_obj_t *tool_ascope_tile;	/* Scope(Audio) */
	lv_obj_t *tool_dstar_tile;	/* D-STAR: rigs with D-STAR call signs (2026-12-10) */
	lv_obj_t *tool_dstar_cap;
	lv_obj_t *tool_fdv_tile;	/* FreeDV: the FreeDV (RADE) window, wfba2 built with RADE (2026-12-24) */
	lv_obj_t *tool_fdv_cap;
	int tool_fdv_state;		/* caption colour shown: 0 off, 1 receiving, 2 transmitting, -1 none yet */
	lv_obj_t *tool_c4fm_tile;	/* C4FM: the C4FM window (2027-01-02) */
	lv_obj_t *tool_c4fm_cap;
	int tool_c4fm_state;		/* 0 off, 1 receiving, 2 a signal, -1 none yet */
	bool scope_open[2];		/* the scope windows, for View */

	// Menu bar: the titles, the open menu (-1 none) and the click catcher under it
	lv_obj_t *menu_title[C_MENU_COUNT];
	lv_obj_t *menu_catcher;

	// The page (the body, centred) and the bars across the window (ui_main_fit)
	lv_obj_t *page;
	lv_obj_t *menubar;
	lv_obj_t *toolbar;
	lv_obj_t *statusbar;
	int menu_open;
	lv_obj_t *tool_connect_text;
	lv_obj_t *tool_scope_cap[2];	/* "Scope(MAIN)" / "Scope(SUB)"; one "Scope" for one receiver */
	lv_obj_t *tool_ascope_cap;
	lv_obj_t *po_lbl[5];		/* the Po scale under S: 0 10 25 50 and the full power */
	lv_obj_t *pwr_val;		/* by RF POWER: the setting in % and the W it gives */
	lv_obj_t *rx_gain;		/* RX GAIN: the gain after AF in dB, 0-24 (2026-12-12) */
	lv_obj_t *rx_gain_val;
	lv_obj_t *pitch;		/* CW PITCH and its readout in Hz (2026-12-12) */
	lv_obj_t *pitch_val;
	lv_obj_t *tool_tail[3];		/* Set Mode, Connect Set, Exit: one tile left with one Scope */
	lv_obj_t *tool_tail_cap[3];

	// The body: rebuilt for the rig in use (two receivers or one). In the one-receiver
	// layout the SUB parts go to the hidden sink, so every pointer stays good
	lv_obj_t *body;
	lv_obj_t *sink;
	bool single;
	bool no_sub_scope;	/* one receiver, or one scope MAIN or SUB (IC-9700, IC-7110): no Scope(SUB) */
	int layout_model;		/* the rig the body was built for, -1 none */
	lv_obj_t *dup_tag;		/* DUP- / DUP+ (one receiver) */
	lv_obj_t *tone_tag;		/* TONE / TSQL / DTCS on the LCD (one receiver) */
	lv_obj_t *btn_split;		/* one receiver: SPLIT and DUP from Split/Duplex */
	lv_obj_t *btn_dup;
	int split_v;			/* Split/Duplex as last read (ui_main_update) */

	//
	// D-STAR caller card (2026-12-16): over the LCD, as the IC-9700's RX pop-up and
	// libx6100_app's card (core dv_card); the D-STAR window need not be open
	//
	lv_obj_t *dvc;
	lv_obj_t *dvc_call;
	lv_obj_t *dvc_st;
	lv_obj_t *dvc_body;
	lv_obj_t *dvc_tx;
	lv_obj_t *dvc_rpt;
	dv_card_timer_t dvc_timer;
	const char *my_locator;		/* distance and bearing when the rig has no position */

	//
	// LCD
	//
	lv_obj_t *lcd;
	lv_obj_t *model;
	struct rx_lcd rx[2];
	lv_obj_t *tx_lamp;
	lv_obj_t *rx_lamp;
	lv_obj_t *rit_tag;
	uint32_t ovf_seen;		/* lv_tick_get() an overflow was last read (OVF held 2 s), 0 never */
	lv_obj_t *rit_hz_tag;	/* the RIT / dTX offset, kHz, above RIT and dTX */
	lv_obj_t *dtx_tag;
	lv_obj_t *dualw_tag;
	lv_obj_t *split_tag;
	lv_obj_t *tbw_tag;
	lv_obj_t *bkin_tag;
	lv_obj_t *supply;		/* Vd / Id in the LCD's bottom row (2026-12-13) */

	// Meters: the bar layer or the arc layer (Option > Arc meter)
	lv_obj_t *meter_bars;
	lv_obj_t *meter_arcs;
	struct ui_arc *arc[2];
	bool meter_arc;

	//
	// S meters (MAIN, SUB): tick rows, lit count shown
	//
	lv_obj_t *s_ticks[2][C_METER_TICKS];
	int s_lit[2];

	//
	// TX (phase 5): ALC, COMP, SWR rows; TRANSMIT; the MIC SET panel
	//
	lv_obj_t *tx_ticks[3][C_METER_TICKS];
	int tx_lit[3];
	lv_obj_t *btn_transmit;
	bool ptt;
	lv_obj_t *mic_panel;
	lv_obj_t *entry_panel;		/* split TX frequency / duplex offset typed in (2026-12-06) */
	lv_obj_t *entry_title;
	lv_obj_t *entry_text;
	bool entry_offset;		/* the offset, else the split TX frequency */
	lv_obj_t *finp_panel;		/* F-INP: a frequency typed on a pad (2026-12-11) */
	lv_obj_t *finp_title;
	lv_obj_t *finp_text;
	lv_obj_t *btn_finp;
	bool long_pressed;		/* a long press on SPLIT / DUP: no click after it */
	lv_obj_t *reg_panel;		/* a band's three stacking registers (2026-12-08) */
	lv_obj_t *reg_title;
	lv_obj_t *reg_btn[3];
	int reg_bsr;
	struct radio_band_stack reg[3];
	bool band_long;			/* a long press on a BAND key: no band change after it */
	lv_obj_t *mic_level;
	lv_obj_t *mic_level_text;
	lv_obj_t *mic_tone;

	//
	// Dials: MAIN (big), SUB (lower right), RIT; angle in degrees, drag in progress
	//
	lv_obj_t *dial[C_DIALS];
	int32_t dial_angle[C_DIALS];
	float drag_last[C_DIALS];
	float drag_acc[C_DIALS];
	bool one_hz;
	lv_obj_t *btn_1hz;

	//
	// Bound controls and the buttons that act without a value
	//
	struct bind binds[C_BINDS];
	size_t nbinds;
	lv_obj_t *btn_select[2];	/* VFO MAIN / SUB */
	lv_obj_t *btn_pbt_clr[2];
	lv_obj_t *btn_tone;		/* TONE: OFF / TONE / TSQL of the selected receiver, FM only */
	lv_obj_t *local_af[2];		/* AF, MUTE: wfba2's own level per receiver */
	lv_obj_t *local_mute[2];
	lv_obj_t *btn_apf[2];		/* CW only, as on the rig */
	lv_obj_t *btn_tpf[2];		/* RTTY only */
	lv_obj_t *btn_vsc;		/* the selected receiver's; SSB, AM and FM only */
	lv_obj_t *btn_mode[7];		/* SSB, CW, RTTY, PSK, AM, FM (DV): the selected receiver's blue */
	size_t n_mode_keys;
	int active;			/* the selected receiver: 0 MAIN, 1 SUB */
	int mem_channel;		/* the rig's memory channel, -1 unknown (0 is a channel: MemStart 0) */
	lv_obj_t *btn_group[2];	/* GROUP down / up: rigs with Memory Group (addition 60) */
	bool connected;

	//
	// Status bar
	//
	lv_obj_t *status;
	char profile[64];		/* the connection Connect uses, shown while disconnected */
	lv_obj_t *clock;		/* the status bar's clock: UTC and local time, ISO 8601 */
	int32_t clock_w;
	time_t clock_sec;		/* the second shown */
	lv_obj_t *net;			/* rx latency / rtt / loss (wfview's line), left of the clock */
	int32_t net_w;
	int32_t bar_w;		/* the status bar's width (the window's), 0 the design width */
	bool net_shown;		/* the network figures shown: the status text stops before them */
};

static struct ui_main G_UI;

//
// Event glue
//

static void on_connect(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->connect_toggle != NULL)
		G_UI.ev->connect_toggle();
}

static void on_scope(lv_event_t *e)
{
	const int main_sub = (int)(intptr_t)lv_event_get_user_data(e);

	if (G_UI.ev != NULL && G_UI.ev->scope_toggle != NULL)
		G_UI.ev->scope_toggle(main_sub);
}

static void on_ascope(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->ascope_toggle != NULL)
		G_UI.ev->ascope_toggle();
}

static void on_voice(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->voice_toggle != NULL)
		G_UI.ev->voice_toggle();
}

static void cw_menu_open(void);	/* below, with the menus */
static void menu_close(void);

// Toolbar CW: its drop-down (memories, CW Keyer, CW Decoder), or closed again
static void on_keyer(lv_event_t *e)
{
	(void)e;
	if (G_UI.menu_open == C_MENU_COUNT)
		menu_close();
	else
		cw_menu_open();
}

static void on_setmode(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->setmode_toggle != NULL)
		G_UI.ev->setmode_toggle();
}

//
// MEMORY keys: MEMO down / up select the next channel, MW writes the selected
// receiver's VFO into the channel, M-CLR clears it
//

// The channel MW / M-CLR act on, -1 none (2026-12-22: 0 meant none, but the IC-705 and
// IC-7110 have a channel 0 (MemStart 0): with the MEMO on it, MW and M-CLR did nothing)
static int memo_channel(void)
{
	int first;
	int count;

	if (!link_memory_range(&first, &count))
		return -1;
	return G_UI.mem_channel >= first && G_UI.mem_channel < first + count ? G_UI.mem_channel : first;
}

static void on_memo_step(lv_event_t *e)
{
	const int dir = (int)(intptr_t)lv_event_get_user_data(e);
	int first;
	int count;
	int ch;

	if (!link_memory_range(&first, &count))
		return;
	ch = memo_channel() + dir;
	if (ch < first)
		ch = first + count - 1;
	if (ch >= first + count)
		ch = first;
	link_memory_select(ch);
	link_memory_read(ch);
}

// GROUP down / up (libx6100_app addition 60): the IC-705 / 905's memory groups 00-99
static void on_group_step(lv_event_t *e)
{
	link_memory_group_step((int)(intptr_t)lv_event_get_user_data(e));
}

// MP-W (user data 1) / MP-R (0): the memo pads of the selected receiver
static void on_memo_pad(lv_event_t *e)
{
	const bool write = (intptr_t)lv_event_get_user_data(e) != 0;

	if (G_UI.connected && G_UI.ev != NULL && G_UI.ev->memo_pad != NULL)
		G_UI.ev->memo_pad(G_UI.active, write);
}

static void on_mw(lv_event_t *e)
{
	(void)e;
	if (memo_channel() >= 0)
		link_memory_write(memo_channel());
}

static void on_mclr(lv_event_t *e)
{
	(void)e;
	if (memo_channel() >= 0)
		link_memory_clear(memo_channel());
}

static void on_memory(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->memory_toggle != NULL)
		G_UI.ev->memory_toggle();
}

static void on_connect_set(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->connect_set != NULL)
		G_UI.ev->connect_set();
}

static void on_quit(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->quit != NULL)
		G_UI.ev->quit();
}

//
// Bound controls
//

static int bind_receiver(const struct bind *b)
{
	switch (b->rx) {
	case B_ACTIVE:
		return G_UI.active;
	case B_SUB:
		return 1;
	case B_MAIN:
	case B_RIG:
	default:
		return 0;
	}
}

static void on_bind_click(lv_event_t *e)
{
	const size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (G_UI.long_pressed) {	/* the release after a long press (ANT: RX-ANT) */
		G_UI.long_pressed = false;
		return;
	}
	if (i < G_UI.nbinds)
		link_control_press(G_UI.binds[i].id, bind_receiver(&G_UI.binds[i]));
}

static void on_bind_slider(lv_event_t *e)
{
	const size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (i < G_UI.nbinds)
		link_control_set(G_UI.binds[i].id, bind_receiver(&G_UI.binds[i]),
			(int)lv_slider_get_value(G_UI.binds[i].obj));
}

static lv_obj_t *bind(lv_obj_t *obj, enum ctl_id id, enum bind_rx rx)
{
	const bool slider = lv_obj_check_type(obj, &lv_slider_class);
	struct bind *b;

	if (G_UI.nbinds >= C_BINDS)
		return obj;
	b = &G_UI.binds[G_UI.nbinds];
	b->obj = obj;
	b->id = id;
	b->rx = rx;
	b->slider = slider;
	if (slider)
		lv_obj_add_event_cb(obj, on_bind_slider, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)G_UI.nbinds);
	else
		ui_button_on_click(obj, on_bind_click, (void *)(uintptr_t)G_UI.nbinds);
	G_UI.nbinds++;
	return obj;
}

// A key the rig has no command for: shown as on RS-BA1, not usable
static lv_obj_t *later(lv_obj_t *obj)
{
	lv_obj_add_state(obj, LV_STATE_DISABLED);
	return obj;
}

static void update_binds(const struct radio_state *st)
{
	for (size_t i = 0; i < G_UI.nbinds; i++) {
		const struct bind *b = &G_UI.binds[i];
		int v = 0;
		const bool have = G_UI.connected && ctl_get(st, b->id, bind_receiver(b), &v);

		// A command the rig's file lacks (DIGI-SEL on the IC-705): dim, as RS-BA1. APF and
		// TPF are dimmed with their mode further on: set here as well they went enabled and
		// disabled again on every update, and each disable resets LVGL's pointer, so a
		// dial being dragged lost its turn every few steps (only MAIN's long drags got
		// a step through, 2026-11-29)
		if (b->id != CTL_APF && b->id != CTL_TPF && b->id != CTL_VSC)
			lv_obj_set_state(b->obj, LV_STATE_DISABLED, G_UI.connected && (!link_has(b->id) ||
				(b->id == CTL_ATT && link_att_na(bind_receiver(b)))));	/* IC-705 above 4 m */

		if (b->slider) {
			// Not while the slider is held: the rig's echo would pull it back
			if (have && !lv_obj_has_state(b->obj, LV_STATE_PRESSED) && !ui_sdl_wheel_recent(b->obj) &&
					lv_slider_get_value(b->obj) != v)
				lv_slider_set_value(b->obj, v, LV_ANIM_OFF);
		} else {
			// SPLIT: 01; the duplex values (10-12) are no split. ANT where the rig has
			// RX-ANT: its LED is RX-ANT (the antenna is on the LCD, ANT1-4)
			bool led = have && v != 0 && (b->id != CTL_SPLIT || v < 0x10);
			int rx_ant = 0;

			if (b->id == CTL_ANT && (link_has(CTL_RX_ANT) || link_rx_io())) {
				int rx_io = 0;

				led = G_UI.connected &&
					((ctl_get(st, CTL_RX_ANT, bind_receiver(b), &rx_ant) && rx_ant != 0) ||
					(link_rx_io() && ctl_get(st, CTL_RX_IO, bind_receiver(b), &rx_io) && rx_io != 0));
			}
			ui_button_set_led(b->obj, led);
		}
	}
}

//
// Buttons that act without a bound value
//

static void on_select(lv_event_t *e)
{
	link_control_set(CTL_SELECT, 0, (int)(intptr_t)lv_event_get_user_data(e));
}

static void on_command(lv_event_t *e)
{
	link_command(lv_event_get_user_data(e));
}

static void on_filter(lv_event_t *e)
{
	link_filter_next((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_pbt_clr(lv_event_t *e)
{
	const int rx = (int)(intptr_t)lv_event_get_user_data(e);

	link_control_set(CTL_PBT_INNER, rx, 128);
	link_control_set(CTL_PBT_OUTER, rx, 128);
}

static void on_mode(lv_event_t *e)
{
	link_mode_key(G_UI.active, lv_event_get_user_data(e));
}

static void on_band(lv_event_t *e)
{
	if (G_UI.band_long) {	/* the long press opened the register list */
		G_UI.band_long = false;
		return;
	}
	link_band_key(G_UI.active, lv_event_get_user_data(e));
}

static void on_rit_clear(lv_event_t *e)
{
	(void)e;
	link_control_set(CTL_RIT_HZ, 0, 0);
}

static void on_tone(lv_event_t *e)
{
	(void)e;
	link_tone_press(G_UI.active);
}

//
// TX: TRANSMIT toggles PTT, TUNE starts the tuner; MIC SET opens its panel
//

// Addition 86: refused on WFM and the airband (the rig cannot transmit there): said
static void tx_refused_say(int rc)
{
	char t[64];

	if (rc != SESSION_ERR_TX_INHIBIT || link_tx_inhibited() == NULL)
		return;
	snprintf(t, sizeof(t), "No TX on %s", link_tx_inhibited());
	ui_main_set_status(t);
}

static void on_transmit(lv_event_t *e)
{
	(void)e;
	// TX RADE armed in the FreeDV window (2026-12-24): RADE from the microphone, the end of
	// over before PTT drops
	if (fdv_tx_armed()) {
		struct fdv_status st;

		fdv_get(&st);
		if (fdv_tx_key(!st.tx) != 0 && !st.tx) {
			fdv_get(&st);
			ui_main_set_status(st.note_tx[0] != '\0' ? st.note_tx : "RADE transmit did not start");
		}
		return;
	}
	tx_refused_say(link_ptt_toggle());
}

static void on_atu_tune(lv_event_t *e)
{
	(void)e;
	tx_refused_say(link_atu_tune());
}

static void mic_level_show(void)
{
	char t[32];

	snprintf(t, sizeof(t), "LAN TX LEVEL %d %%", link_get_tx_level());
	lv_label_set_text(G_UI.mic_level_text, t);
}

static void on_mic_set(lv_event_t *e)
{
	(void)e;
	if (lv_obj_has_flag(G_UI.mic_panel, LV_OBJ_FLAG_HIDDEN)) {
		lv_slider_set_value(G_UI.mic_level, link_get_tx_level(), LV_ANIM_OFF);
		mic_level_show();
		ui_button_set_led(G_UI.mic_tone, link_get_test_tone());
		lv_obj_remove_flag(G_UI.mic_panel, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(G_UI.mic_panel);
	} else {
		lv_obj_add_flag(G_UI.mic_panel, LV_OBJ_FLAG_HIDDEN);
	}
}

static void on_mic_level(lv_event_t *e)
{
	(void)e;
	link_set_tx_level((int)lv_slider_get_value(G_UI.mic_level));
	mic_level_show();
}

static void on_mic_tone(lv_event_t *e)
{
	(void)e;
	link_set_test_tone(!link_get_test_tone());
	ui_button_set_led(G_UI.mic_tone, link_get_test_tone());
}

// The const strings of the keys as event user data
static void *key(const char *s)
{
	return (void *)(uintptr_t)s;
}

//
// Tuning: dials (drag), the mouse wheel, TS and 1Hz
//

#define C_DIAL_DEG_PER_STEP	12.0f	/* 30 steps a turn */

static void tune(int dial, int steps)
{
	if (steps == 0)
		return;
	if (ui_sdl_trace())
		log_msg("trace: dial %s %+d", dial == 0 ? "MAIN" : dial == 1 ? "SUB" : "RIT", steps);
	// The RIT dial stands still with RIT and dTX off: it does nothing then
	if (dial == C_DIAL_RIT && link_rit_tune(steps) != 0)
		return;
	G_UI.dial_angle[dial] = (G_UI.dial_angle[dial] + steps * (int32_t)C_DIAL_DEG_PER_STEP) % 360;
	ui_dial_set_angle(G_UI.dial[dial], G_UI.dial_angle[dial]);
	if (dial != C_DIAL_RIT && G_UI.ev != NULL && G_UI.ev->tune != NULL)
		G_UI.ev->tune(dial, steps);
}

// Angle of the pointer around the dial's centre, in degrees clockwise from the top
static float pointer_angle(lv_obj_t *dial)
{
	lv_area_t a;
	lv_point_t p;
	float dx;
	float dy;

	lv_obj_get_coords(dial, &a);
	lv_indev_get_point(lv_indev_active(), &p);
	dx = (float)p.x - (float)(a.x1 + a.x2) / 2.0f;
	dy = (float)p.y - (float)(a.y1 + a.y2) / 2.0f;
	return atan2f(dx, -dy) * 180.0f / 3.14159265f;
}

static void on_dial(lv_event_t *e)
{
	const int d_i = (int)(intptr_t)lv_event_get_user_data(e);
	lv_obj_t *dial = lv_event_get_target(e);
	const lv_event_code_t code = lv_event_get_code(e);
	float now;
	float d;
	int steps;

	if (code == LV_EVENT_PRESSED) {
		if (ui_sdl_trace()) {
			lv_point_t p;

			lv_indev_get_point(lv_indev_active(), &p);
			log_msg("trace: dial %s pressed at %d,%d", d_i == 0 ? "MAIN" : d_i == 1 ? "SUB" : "RIT", (int)p.x, (int)p.y);
		}
		G_UI.drag_last[d_i] = pointer_angle(dial);
		G_UI.drag_acc[d_i] = 0.0f;
		return;
	}
	if (code != LV_EVENT_PRESSING)
		return;

	now = pointer_angle(dial);
	d = now - G_UI.drag_last[d_i];
	if (d > 180.0f)
		d -= 360.0f;
	if (d < -180.0f)
		d += 360.0f;
	G_UI.drag_last[d_i] = now;
	G_UI.drag_acc[d_i] += d;
	steps = (int)(G_UI.drag_acc[d_i] / C_DIAL_DEG_PER_STEP);
	if (steps != 0) {
		G_UI.drag_acc[d_i] -= (float)steps * C_DIAL_DEG_PER_STEP;
		tune(d_i, steps);
	}
}

// A click on a frequency digit: one up on its upper half, one down on its lower half, at
// that digit's place (the last digit 10 Hz, 1 Hz with 1Hz on)
static void on_freq_digit(lv_event_t *e)
{
	const int main_sub = (int)(intptr_t)lv_event_get_user_data(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;
	bool upper;
	int64_t step;
	int right;

	if (in == NULL || !G_UI.connected)
		return;
	lv_indev_get_point(in, &p);
	right = ui_digits_hit(lv_event_get_target(e), &p, &upper);
	if (right < 0)
		return;
	step = G_UI.one_hz ? 1 : 10;
	while (right-- > 0)
		step *= 10;
	link_freq_add(main_sub, upper ? step : -step);
}

static void on_ts(lv_event_t *e)
{
	const int side = (int)(intptr_t)lv_event_get_user_data(e);

	if (G_UI.ev != NULL && G_UI.ev->step_next != NULL)
		G_UI.ev->step_next(side);
}

static void on_1hz(lv_event_t *e)
{
	(void)e;
	G_UI.one_hz = !G_UI.one_hz;
	ui_button_set_led(G_UI.btn_1hz, G_UI.one_hz);
	if (G_UI.ev != NULL && G_UI.ev->one_hz != NULL)
		G_UI.ev->one_hz(G_UI.one_hz);
}

static bool inside(lv_obj_t *o, int32_t x, int32_t y)
{
	lv_area_t a;

	if (o == NULL)
		return false;
	lv_obj_get_coords(o, &a);
	return x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2;
}

bool ui_main_wheel(int32_t x, int32_t y, int dy)
{
	lv_area_t lcd;

	//
	// Over a dial: that receiver, or RIT. Over the LCD: the half the pointer is in
	// (the frequency, tags and meter of MAIN or SUB)
	//
	for (int d = 0; d < C_DIALS; d++) {
		if (inside(G_UI.dial[d], x, y)) {
			tune(d, dy);
			return true;
		}
	}
	if (inside(G_UI.lcd, x, y)) {
		lv_obj_get_coords(G_UI.lcd, &lcd);
		tune(x - lcd.x1 < C_SUB_X ? 0 : 1, dy);
		return true;
	}
	return false;
}

//
// Menu bar (File / View / Option / Help): a click on a title drops its menu under it;
// a click on an item runs it, anywhere else (below the bar) closes the menu. View
// ticks the windows and panels that are open
//

#define C_MENU_ITEM_H	24
#define C_MENU_W	230

struct menu_item {
	const char *text;
	const char *text_alt;		/* shown when alt() is true */
	bool (*alt)(void);
	bool (*checked)(void);		/* NULL: no tick */
	void (*act)(void);
	bool (*hidden)(void);		/* true: not in the menu (NULL: always there) */
};

static void ev_connect(void) { if (G_UI.ev->connect_toggle != NULL) G_UI.ev->connect_toggle(); }
static void ev_connect_set(void) { if (G_UI.ev->connect_set != NULL) G_UI.ev->connect_set(); }
static void ev_quit(void) { if (G_UI.ev->quit != NULL) G_UI.ev->quit(); }
static void ev_scope_main(void) { if (G_UI.ev->scope_toggle != NULL) G_UI.ev->scope_toggle(0); }
static void ev_scope_sub(void) { if (G_UI.ev->scope_toggle != NULL) G_UI.ev->scope_toggle(1); }
static void ev_memory(void) { if (G_UI.ev->memory_toggle != NULL) G_UI.ev->memory_toggle(); }
static void ev_voice(void) { if (G_UI.ev->voice_toggle != NULL) G_UI.ev->voice_toggle(); }
static void ev_keyer(void) { if (G_UI.ev->keyer_toggle != NULL) G_UI.ev->keyer_toggle(); }
static void ev_setmode(void) { if (G_UI.ev->setmode_toggle != NULL) G_UI.ev->setmode_toggle(); }
static void ev_cwdec(void) { if (G_UI.ev->cwdec_toggle != NULL) G_UI.ev->cwdec_toggle(); }
static void ev_dstar(void) { if (G_UI.ev->dstar_toggle != NULL) G_UI.ev->dstar_toggle(); }
static void ev_fdv(void) { if (G_UI.ev->fdv_toggle != NULL) G_UI.ev->fdv_toggle(); }
static void ev_c4fm(void) { if (G_UI.ev->c4fm_toggle != NULL) G_UI.ev->c4fm_toggle(); }
static void on_dstar_tool(lv_event_t *e) { (void)e; ev_dstar(); }
static void on_fdv_tool(lv_event_t *e) { (void)e; ev_fdv(); }
static void on_c4fm_tool(lv_event_t *e) { (void)e; ev_c4fm(); }
static void ev_ascope(void) { if (G_UI.ev->ascope_toggle != NULL) G_UI.ev->ascope_toggle(); }
static void ev_mic_set(void) { on_mic_set(NULL); }
static bool is_connected(void) { return G_UI.connected; }
static bool scope_main_open(void) { return G_UI.scope_open[0]; }
static bool scope_sub_open(void) { return G_UI.scope_open[1]; }
static bool scope_sub_hidden(void) { return G_UI.no_sub_scope; }
static bool mic_set_open(void) { return !lv_obj_has_flag(G_UI.mic_panel, LV_OBJ_FLAG_HIDDEN); }
static bool meter_is_arc(void) { return G_UI.meter_arc; }
static bool band_exchange_on(void) { return link_band_exchange(); }

static void ev_band_exchange(void)
{
	link_set_band_exchange(!link_band_exchange());
	if (G_UI.ev->band_exchange_changed != NULL)
		G_UI.ev->band_exchange_changed(link_band_exchange());
}

static void ev_meter(void)
{
	ui_main_set_meter_arc(!G_UI.meter_arc);
	if (G_UI.ev->meter_changed != NULL)
		G_UI.ev->meter_changed(G_UI.meter_arc);
}

static const struct menu_item C_MENU_FILE[] = {
	{ "Connect", "Disconnect", is_connected, NULL, ev_connect, NULL },
	{ "Connect Set...", NULL, NULL, NULL, ev_connect_set, NULL },
	{ "Exit", NULL, NULL, NULL, ev_quit, NULL },
};

static const struct menu_item C_MENU_VIEW[] = {
	{ "Spectrum Scope (MAIN)", NULL, NULL, scope_main_open, ev_scope_main, NULL },
	{ "Spectrum Scope (SUB)", NULL, NULL, scope_sub_open, ev_scope_sub, scope_sub_hidden },
	{ "Audio Scope", NULL, NULL, ui_ascope_is_open, ev_ascope, NULL },
	{ "Memory", NULL, NULL, ui_panels_memory_open, ev_memory, NULL },
	{ "Voice", NULL, NULL, ui_panels_voice_open, ev_voice, NULL },
	{ "CW Keyer", NULL, NULL, ui_panels_keyer_open, ev_keyer, NULL },
	{ "CW Decoder", NULL, NULL, ui_cwdec_is_open, ev_cwdec, NULL },
	{ "D-STAR", NULL, NULL, ui_dstar_is_open, ev_dstar, NULL },
	{ "FreeDV (RADE)", NULL, NULL, ui_fdv_is_open, ev_fdv, NULL },
	{ "C4FM", NULL, NULL, ui_c4fm_is_open, ev_c4fm, NULL },
	{ "Set Mode", NULL, NULL, ui_panels_setmode_open, ev_setmode, NULL },
};

static const struct menu_item C_MENU_OPTION[] = {
	{ "Audio...", NULL, NULL, NULL, ui_audio_toggle, NULL },
	{ "MIC SET", NULL, NULL, mic_set_open, ev_mic_set, NULL },
	{ "Arc meter", NULL, NULL, meter_is_arc, ev_meter, NULL },
	{ "SUB band read (IC-9700, 7110)", NULL, NULL, band_exchange_on, ev_band_exchange, NULL },
};

static const struct menu_item C_MENU_HELP[] = {
	{ "About wfba2", NULL, NULL, NULL, ui_about_toggle, NULL },
};

static const struct {
	const char *title;
	const struct menu_item *items;
	size_t n;
} C_MENUS[C_MENU_COUNT] = {
	{ "File", C_MENU_FILE, sizeof(C_MENU_FILE) / sizeof(C_MENU_FILE[0]) },
	{ "View", C_MENU_VIEW, sizeof(C_MENU_VIEW) / sizeof(C_MENU_VIEW[0]) },
	{ "Option", C_MENU_OPTION, sizeof(C_MENU_OPTION) / sizeof(C_MENU_OPTION[0]) },
	{ "Help", C_MENU_HELP, sizeof(C_MENU_HELP) / sizeof(C_MENU_HELP[0]) },
};

static void menu_close(void)
{
	if (G_UI.menu_open < 0)
		return;
	if (G_UI.menu_open < C_MENU_COUNT)	/* not the toolbar CW drop-down */
		lv_obj_set_style_bg_opa(G_UI.menu_title[G_UI.menu_open], LV_OPA_TRANSP, 0);
	lv_obj_clean(G_UI.menu_catcher);
	lv_obj_add_flag(G_UI.menu_catcher, LV_OBJ_FLAG_HIDDEN);
	G_UI.menu_open = -1;
}

static void on_menu_item(lv_event_t *e)
{
	const uintptr_t k = (uintptr_t)lv_event_get_user_data(e);
	const struct menu_item *it;

	if (G_UI.menu_open < 0 || G_UI.menu_open >= C_MENU_COUNT)
		return;
	if (k >= C_MENUS[G_UI.menu_open].n) {
		menu_close();
		return;
	}
	it = &C_MENUS[G_UI.menu_open].items[k];
	menu_close();	/* first: the action may open a panel on top */
	if (G_UI.ev != NULL && it->act != NULL)
		it->act();
}

static void on_menu_outside(lv_event_t *e)
{
	if (lv_event_get_target(e) == G_UI.menu_catcher)
		menu_close();
}

static void menu_open(int m)
{
	const int32_t x = lv_obj_get_x(G_UI.menu_title[m]);
	lv_obj_t *box;

	menu_close();
	G_UI.menu_open = m;
	lv_obj_set_style_bg_color(G_UI.menu_title[m], lv_color_hex(0xcce4f7), 0);
	lv_obj_set_style_bg_opa(G_UI.menu_title[m], LV_OPA_COVER, 0);
	int32_t shown = 0;

	for (size_t i = 0; i < C_MENUS[m].n; i++)
		if (C_MENUS[m].items[i].hidden == NULL || !C_MENUS[m].items[i].hidden())
			shown++;
	box = ui_box(G_UI.menu_catcher, x, 0, C_MENU_W, shown * C_MENU_ITEM_H + 6, 0xf8f8f8);
	lv_obj_set_style_border_width(box, 1, 0);
	lv_obj_set_style_border_color(box, lv_color_hex(0x9a9a9a), 0);
	shown = 0;
	for (size_t i = 0; i < C_MENUS[m].n; i++) {
		const struct menu_item *it = &C_MENUS[m].items[i];
		lv_obj_t *row;
		const char *text = it->alt != NULL && it->alt() ? it->text_alt : it->text;

		if (it->hidden != NULL && it->hidden())
			continue;	/* Scope (SUB) on a one scope rig (2026-12-18) */
		row = ui_box(box, 2, 2 + shown * C_MENU_ITEM_H, C_MENU_W - 6, C_MENU_ITEM_H, 0xf8f8f8);
		shown++;
		lv_obj_set_style_bg_color(row, lv_color_hex(0xcce4f7), LV_STATE_PRESSED);
		lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(row, on_menu_item, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
		if (it->checked != NULL && it->checked())
			ui_text(row, 6, 5, LV_SYMBOL_OK, UI_F_TEXT, UI_C_MENU_TEXT);
		ui_text(row, 26, 5, text, UI_F_TEXT, UI_C_MENU_TEXT);
	}
	lv_obj_remove_flag(G_UI.menu_catcher, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_UI.menu_catcher);
}

//
// Toolbar CW: a drop-down under the tile with the keyer memories M1-M8 (a click has the
// rig send it), the CW Keyer panel (to edit them) and the CW Decoder window
//

#define C_MENU_CW	C_MENU_COUNT	/* G_UI.menu_open for the CW drop-down */
#define C_CW_MEMS	8
#define C_CW_ROWS	(C_CW_MEMS + 2)
#define C_CW_MENU_W	320

static void on_cw_item(lv_event_t *e)
{
	const int k = (int)(intptr_t)lv_event_get_user_data(e);
	const char *text = k < C_CW_MEMS && G_UI.ev->keyer_text != NULL ? G_UI.ev->keyer_text(k) : NULL;

	menu_close();
	if (k < C_CW_MEMS) {
		if (text != NULL && text[0] != '\0' && G_UI.connected)
			link_send_cw(text);
	} else if (k == C_CW_MEMS) {
		if (G_UI.ev->keyer_toggle != NULL)
			G_UI.ev->keyer_toggle();
	} else if (G_UI.ev->cwdec_toggle != NULL) {
		G_UI.ev->cwdec_toggle();
	}
}

static void cw_menu_open(void)
{
	const int32_t x = lv_obj_get_x(G_UI.tool_cw);
	lv_obj_t *box;

	menu_close();
	G_UI.menu_open = C_MENU_CW;
	box = ui_box(G_UI.menu_catcher, x, C_TOOLBAR_Y + C_TOOLBAR_H - C_MENU_H, C_CW_MENU_W,
		C_CW_ROWS * C_MENU_ITEM_H + 6 + 5, 0xf8f8f8);
	lv_obj_set_style_border_width(box, 1, 0);
	lv_obj_set_style_border_color(box, lv_color_hex(0x9a9a9a), 0);
	for (int i = 0; i < C_CW_ROWS; i++) {
		const int32_t y = 2 + i * C_MENU_ITEM_H + (i >= C_CW_MEMS ? 5 : 0);
		lv_obj_t *row = ui_box(box, 2, y, C_CW_MENU_W - 6, C_MENU_ITEM_H, 0xf8f8f8);
		char t[64];
		uint32_t color = UI_C_MENU_TEXT;

		if (i < C_CW_MEMS) {
			const char *m = G_UI.ev->keyer_text != NULL ? G_UI.ev->keyer_text(i) : NULL;

			snprintf(t, sizeof(t), "M%d  %.48s", i + 1, m != NULL && m[0] != '\0' ? m : "(empty)");
			if (m == NULL || m[0] == '\0' || !G_UI.connected)
				color = 0x9a9a9a;
		} else {
			snprintf(t, sizeof(t), "%s", i == C_CW_MEMS ? "CW Keyer..." : "CW Decoder");
			if (i == C_CW_MEMS + 1 && ui_cwdec_is_open())
				ui_text(row, 6, 5, LV_SYMBOL_OK, UI_F_TEXT, UI_C_MENU_TEXT);
		}
		if (i == C_CW_MEMS)
			ui_box(box, 4, y - 4, C_CW_MENU_W - 10, 1, 0xc8c8c8);	/* a line under the memories */
		lv_obj_set_style_bg_color(row, lv_color_hex(0xcce4f7), LV_STATE_PRESSED);
		lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(row, on_cw_item, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		lv_label_set_long_mode(ui_text(row, 26, 5, t, UI_F_TEXT, color), LV_LABEL_LONG_CLIP);
	}
	lv_obj_remove_flag(G_UI.menu_catcher, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_UI.menu_catcher);
}

static void on_menu_title(lv_event_t *e)
{
	const int m = (int)(intptr_t)lv_event_get_user_data(e);

	if (G_UI.menu_open == m)
		menu_close();
	else
		menu_open(m);
}

static void build_menu(lv_obj_t *scr)
{
	lv_obj_t *bar = ui_box(scr, 0, 0, UI_MAIN_W, C_MENU_H, UI_C_MENU_BG);

	G_UI.menubar = bar;
	int32_t x = 2;

	G_UI.menu_open = -1;
	for (int i = 0; i < C_MENU_COUNT; i++) {
		lv_obj_t *t = ui_text(bar, x, 0, C_MENUS[i].title, UI_F_TEXT, UI_C_MENU_TEXT);

		lv_obj_set_height(t, C_MENU_H);
		lv_obj_set_style_pad_hor(t, 6, 0);
		lv_obj_set_style_pad_top(t, 3, 0);
		lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(t, on_menu_title, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		G_UI.menu_title[i] = t;
		x += (int32_t)strlen(C_MENUS[i].title) * 8 + 18;
	}
}

// Below the bar, over everything else: catches the click that closes a menu
static void build_menu_catcher(lv_obj_t *scr)
{
	G_UI.menu_catcher = lv_obj_create(scr);
	lv_obj_remove_style_all(G_UI.menu_catcher);
	lv_obj_set_pos(G_UI.menu_catcher, 0, C_MENU_H);
	lv_obj_set_size(G_UI.menu_catcher, UI_MAIN_W, UI_MAIN_H - C_MENU_H);
	lv_obj_add_flag(G_UI.menu_catcher, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(G_UI.menu_catcher, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_event_cb(G_UI.menu_catcher, on_menu_outside, LV_EVENT_CLICKED, NULL);
	lv_obj_add_flag(G_UI.menu_catcher, LV_OBJ_FLAG_HIDDEN);
}

//
// Toolbar: icon tile with a caption, as the RS-BA1 toolbar
//

static lv_obj_t *tool(lv_obj_t *bar, int32_t x, const char *symbol, const char *caption, lv_event_cb_t cb,
		lv_obj_t **caption_out)
{
	lv_obj_t *tile = ui_box(bar, x + 10, 4, 50, 44, UI_C_TOOL_TILE);
	lv_obj_t *icon;
	lv_obj_t *cap;

	lv_obj_set_style_radius(tile, 4, 0);
	lv_obj_set_style_bg_grad_color(tile, lv_color_hex(UI_C_TOOL_TILE2), 0);
	lv_obj_set_style_bg_grad_dir(tile, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_width(tile, 1, 0);
	lv_obj_set_style_border_color(tile, lv_color_hex(0x5a5a5a), 0);
	lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
	if (cb != NULL)
		lv_obj_add_event_cb(tile, cb, LV_EVENT_CLICKED, NULL);

	icon = ui_text(tile, 0, 0, symbol, UI_F_SUBFREQ, UI_C_TOOL_TEXT);
	lv_obj_center(icon);

	cap = ui_text(bar, x - 5, 50, caption, UI_F_TEXT, UI_C_TOOL_TEXT);
	lv_obj_set_width(cap, 80);
	lv_label_set_long_mode(cap, LV_LABEL_LONG_CLIP);
	lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
	if (caption_out != NULL)
		*caption_out = cap;
	return tile;
}

//
// Toolbar Remote (RS-BA1's): the rig on / to standby. Standby leaves the LAN connection too
// (2026-12-12): connect again, then Remote switches it on (the rig keeps its LAN
// in standby, so it can be switched on again). On: one click. Standby: a second click within
// C_REMOTE_CONFIRM_MS (the caption asks "Stby?"), so a stray click does not send the rig to
// standby. A rig without Power Control in its file (the X6100: it is the computer that runs
// the server, nothing could switch it on again) is not switched
//

#define C_REMOTE_CONFIRM_MS	3000u

static void on_remote(lv_event_t *e)
{
	(void)e;
	if (!G_UI.connected)
		return;
	if (!G_UI.rig_on) {
		G_UI.remote_confirm = 0;
		if (link_power(true) == 0)
			G_UI.power_on_sent = true;
		return;
	}
	if (!link_has_power()) {
		log_msg("this rig is not switched on or off remotely");
		return;
	}
	if (G_UI.remote_confirm != 0 && lv_tick_elaps(G_UI.remote_confirm) < C_REMOTE_CONFIRM_MS) {
		G_UI.remote_confirm = 0;
		link_power(false);
		return;
	}
	G_UI.remote_confirm = lv_tick_get() | 1u;	/* never 0 */
}

static void build_toolbar(lv_obj_t *scr)
{
	lv_obj_t *bar = ui_box(scr, 0, C_TOOLBAR_Y, UI_MAIN_W, C_TOOLBAR_H, UI_C_TOOLBAR_BG);

	G_UI.toolbar = bar;

	lv_obj_set_style_bg_grad_color(bar, lv_color_hex(UI_C_TOOLBAR_BG2), 0);
	lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_VER, 0);

	G_UI.tool_connect_tile = tool(bar, 10, LV_SYMBOL_POWER, "Connect", on_connect, &G_UI.tool_connect_text);
	G_UI.tool_remote = tool(bar, 88, LV_SYMBOL_WIFI, "Remote", on_remote, &G_UI.tool_remote_text);
	tool(bar, 166, LV_SYMBOL_LIST, "Memory", on_memory, NULL);
	tool(bar, 244, LV_SYMBOL_AUDIO, "Voice", on_voice, NULL);
	G_UI.tool_cw = tool(bar, 322, LV_SYMBOL_KEYBOARD, "CW", on_keyer, NULL);
	G_UI.tool_scope_tile[0] = tool(bar, 400, LV_SYMBOL_IMAGE, "Scope(MAIN)", NULL, &G_UI.tool_scope_cap[0]);
	lv_obj_add_event_cb(G_UI.tool_scope_tile[0], on_scope, LV_EVENT_CLICKED, (void *)(intptr_t)0);
	G_UI.tool_scope_tile[1] = tool(bar, 478, LV_SYMBOL_IMAGE, "Scope(SUB)", NULL, &G_UI.tool_scope_cap[1]);
	lv_obj_add_event_cb(G_UI.tool_scope_tile[1], on_scope, LV_EVENT_CLICKED, (void *)(intptr_t)1);
	G_UI.tool_ascope_tile = tool(bar, 556, LV_SYMBOL_VOLUME_MAX, "Scope(Audio)", on_ascope, &G_UI.tool_ascope_cap);
	G_UI.tool_dstar_tile = tool(bar, 634, LV_SYMBOL_SHUFFLE, "D-STAR", on_dstar_tool, &G_UI.tool_dstar_cap);
	lv_obj_add_flag(G_UI.tool_dstar_tile, LV_OBJ_FLAG_HIDDEN);	/* shown for a rig with D-STAR */
	lv_obj_add_flag(G_UI.tool_dstar_cap, LV_OBJ_FLAG_HIDDEN);
	G_UI.tool_fdv_tile = tool(bar, 634, LV_SYMBOL_CALL, "FreeDV", on_fdv_tool, &G_UI.tool_fdv_cap);
	G_UI.tool_fdv_state = -1;
	G_UI.tool_c4fm_state = -1;
	{	/* C4FM and the rest after FreeDV when built with RADE, until a rig places them (D-STAR) */
		const int32_t t = fdv_available() ? 78 : 0;

		if (t == 0) {
			lv_obj_add_flag(G_UI.tool_fdv_tile, LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(G_UI.tool_fdv_cap, LV_OBJ_FLAG_HIDDEN);
		}
		G_UI.tool_c4fm_tile = tool(bar, 634 + t, LV_SYMBOL_BELL, "C4FM", on_c4fm_tool, &G_UI.tool_c4fm_cap);
		G_UI.tool_tail[0] = tool(bar, 712 + t, LV_SYMBOL_SETTINGS, "Set Mode", on_setmode, &G_UI.tool_tail_cap[0]);
		G_UI.tool_tail[1] = tool(bar, 790 + t, LV_SYMBOL_EDIT, "Connect Set", on_connect_set, &G_UI.tool_tail_cap[1]);
		G_UI.tool_tail[2] = tool(bar, 868 + t, LV_SYMBOL_CLOSE, "Exit", on_quit, &G_UI.tool_tail_cap[2]);
	}
}

//
// Left button column: TX keys (phase 5), then the selected receiver's controls
//

static lv_obj_t *left(lv_obj_t *body, int32_t y, int32_t h, const char *text, bool led)
{
	return ui_button(body, 12, y, 75, h, text, led);
}

// ANT: a press the next antenna, a long press RX-ANT on / off (the RX ANT IN / OUT jacks of
// the IC-7610, 785x and 7760), as the rig's own ANT key
static void on_ant_long(lv_event_t *e)
{
	const size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	if (i >= G_UI.nbinds)
		return;
	// IC-785x: ANT-RX I/O OFF, A, B (16 53); it refuses RX-ANT (12 aa 01) with I/O A set
	if (link_rx_io()) {
		G_UI.long_pressed = true;
		link_control_press(CTL_RX_IO, bind_receiver(&G_UI.binds[i]));
	} else if (link_has(CTL_RX_ANT)) {
		G_UI.long_pressed = true;
		link_control_press(CTL_RX_ANT, bind_receiver(&G_UI.binds[i]));
	}
}

static void build_left(lv_obj_t *body)
{
	lv_obj_t *ant;

	G_UI.btn_transmit = left(body, 20, 34, "TRANSMIT", false);
	ui_button_on_click(G_UI.btn_transmit, on_transmit, NULL);
	bind(left(body, 78, 22, "TUNER", true), CTL_TUNER, B_RIG);
	ui_button_on_click(left(body, 112, 22, "TUNE", false), on_atu_tune, NULL);
	ant = left(body, 146, 22, "ANT", true);	/* a long press: RX-ANT (2026-12-12) */
	lv_obj_add_event_cb(ant, on_ant_long, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)G_UI.nbinds);
	bind(ant, CTL_ANT, B_ACTIVE);
	bind(left(body, 179, 22, "MONI", true), CTL_MONI, B_RIG);
	bind(left(body, 213, 22, "BK-IN", true), CTL_BKIN, B_RIG);
	bind(left(body, 261, 22, "P.AMP", true), CTL_PREAMP, B_ACTIVE);
	bind(left(body, 295, 22, "ATT", true), CTL_ATT, B_ACTIVE);
	bind(left(body, 329, 22, "IP+", true), CTL_IP_PLUS, B_ACTIVE);
	bind(left(body, 362, 22, "AGC", false), CTL_AGC, B_ACTIVE);
	bind(left(body, 409, 22, "NB", true), CTL_NB, B_ACTIVE);
	bind(left(body, 443, 22, "NR", true), CTL_NR, B_ACTIVE);
	bind(left(body, 490, 22, "COMP", true), CTL_COMP, B_RIG);
	bind(left(body, 524, 22, "TBW", false), CTL_TBW, B_RIG);
	ui_button_on_click(left(body, 572, 22, "MIC SET", false), on_mic_set, NULL);
	ui_button_on_click(left(body, 605, 22, "SET", false), on_setmode, NULL);
}

// MIC SET: the rig's mic gain, the LAN TX level (100-400 %) and the 1 kHz test tone
static void build_mic_panel(lv_obj_t *body)
{
	lv_obj_t *p = ui_panel(body, 96, 420, 260, 150, "MIC SET");
	lv_obj_t *b;

	G_UI.mic_panel = p;
	ui_text(p, 16, 30, "MIC GAIN (rig)", UI_F_SMALL, UI_C_PANEL_TITLE);
	bind(ui_slider(p, 16, 48, 228, 128), CTL_MIC_GAIN, B_RIG);
	G_UI.mic_level_text = ui_text(p, 16, 62, "LAN TX LEVEL", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_UI.mic_level = ui_slider(p, 16, 80, 228, 100);
	lv_slider_set_range(G_UI.mic_level, 100, 400);
	lv_obj_add_event_cb(G_UI.mic_level, on_mic_level, LV_EVENT_VALUE_CHANGED, NULL);
	G_UI.mic_tone = ui_button(p, 16, 104, 110, 24, "TEST TONE", true);
	ui_button_on_click(G_UI.mic_tone, on_mic_tone, NULL);
	b = ui_button(p, 160, 104, 84, 24, "CLOSE", false);
	ui_button_on_click(b, on_mic_set, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

//
// The split TX frequency or the duplex offset typed in MHz (2026-12-06): a long press on
// SPLIT or DUP opens it, Enter or SET applies, CLOSE leaves it
//

static void entry_close(void)
{
	lv_obj_add_flag(G_UI.entry_panel, LV_OBJ_FLAG_HIDDEN);
}

static void on_entry_set(lv_event_t *e)
{
	uint64_t hz = 0;
	int rc;

	(void)e;
	if (!scale_parse_mhz(lv_textarea_get_text(G_UI.entry_text), &hz) || hz == 0) {
		ui_main_set_status(G_UI.entry_offset ? "Offset: type MHz, e.g. 0.6 or 7.6" :
			"Split TX: type MHz, e.g. 14.205");
		return;
	}
	rc = G_UI.entry_offset ? link_dup_offset(hz) : link_split_tx(hz);
	if (rc != 0)
		ui_main_set_status(G_UI.entry_offset ? "The rig takes no duplex offset" : "Split TX not set");
	entry_close();
}

static void on_entry_close(lv_event_t *e)
{
	(void)e;
	entry_close();
}

static void entry_open(bool offset)
{
	G_UI.entry_offset = offset;
	lv_label_set_text(G_UI.entry_title, offset ? "DUPLEX OFFSET (MHz)" : "SPLIT TX (MHz)");
	lv_textarea_set_text(G_UI.entry_text, "");
	lv_obj_remove_flag(G_UI.entry_panel, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_UI.entry_panel);
	lv_group_focus_obj(G_UI.entry_text);
	lv_obj_add_state(G_UI.entry_text, LV_STATE_FOCUSED);
}

static void build_entry_panel(lv_obj_t *body)
{
	lv_obj_t *p = ui_panel(body, 473, 300, 260, 120, NULL);
	lv_obj_t *b;

	G_UI.entry_panel = p;
	G_UI.entry_title = ui_text(p, 16, 10, "", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_UI.entry_text = lv_textarea_create(p);
	lv_obj_set_pos(G_UI.entry_text, 16, 30);
	lv_obj_set_size(G_UI.entry_text, 228, 34);
	lv_textarea_set_one_line(G_UI.entry_text, true);
	lv_textarea_set_accepted_chars(G_UI.entry_text, "0123456789.");
	lv_textarea_set_max_length(G_UI.entry_text, 12);
	lv_obj_set_style_text_font(G_UI.entry_text, UI_F_BUTTON, 0);
	lv_obj_add_event_cb(G_UI.entry_text, on_entry_set, LV_EVENT_READY, NULL);
	b = ui_button(p, 16, 78, 84, 24, "SET", false);
	ui_button_on_click(b, on_entry_set, NULL);
	b = ui_button(p, 160, 78, 84, 24, "CLOSE", false);
	ui_button_on_click(b, on_entry_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

//
// F-INP (2026-12-11): the selected receiver's frequency typed in MHz on a pad laid out as
// the rig's (1 2 3 / 4 5 6 / 7 8 9 / . 0 ENT), or on the keyboard (Enter). No point: MHz
// ("145" ENT 145.000 MHz). The title row has backspace and close
//

static void finp_close(void)
{
	lv_obj_add_flag(G_UI.finp_panel, LV_OBJ_FLAG_HIDDEN);
	lv_obj_remove_state(G_UI.btn_finp, LV_STATE_CHECKED);
}

static void on_finp_set(lv_event_t *e)
{
	uint64_t hz = 0;

	(void)e;
	if (!scale_parse_mhz(lv_textarea_get_text(G_UI.finp_text), &hz) || hz == 0) {
		ui_main_set_status("F-INP: type MHz, e.g. 145.5 or 14.074");
		return;
	}
	if (link_set_freq(G_UI.active, hz) != 0)
		ui_main_set_status("F-INP: frequency not set");
	finp_close();
}

static void on_finp_key(lv_event_t *e)
{
	const char *k = lv_event_get_user_data(e);

	if (strcmp(k, "ENT") == 0) {
		on_finp_set(e);
		return;
	}
	if (strcmp(k, LV_SYMBOL_BACKSPACE) == 0)
		lv_textarea_delete_char(G_UI.finp_text);
	else if (k[0] != '.' || strchr(lv_textarea_get_text(G_UI.finp_text), '.') == NULL)
		lv_textarea_add_text(G_UI.finp_text, k);
}

static void on_finp_close(lv_event_t *e)
{
	(void)e;
	finp_close();
}

static void on_finp(lv_event_t *e)
{
	(void)e;
	if (!lv_obj_has_flag(G_UI.finp_panel, LV_OBJ_FLAG_HIDDEN)) {
		finp_close();
		return;
	}
	lv_label_set_text(G_UI.finp_title, G_UI.single ? "F-INP (MHz)" : G_UI.active == 0 ? "F-INP MAIN (MHz)" :
		"F-INP SUB (MHz)");
	lv_textarea_set_text(G_UI.finp_text, "");
	lv_obj_remove_flag(G_UI.finp_panel, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_UI.finp_panel);
	lv_obj_add_state(G_UI.btn_finp, LV_STATE_CHECKED);
	lv_group_focus_obj(G_UI.finp_text);
	lv_obj_add_state(G_UI.finp_text, LV_STATE_FOCUSED);
}

static void build_finp_panel(lv_obj_t *body)
{
	static const char *const C_KEYS[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", "ENT" };
	lv_obj_t *p = ui_panel(body, 300, 140, 212, 254, NULL);
	lv_obj_t *b;

	G_UI.finp_panel = p;
	G_UI.finp_title = ui_text(p, 14, 10, "", UI_F_SMALL, UI_C_PANEL_TITLE);
	b = ui_button(p, 128, 6, 32, 20, LV_SYMBOL_BACKSPACE, false);
	ui_button_on_click(b, on_finp_key, (void *)(uintptr_t)LV_SYMBOL_BACKSPACE);
	b = ui_button(p, 166, 6, 32, 20, LV_SYMBOL_CLOSE, false);
	ui_button_on_click(b, on_finp_close, NULL);
	G_UI.finp_text = lv_textarea_create(p);
	lv_obj_set_pos(G_UI.finp_text, 14, 32);
	lv_obj_set_size(G_UI.finp_text, 184, 34);
	lv_textarea_set_one_line(G_UI.finp_text, true);
	lv_textarea_set_accepted_chars(G_UI.finp_text, "0123456789.");
	lv_textarea_set_max_length(G_UI.finp_text, 11);	/* 1300.000000 */
	lv_obj_set_style_text_font(G_UI.finp_text, UI_F_BUTTON, 0);
	lv_obj_set_style_text_align(G_UI.finp_text, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_add_event_cb(G_UI.finp_text, on_finp_set, LV_EVENT_READY, NULL);
	for (int i = 0; i < 12; i++) {
		b = ui_button(p, 14 + (i % 3) * 64, 78 + (i / 3) * 42, 56, 34, C_KEYS[i], false);
		ui_button_on_click(b, on_finp_key, (void *)(uintptr_t)C_KEYS[i]);
	}
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

//
// A band's three stacking registers (2026-12-08, core addition 57): a long press on a
// BAND key reads them and lists them as the rig's BAND STACKING REGISTER screen; a click
// on one goes there (frequency and mode; the rig keeps duplex and tone per band)
//

static void on_reg_pick(lv_event_t *e)
{
	const int i = (int)(intptr_t)lv_event_get_user_data(e);

	if (i >= 0 && i < 3 && G_UI.reg[i].valid)
		link_band_reg_go(G_UI.active, &G_UI.reg[i]);
	lv_obj_add_flag(G_UI.reg_panel, LV_OBJ_FLAG_HIDDEN);
}

static void on_reg_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_UI.reg_panel, LV_OBJ_FLAG_HIDDEN);
}

static void build_reg_panel(lv_obj_t *body)
{
	lv_obj_t *p = ui_panel(body, 520, 40, 250, 170, NULL);

	G_UI.reg_panel = p;
	G_UI.reg_title = ui_text(p, 12, 8, "", UI_F_SMALL, UI_C_PANEL_TITLE);
	for (int i = 0; i < 3; i++) {
		G_UI.reg_btn[i] = ui_button(p, 12, 30 + i * 32, 226, 26, "", false);
		ui_button_on_click(G_UI.reg_btn[i], on_reg_pick, (void *)(intptr_t)i);
	}
	ui_button_on_click(ui_button(p, 154, 132, 84, 24, "CLOSE", false), on_reg_close, NULL);
	lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
}

static void on_band_long(lv_event_t *e)
{
	const char *k = lv_event_get_user_data(e);
	const int bsr = link_band_regs_read(k);
	char t[48];

	G_UI.band_long = true;
	if (bsr <= 0)
		return;
	G_UI.reg_bsr = bsr;
	memset(G_UI.reg, 0, sizeof(G_UI.reg));
	snprintf(t, sizeof(t), "BAND STACKING REGISTER  %s", k);
	lv_label_set_text(G_UI.reg_title, t);
	lv_obj_remove_flag(G_UI.reg_panel, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_UI.reg_panel);
}

// While the list shows: the answers as they come in
static void update_reg_panel(void)
{
	const struct rig_def *def = link_session() != NULL ? session_rig_def(link_session()) : NULL;

	if (G_UI.reg_panel == NULL || lv_obj_has_flag(G_UI.reg_panel, LV_OBJ_FLAG_HIDDEN))
		return;
	(void)link_band_regs(G_UI.reg_bsr, G_UI.reg);
	for (int i = 0; i < 3; i++) {
		const struct radio_band_stack *b = &G_UI.reg[i];
		const char *mode = "";
		char f[32];
		char t[64];

		if (!b->valid) {
			snprintf(t, sizeof(t), "%d  ...", i + 1);
		} else {
			for (size_t m = 0; def != NULL && m < def->n_modes; m++)
				if (def->modes[m].num == b->mode_num)
					mode = def->modes[m].name;
			scale_freq_text(b->freq_hz, true, f, sizeof(f));
			snprintf(t, sizeof(t), "%d  %s  %s%s", i + 1, f, mode, b->data != 0 ? "-D" : "");
		}
		if (strcmp(lv_label_get_text(lv_obj_get_child(G_UI.reg_btn[i], 0)), t) != 0)
			lv_label_set_text(lv_obj_get_child(G_UI.reg_btn[i], 0), t);
	}
}

//
// The rig the body is being built for (rebuild_body) and the parent of a SUB part: the
// hidden sink in the one-receiver layout
//

static const struct rig_def *G_BUILD_DEF;

static lv_obj_t *sub_parent(lv_obj_t *p)
{
	return G_UI.single ? G_UI.sink : p;
}

//
// LCD: meters (tick rows with a scale)
//

// A row of ticks; their objects go into out (if given) so they can be lit
static void meter_row(lv_obj_t *lcd, int32_t x, int32_t y, int32_t w, lv_obj_t **out)
{
	const int32_t step = w / C_METER_TICKS;

	for (int32_t i = 0; i < C_METER_TICKS; i++) {
		const int32_t h = (i % 5 == 0) ? 9 : 6;
		lv_obj_t *t = ui_box(lcd, x + i * step, y + 9 - h, step > 2 ? step - 1 : 1, h, UI_C_LCD_DIM);

		if (out != NULL)
			out[i] = t;
	}
}

// The S scale over a 240 px row at x: S1, 3, 5, 7, 9 and +20, +40, +60 dB where they read
static void s_scale(lv_obj_t *lcd, int32_t x, int32_t y, bool dim)
{
	static const struct {
		const char *text;
		int s;
		int db;
	} C_MARKS[] = {
		{ "1", 1, 0 }, { "3", 3, 0 }, { "5", 5, 0 }, { "7", 7, 0 }, { "9", 9, 0 },
		{ "+20", 9, 20 }, { "+40", 9, 40 }, { "+60dB", 9, 60 },
	};

	for (size_t i = 0; i < sizeof(C_MARKS) / sizeof(C_MARKS[0]); i++) {
		const int32_t at = x + scale_s_pos(scale_s_raw(C_MARKS[i].s, C_MARKS[i].db), 240);
		const uint32_t c = dim ? UI_C_LCD_DIM : (C_MARKS[i].db > 0 ? UI_C_LCD_SCALE_HOT : UI_C_LCD_SCALE);

		ui_text(lcd, at - (C_MARKS[i].db > 0 ? 8 : 2), y, C_MARKS[i].text, UI_F_SMALL, c);
	}
}

// A transparent layer over the LCD for one meter style (shown or hidden as a whole)
static lv_obj_t *meter_layer(lv_obj_t *lcd)
{
	lv_obj_t *o = lv_obj_create(lcd);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, 0, 0);
	lv_obj_set_size(o, C_LCD_W, C_LCD_H);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
	return o;
}

static void build_meters(lv_obj_t *lcd)
{
	lv_obj_t *bars = meter_layer(lcd);

	G_UI.meter_bars = bars;

	//
	// MAIN: S / Po, then ALC, COMP, SWR
	//
	s_scale(bars, 48, 268, false);
	ui_text(bars, 12, 285, "S/Po", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(bars, 48, 284, 240, G_UI.s_ticks[0]);
	{
		// Po: 0 / 10 / 25 / 50 / 100 % a quarter of the row apart (scale_po_ticks)
		static const char *const C_PO[] = { "0", "10", "25", "50", "100%" };

		for (int i = 0; i < 5; i++)
			G_UI.po_lbl[i] = ui_text(bars, 48 + i * 60 - (i == 0 ? 0 : (i == 4 ? 6 : 5)), 296, C_PO[i], UI_F_SMALL,
				UI_C_LCD_SCALE);
	}
	ui_text(bars, 12, 309, "ALC", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(bars, 48, 309, 120, G_UI.tx_ticks[0]);
	ui_text(bars, 12, 323, "COMP", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(bars, 48, 323, 180, G_UI.tx_ticks[1]);
	ui_text(bars, 88, 332, "5      10      15      20", UI_F_SMALL, UI_C_LCD_SCALE);
	ui_text(bars, 12, 345, "SWR", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(bars, 48, 345, 180, G_UI.tx_ticks[2]);
	ui_text(bars, 56, 354, "1.5    2    2.5    3", UI_F_SMALL, UI_C_LCD_SCALE);

	//
	// SUB: S only
	//
	s_scale(sub_parent(bars), C_SUB_X + 48, 268, true);
	ui_text(sub_parent(bars), C_SUB_X + 34, 285, "S", UI_F_SMALL, UI_C_LCD_DIM);
	meter_row(sub_parent(bars), C_SUB_X + 48, 284, 240, G_UI.s_ticks[1]);

	//
	// Arc meters (Option > Arc meter): one a receiver, in place of the bars
	//
	G_UI.meter_arcs = meter_layer(lcd);
	for (int ms = 0; ms < 2; ms++) {
		G_UI.arc[ms] = ui_arc_create(ms == 0 ? G_UI.meter_arcs : sub_parent(G_UI.meter_arcs), C_ARC_W);
		if (G_UI.arc[ms] != NULL)
			lv_obj_set_pos(ui_arc_obj(G_UI.arc[ms]), ms == 0 ? C_ARC_X_MAIN : C_ARC_X_SUB, C_ARC_Y);
	}
	lv_obj_add_flag(G_UI.meter_arcs, LV_OBJ_FLAG_HIDDEN);
}

// Light the first n ticks of a row (only what changed)
static void ticks_set(lv_obj_t **ticks, int *lit, int n)
{
	const int from = n < *lit ? n : *lit;
	const int to = n > *lit ? n : *lit;

	for (int i = from; i < to && i < C_METER_TICKS; i++)
		lv_obj_set_style_bg_color(ticks[i], lv_color_hex(i < n ? UI_C_LCD_TEXT : UI_C_LCD_DIM), 0);
	*lit = n;
}

static void s_meter_set(int rx, int n)
{
	ticks_set(G_UI.s_ticks[rx], &G_UI.s_lit[rx], n);
}

//
// LCD: one receiver half. off: the x offset of the half
//

static void build_rx(lv_obj_t *lcd, struct rx_lcd *r, int32_t off, bool main_rx)
{
	const int32_t x0 = off + (main_rx ? 0 : 10);

	r->bw = ui_tag(lcd, x0 + 8, 30, 0, "BW ---", UI_TAG_DIM);
	r->sft = ui_tag(lcd, x0 + 96, 30, 0, "SFT     0", UI_TAG_DIM);
	r->ant = ui_tag(lcd, x0 + 8, 54, 0, "ANT1", UI_TAG_DIM);
	r->pamp = ui_tag(lcd, x0 + 104, 54, 0, "P.AMP", UI_TAG_DIM);
	r->att = ui_tag(lcd, x0 + 176, 54, 0, "ATT", UI_TAG_DIM);
	r->notch = ui_tag(lcd, x0 + 238, 54, 0, "NOTCH", UI_TAG_DIM);
	r->agc = ui_tag(lcd, x0 + 44, 78, 0, "AGC", UI_TAG_DIM);
	r->nb = ui_tag(lcd, x0 + 236, 78, 0, "NB", UI_TAG_DIM);
	r->nr = ui_tag(lcd, x0 + 272, 78, 0, "NR", UI_TAG_DIM);
	r->vsc = ui_tag(lcd, x0 + 120, 102, 0, "VSC", UI_TAG_DIM);
	r->ovf = ui_tag(lcd, x0 + 170, 102, 0, "OVF", UI_TAG_DIM);	/* right of VSC: the TX lamp on the left, RIT's offset further right */

	r->mode = ui_tag(lcd, x0 + (main_rx ? 52 : 72), 128, 92, "---", UI_TAG_FILL);
	lv_obj_set_style_text_font(r->mode, UI_F_MODE, 0);
	r->filter = ui_tag(lcd, x0 + (main_rx ? 150 : 170), 130, 66, "FIL-", UI_TAG_BOX);
	lv_label_set_long_mode(r->filter, LV_LABEL_LONG_CLIP);
	r->step = ui_tag(lcd, x0 + (main_rx ? 222 : 242), 130, 0, "TS-100", UI_TAG_BOX);

	if (main_rx) {
		G_UI.rit_tag = ui_tag(lcd, x0 + 306, 130, 0, "RIT", UI_TAG_DIM);
		G_UI.dtx_tag = ui_tag(lcd, x0 + 348, 130, 0, "dTX", UI_TAG_DIM);
		G_UI.rit_hz_tag = ui_tag(lcd, x0 + 306, 102, 78, "+0.00", UI_TAG_DIM);
	}

	// The frequency in fixed digit cells, right-aligned where "00.000.00" ended before: a
	// 1 Hz digit (1Hz), a one-digit MHz or a four-digit one (23 cm: 1298.375.00; the 1 was
	// cut, 2026-11-29) grows or shrinks the text on the left
	{
		const lv_font_t *font = main_rx ? UI_F_FREQ : UI_F_SUBFREQ;
		const int32_t w = ui_digits_width(font, "0000.000.000");
		const int32_t extra = w - ui_digits_width(font, "00.000.00");

		r->freq = ui_digits(lcd, x0 + (main_rx ? 76 : 120) - extra, main_rx ? 160 : 168, w, font,
			main_rx ? UI_C_LCD_TEXT : UI_C_LCD_DIM);
		ui_digits_set(r->freq, "--.---.--");

		// A click on a digit's upper half adds one there, on its lower half takes one
		// off (as libx6100_app's frequency)
		lv_obj_add_flag(r->freq, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(r->freq, on_freq_digit, LV_EVENT_CLICKED, (void *)(intptr_t)(main_rx ? 0 : 1));
	}

	ui_tag(lcd, x0 + (main_rx ? 10 : 40), 208, 0, "MEMO", UI_TAG_BOX);
	r->group_tag = ui_tag(lcd, x0 + (main_rx ? 10 : 40), 228, 0, "GROUP", UI_TAG_BOX);
	r->memo = ui_text(lcd, x0 + (main_rx ? 84 : 112), 210, "--", UI_F_TAG, UI_C_LCD_TEXT);
	r->group_val = ui_text(lcd, x0 + (main_rx ? 84 : 112), 230, "1:", UI_F_TAG, UI_C_LCD_TEXT);
}

//
// D-STAR caller card: a tap closes it till the next caller
//

static void on_dvcard(lv_event_t *e)
{
	(void)e;
	dv_card_close(&G_UI.dvc_timer);
	lv_obj_add_flag(G_UI.dvc, LV_OBJ_FLAG_HIDDEN);
}

//
// D-STAR caller card: a panel over the LCD's middle, the call large, then its message,
// position, distance, the route the rig transmits with, R1 and UR
//

static void build_dvcard(lv_obj_t *lcd)
{
	lv_obj_t *o = lv_obj_create(lcd);
	lv_obj_t *head;

	G_UI.dvc = o;
	lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_align(o, LV_ALIGN_TOP_RIGHT, -8, 48);
	lv_obj_set_style_bg_color(o, lv_color_hex(0x10161c), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(o, lv_color_hex(UI_C_TOOL_ACTIVE), 0);
	lv_obj_set_style_border_width(o, 3, 0);
	lv_obj_set_style_border_side(o, LV_BORDER_SIDE_LEFT, 0);
	lv_obj_set_style_radius(o, 4, 0);
	lv_obj_set_style_pad_all(o, 8, 0);
	lv_obj_set_style_pad_left(o, 14, 0);
	lv_obj_set_style_pad_row(o, 3, 0);
	lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(o, on_dvcard, LV_EVENT_CLICKED, NULL);

	head = lv_obj_create(o);
	lv_obj_remove_style_all(head);
	lv_obj_set_size(head, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
	lv_obj_set_style_pad_column(head, 10, 0);
	lv_obj_remove_flag(head, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(head, LV_OBJ_FLAG_EVENT_BUBBLE);
	G_UI.dvc_call = ui_text(head, 0, 0, "", UI_F_CALL_BIG, UI_C_LCD_TEXT);
	G_UI.dvc_st = ui_text(head, 0, 0, "", UI_F_TAG, UI_C_LCD_DIM);
	G_UI.dvc_body = ui_text(o, 0, 0, "", UI_F_CALL_TAG, UI_C_LCD_TEXT);
	G_UI.dvc_tx = ui_text(o, 0, 0, "", UI_F_CALL_TAG, UI_C_TOOL_ACTIVE);
	G_UI.dvc_rpt = ui_text(o, 0, 0, "", UI_F_CALL_TAG, UI_C_LCD_SCALE);
	lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void build_lcd(lv_obj_t *body)
{
	static const char *const C_MODES[] = { "SSB", "CW", "RTTY", "PSK", "AM", "FM", "DV" };
	lv_obj_t *frame = ui_panel(body, C_LCD_X - 4, C_LCD_Y - 2, C_LCD_W + 8, 420, NULL);
	lv_obj_t *lcd = ui_box(frame, 3, 2, C_LCD_W, C_LCD_H, UI_C_LCD_BG);

	G_UI.lcd = lcd;
	ui_text(lcd, 10, 6, "wfba2", UI_F_TAG, UI_C_LCD_TEXT);
	G_UI.model = ui_text(lcd, 400, 8, "REMOTE CONTROL SOFTWARE", UI_F_TEXT, UI_C_LCD_TEXT);

	G_UI.tx_lamp = ui_tag(lcd, 10, 118, 34, "TX", UI_TAG_DIM);
	G_UI.rx_lamp = ui_tag(lcd, 10, 140, 34, "RX", UI_TAG_DIM);

	build_rx(lcd, &G_UI.rx[0], 0, true);
	build_rx(sub_parent(lcd), &G_UI.rx[1], C_SUB_X, false);

	G_UI.dualw_tag = ui_tag(sub_parent(lcd), 290, 176, 86, "DUAL-W", UI_TAG_DIM);
	G_UI.split_tag = ui_tag(lcd, G_UI.single ? 562 : 290, G_UI.single ? 128 : 224, 86, "SPLIT", UI_TAG_DIM);
	if (G_UI.single)
		G_UI.dup_tag = ui_tag(lcd, 478, 128, 76, "DUP", UI_TAG_DIM);
	if (G_UI.single)
		G_UI.tone_tag = ui_tag(lcd, 400, 128, 70, "TONE", UI_TAG_DIM);
	G_UI.tbw_tag = ui_tag(lcd, 370, 340, 0, "TBW", UI_TAG_DIM);
	G_UI.bkin_tag = ui_tag(lcd, 476, 340, 0, "BKIN", UI_TAG_DIM);
	{
		// Vd / Id right of BKIN (13.8V  1.2A: the units name them), fixed cells so nothing moves
		const int32_t w = ui_digits_width(UI_F_TEXT, "00.0V  00.0A");

		G_UI.supply = ui_digits(lcd, C_LCD_W - w - 8, 344, w, UI_F_TEXT, UI_C_LCD_TEXT);
	}
	build_meters(lcd);

	ui_text(frame, 0, C_LCD_H + 4, "MODE", UI_F_BUTTON, UI_C_PANEL_TITLE);
	lv_obj_set_width(lv_obj_get_child(frame, -1), C_LCD_W + 8);
	lv_obj_set_style_text_align(lv_obj_get_child(frame, -1), LV_TEXT_ALIGN_CENTER, 0);
	// DV where the rig has it (IC-705): seven keys, closer together
	G_UI.n_mode_keys = ctl_mode_num(G_BUILD_DEF, "DV") >= 0 ? 7 : 6;
	for (size_t i = 0; i < G_UI.n_mode_keys; i++) {
		const int32_t step = G_UI.n_mode_keys == 7 ? 95 : 113;

		G_UI.btn_mode[i] = ui_button(frame, 14 + (int32_t)i * step, C_LCD_H + 24, 75, 22, C_MODES[i], false);
		ui_button_on_click(G_UI.btn_mode[i], on_mode, key(C_MODES[i]));
	}
	build_dvcard(lcd);
}

//
// Band column: the selected receiver to its last frequency on that band; the keys from
// the rig file
//

static void build_band(lv_obj_t *body)
{
	const char *keys[16];
	const size_t n = ctl_band_keys(G_BUILD_DEF, keys, sizeof(keys) / sizeof(keys[0]));
	const int32_t step = n > 11 ? (int32_t)(344 / n) + 1 : 31;
	lv_obj_t *p = ui_panel(body, 774, 10, 70, 410, "BAND");

	// The rig file's bands (HF, 4 m, 2 m, 70 cm, 23 cm as the rig has them), GENE at the foot
	for (size_t i = 0; i < n; i++) {
		lv_obj_t *b = ui_button(p, 9, 30 + (int32_t)i * step, 52, 20, keys[i], false);

		ui_button_on_click(b, on_band, key(keys[i]));
		lv_obj_add_event_cb(b, on_band_long, LV_EVENT_LONG_PRESSED, key(keys[i]));	/* the registers */
	}
	ui_button_on_click(ui_button(p, 9, 383, 52, 20, "GENE", false), on_band, key("GENE"));
}

//
// FILTER / NOTCH panel (MAIN left, SUB right; one column for one receiver)
//

static void build_filter(lv_obj_t *body)
{
	lv_obj_t *p = ui_panel(body, 854, 10, 238, 410, "FILTER");

	for (int side = 0; side < 2; side++) {
		// One receiver: a single column in the middle with NOTCH 1 / NOTCH 2 (RS-BA1 for
		// the IC-705: the second notch dim, no rig here has one), the SUB one in the sink
		const bool one = G_UI.single && side == 0;
		lv_obj_t *q = side == 1 ? sub_parent(p) : p;
		const int32_t x = G_UI.single ? 82 : (side == 0 ? 20 : 144);
		const enum bind_rx rx = side == 0 ? B_MAIN : B_SUB;
		const int32_t y_apf = one ? 300 : 273;

		ui_button_on_click(ui_button(q, x, 30, 74, 20, "FILTER", false), on_filter, (void *)(intptr_t)side);
		bind(ui_slider(q, x + 4, 76, 66, 128), CTL_PBT_INNER, rx);
		bind(ui_slider(q, x + 4, 103, 66, 128), CTL_PBT_OUTER, rx);
		G_UI.btn_pbt_clr[side] = ui_button(q, x, 122, 74, 20, "PBT-CLR", true);
		ui_button_on_click(G_UI.btn_pbt_clr[side], on_pbt_clr, (void *)(intptr_t)side);
		if (one) {
			bind(ui_slider(q, x + 4, 180, 66, 128), CTL_NOTCH_POS, B_RIG);
			later(ui_slider(q, x + 4, 214, 66, 128));
			bind(ui_button(q, x, 236, 74, 20, "NOTCH1", true), CTL_NOTCH, rx);
			later(ui_button(q, x, 264, 74, 20, "NOTCH2", true));
		} else {
			bind(ui_slider(q, x + 4, 196, 66, 128), CTL_NOTCH_POS, B_RIG);
			bind(ui_button(q, x, 214, 74, 20, "NOTCH", true), CTL_NOTCH, rx);
		}
		G_UI.btn_apf[side] = bind(ui_button(q, x, y_apf, 74, 20, "APF", true), CTL_APF, rx);
		G_UI.btn_tpf[side] = bind(ui_button(q, x, y_apf + 31, 74, 20, "TPF", true), CTL_TPF, rx);
		bind(ui_button(q, x, y_apf + 63, 74, 20, "DIGI-SEL", true), CTL_DIGISEL, rx);
		if (G_UI.single)
			continue;	/* TONE / VSC: the SIGNALING panel */
		if (side == 0) {
			G_UI.btn_tone = ui_button(p, x, 381, 74, 20, "TONE", true);
			ui_button_on_click(G_UI.btn_tone, on_tone, NULL);
		} else {
			G_UI.btn_vsc = bind(ui_button(p, x, 381, 74, 20, "VSC", true), CTL_VSC, B_ACTIVE);
		}
	}
	if (G_UI.single) {
		ui_text(p, 92, 54, "TWIN-PBT", UI_F_SMALL, UI_C_PANEL_TITLE);
		ui_text(p, 98, 162, "NOTCH 1", UI_F_SMALL, UI_C_PANEL_TITLE);
		ui_text(p, 98, 196, "NOTCH 2", UI_F_SMALL, UI_C_PANEL_TITLE);
	} else {
		ui_text(p, 40, 54, "MAIN --- TWIN-PBT --- SUB", UI_F_SMALL, UI_C_PANEL_TITLE);
		ui_text(p, 52, 172, "MAIN --- NOTCH --- SUB", UI_F_SMALL, UI_C_PANEL_TITLE);
	}
}

//
// Lower panels
//

//
// AF and MUTE: wfba2's own level per receiver (the RX audio), not the rig's AF gain
//

static void local_changed(void)
{
	if (G_UI.ev != NULL && G_UI.ev->local_audio_changed != NULL)
		G_UI.ev->local_audio_changed();
}

// CHANGE (2026-12-22): MAIN and SUB swapped with their SQL, RF gain, AF and MUTE; wfba2's
// AF / MUTE saved
static void on_change(lv_event_t *e)
{
	(void)e;
	if (link_swap_main_sub() == 0)
		local_changed();
}

static void on_local_af(lv_event_t *e)
{
	const int ms = (int)(intptr_t)lv_event_get_user_data(e);

	link_set_local_af(ms, (int)lv_slider_get_value(G_UI.local_af[ms]));
	local_changed();
}

static void on_local_mute(lv_event_t *e)
{
	const int ms = (int)(intptr_t)lv_event_get_user_data(e);

	link_set_local_mute(ms, !link_local_mute(ms));
	ui_button_set_led(G_UI.local_mute[ms], link_local_mute(ms));
	local_changed();
}

static void build_gains(lv_obj_t *body, int32_t x, const char *title, enum bind_rx rx)
{
	const int ms = rx == B_SUB ? 1 : 0;
	lv_obj_t *p = ui_panel(body, x, 475, 168, 163, title);

	ui_text(p, 62, 26, "RF GAIN", UI_F_SMALL, UI_C_PANEL_TITLE);
	bind(ui_slider(p, 24, 44, 120, 230), CTL_RF_GAIN, rx);
	ui_text(p, 76, 60, "SQL", UI_F_SMALL, UI_C_PANEL_TITLE);
	bind(ui_slider(p, 24, 78, 120, 40), CTL_SQL, rx);
	ui_text(p, 80, 94, "AF", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_UI.local_af[ms] = ui_slider(p, 24, 112, 120, link_local_af(ms));
	lv_obj_add_event_cb(G_UI.local_af[ms], on_local_af, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)ms);
	G_UI.local_mute[ms] = ui_button(p, 46, 132, 74, 20, "MUTE", true);
	ui_button_on_click(G_UI.local_mute[ms], on_local_mute, (void *)(intptr_t)ms);
}

//
// One receiver: SPLIT and DUP from Split/Duplex (0F: 00 off, 01 split, 10 simplex,
// 11 DUP-, 12 DUP+); DUP steps DUP- -> DUP+ -> off
//

#define C_DUP_OFF	0x10
#define C_DUP_MINUS	0x11
#define C_DUP_PLUS	0x12

static int split_value(void)
{
	return G_UI.split_v;
}

// SPLIT: on goes off; else on a rig with a duplex offset (IC-9700, IC-705) in the
// two-receiver layout DUP- / DUP+ / off in turn (it has no DUP button), elsewhere split
// on (2026-12-06, as the app). A long press: the split TX frequency, or with duplex on
// the offset, typed in
static void on_split(lv_event_t *e)
{
	const int v = split_value();

	(void)e;
	if (G_UI.long_pressed) {
		G_UI.long_pressed = false;
		return;
	}
	if (v == 1)
		link_control_set(CTL_SPLIT, 0, 0);
	else if (!G_UI.single && link_has_command("Send Freq Offset"))
		link_control_set(CTL_SPLIT, 0, v == C_DUP_MINUS ? C_DUP_PLUS : v == C_DUP_PLUS ? C_DUP_OFF : C_DUP_MINUS);
	else
		link_control_set(CTL_SPLIT, 0, 1);
}

static void on_dup(lv_event_t *e)
{
	const int v = split_value();

	(void)e;
	if (G_UI.long_pressed) {
		G_UI.long_pressed = false;
		return;
	}
	link_control_set(CTL_SPLIT, 0, v == C_DUP_MINUS ? C_DUP_PLUS : v == C_DUP_PLUS ? C_DUP_OFF : C_DUP_MINUS);
}

static void on_split_long(lv_event_t *e)
{
	const int v = split_value();

	(void)e;
	G_UI.long_pressed = true;
	entry_open((v == C_DUP_MINUS || v == C_DUP_PLUS) && link_has_command("Send Freq Offset"));
}

static void on_dup_long(lv_event_t *e)
{
	(void)e;
	G_UI.long_pressed = true;
	if (link_has_command("Send Freq Offset"))
		entry_open(true);
}

//
// RX GAIN (2026-12-12): the received audio after AF, 0 to +24 dB (100-1600 %), live, for
// rigs whose LAN audio is low (most send it at their AF output level, 50 % by default);
// the connection keeps it (main.c saves it)
//

static unsigned int rx_gain_pct(int32_t db)
{
	return (unsigned int)lroundf(100.0f * powf(10.0f, (float)db / 20.0f));
}

static int32_t rx_gain_db(unsigned int pct)
{
	return (int32_t)lroundf(20.0f * log10f((float)(pct < 100u ? 100u : pct) / 100.0f));
}

static void rx_gain_label(int32_t db)
{
	char t[16];

	snprintf(t, sizeof(t), "+%d dB", (int)db);
	if (G_UI.rx_gain_val != NULL && strcmp(lv_label_get_text(G_UI.rx_gain_val), t) != 0)
		lv_label_set_text(G_UI.rx_gain_val, t);
}

static void on_rx_gain(lv_event_t *e)
{
	const int32_t db = lv_slider_get_value(lv_event_get_target(e));

	link_set_rx_gain(rx_gain_pct(db));
	rx_gain_label(db);
}

static lv_obj_t *rx_gain_slider(lv_obj_t *p, int32_t x, int32_t y, int32_t w)
{
	lv_obj_t *s = ui_slider(p, x, y, w, 0);

	lv_slider_set_range(s, 0, 24);
	lv_slider_set_value(s, rx_gain_db(link_get_rx_gain()), LV_ANIM_OFF);
	lv_obj_add_event_cb(s, on_rx_gain, LV_EVENT_VALUE_CHANGED, NULL);
	return s;
}

// The slider as the connection has it (a connect, another connection), not while held
static void update_rx_gain(void)
{
	const int32_t db = rx_gain_db(link_get_rx_gain());

	if (G_UI.rx_gain == NULL || lv_obj_has_state(G_UI.rx_gain, LV_STATE_PRESSED) || ui_sdl_wheel_recent(G_UI.rx_gain))
		return;
	if (lv_slider_get_value(G_UI.rx_gain) != db)
		lv_slider_set_value(G_UI.rx_gain, db, LV_ANIM_OFF);
	rx_gain_label(lv_slider_get_value(G_UI.rx_gain));
}

// Supply (core addition 74, 2026-12-13): the rig's Vd, and Id where it has one (none on
// the X6100), in the LCD's bottom row: an IC-705 on an almost empty battery dropped its WLAN
static void update_supply(const struct radio_state *st, bool on)
{
	const struct radio_meter_value *vd = &st->meter[RADIO_METER_VD];
	const struct radio_meter_value *id = &st->meter[RADIO_METER_ID];
	char t[40] = "";

	if (G_UI.supply == NULL)
		return;
	if (on && vd->valid && id->valid)
		snprintf(t, sizeof(t), "%4.1fV  %4.1fA", vd->cal, id->cal);
	else if (on && vd->valid)
		snprintf(t, sizeof(t), "%4.1fV       ", vd->cal);	/* where V stands with Id */
	ui_digits_set(G_UI.supply, t);
}

// CW PITCH readout: the slider's own value (the rig's, or the one being dragged) in Hz
static void update_pitch_val(void)
{
	char t[16];

	if (G_UI.pitch == NULL || G_UI.pitch_val == NULL)
		return;
	snprintf(t, sizeof(t), "%d Hz", (int)lv_slider_get_value(G_UI.pitch));
	if (strcmp(lv_label_get_text(G_UI.pitch_val), t) != 0)
		lv_label_set_text(G_UI.pitch_val, t);
}

static void build_lower(lv_obj_t *body)
{
	lv_obj_t *p;
	lv_obj_t *s;

	//
	// RF POWER / CW PITCH (in Hz) / RX GAIN on top and the gains a column per receiver,
	// the same on every rig (2026-12-13: one receiver had its own panel, the sliders moved
	// on connect); one receiver: no SUB column (built out of sight), its place left empty
	//
	p = ui_panel(body, 102, 428, 354, 40, NULL);
	ui_text(p, 6, 4, "RF POWER", UI_F_SMALL, UI_C_PANEL_TITLE);	/* three columns (2026-12-12) */
	G_UI.pwr_val = ui_text(p, 68, 4, "", UI_F_SMALL, UI_C_LCD_TEXT);
	bind(ui_slider(p, 14, 24, 96, 20), CTL_RF_POWER, B_RIG);
	ui_text(p, 140, 4, "PITCH", UI_F_SMALL, UI_C_PANEL_TITLE);	/* short: the Hz beside it */
	G_UI.pitch_val = ui_text(p, 176, 4, "", UI_F_SMALL, UI_C_LCD_TEXT);
	s = ui_slider(p, 128, 24, 96, 600);
	lv_slider_set_range(s, 300, 900);
	lv_slider_set_value(s, 600, LV_ANIM_OFF);
	G_UI.pitch = bind(s, CTL_CW_PITCH, B_RIG);
	ui_text(p, 246, 4, "RX GAIN", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_UI.rx_gain_val = ui_text(p, 294, 4, "", UI_F_SMALL, UI_C_LCD_TEXT);
	G_UI.rx_gain = rx_gain_slider(p, 242, 24, 96);
	build_gains(body, 102, "MAIN", B_MAIN);
	if (G_UI.single)
		build_gains(G_UI.sink, 0, "SUB", B_SUB);
	else
		build_gains(body, 288, "SUB", B_SUB);

	//
	// DUAL-W / SPLIT (two receivers) and MEMORY
	//
	p = ui_panel(body, 473, 428, 194, 210, NULL);
	if (!G_UI.single) {
		bind(ui_button(p, 12, 8, 76, 22, "DUAL-W", true), CTL_DUAL_W, B_RIG);
		G_UI.btn_split = ui_button(p, 106, 8, 76, 22, "SPLIT", true);
		ui_button_on_click(G_UI.btn_split, on_split, NULL);
		lv_obj_add_event_cb(G_UI.btn_split, on_split_long, LV_EVENT_LONG_PRESSED, NULL);
	}
	ui_text(p, 0, 50, "MEMORY", UI_F_BUTTON, UI_C_PANEL_TITLE);
	lv_obj_set_width(lv_obj_get_child(p, -1), 194);
	lv_obj_set_style_text_align(lv_obj_get_child(p, -1), LV_TEXT_ALIGN_CENTER, 0);
	ui_button_on_click(ui_button(p, 12, 76, 72, 22, "MP-W", false), on_memo_pad, (void *)(intptr_t)1);
	ui_button_on_click(ui_button(p, 106, 76, 72, 22, "MP-R", false), on_memo_pad, (void *)(intptr_t)0);
	ui_text(p, 26, 106, "MEMO", UI_F_TEXT, UI_C_PANEL_TITLE);
	ui_text(p, 116, 106, "GROUP", UI_F_TEXT, UI_C_PANEL_TITLE);
	ui_button_on_click(ui_button(p, 12, 124, 34, 22, LV_SYMBOL_DOWN, false), on_memo_step, (void *)(intptr_t)-1);
	ui_button_on_click(ui_button(p, 52, 124, 34, 22, LV_SYMBOL_UP, false), on_memo_step, (void *)(intptr_t)1);
	G_UI.btn_group[0] = ui_button(p, 106, 124, 34, 22, LV_SYMBOL_DOWN, false);	/* addition 60 */
	ui_button_on_click(G_UI.btn_group[0], on_group_step, (void *)(intptr_t)-1);
	G_UI.btn_group[1] = ui_button(p, 146, 124, 34, 22, LV_SYMBOL_UP, false);
	ui_button_on_click(G_UI.btn_group[1], on_group_step, (void *)(intptr_t)1);
	ui_text(p, 12, 148, "DOWN   UP", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_text(p, 106, 148, "DOWN   UP", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_button_on_click(ui_button(p, 12, 172, 72, 22, "MW", false), on_mw, NULL);
	ui_button_on_click(ui_button(p, 106, 172, 72, 22, "M-CLR", false), on_mclr, NULL);

	//
	// VFO: MAIN / SUB, M=S, CHANGE (two receivers) or SPLIT, DUP, A/B, A=B (one, as
	// RS-BA1 for the IC-705); XFC (AFC for one), 1Hz, TS and the main dial
	//
	p = ui_panel(body, 682, 428, 200, 210, NULL);
	G_UI.btn_select[0] = ui_button(sub_parent(p), 10, 8, 76, 22, "MAIN", true);
	ui_button_on_click(G_UI.btn_select[0], on_select, (void *)(intptr_t)0);
	G_UI.btn_select[1] = ui_button(sub_parent(p), 116, 8, 76, 22, "SUB", true);
	ui_button_on_click(G_UI.btn_select[1], on_select, (void *)(intptr_t)1);
	if (G_UI.single) {
		G_UI.btn_split = ui_button(p, 10, 8, 76, 22, "SPLIT", true);
		ui_button_on_click(G_UI.btn_split, on_split, NULL);
		lv_obj_add_event_cb(G_UI.btn_split, on_split_long, LV_EVENT_LONG_PRESSED, NULL);
		G_UI.btn_dup = ui_button(p, 116, 8, 76, 22, "DUP", true);
		ui_button_on_click(G_UI.btn_dup, on_dup, NULL);
		lv_obj_add_event_cb(G_UI.btn_dup, on_dup_long, LV_EVENT_LONG_PRESSED, NULL);
		ui_button_on_click(ui_button(p, 10, 40, 76, 22, "A/B", false), on_command, key("VFO Swap A/B"));
		ui_button_on_click(ui_button(p, 116, 40, 76, 22, "A=B", false), on_command, key("VFO Equal AB"));
		bind(ui_button(p, 10, 76, 50, 22, "XFC", true), CTL_XFC, B_RIG);
		later(ui_button(p, 10, 108, 50, 22, "AFC", true));
	} else {
		ui_button_on_click(ui_button(p, 10, 40, 76, 22, "M=S", false), on_command, key("VFO Equal MS"));
		ui_button_on_click(ui_button(p, 116, 40, 76, 22, "CHANGE", false), on_change, NULL);
		bind(ui_button(p, 10, 82, 50, 22, "XFC", true), CTL_XFC, B_RIG);
		G_UI.btn_finp = ui_button(p, 10, 114, 50, 22, "F-INP", true);	/* 2026-12-11 */
		ui_button_on_click(G_UI.btn_finp, on_finp, NULL);
	}
	G_UI.btn_1hz = ui_button(p, 10, 146, 50, 22, "1Hz", true);
	ui_button_on_click(G_UI.btn_1hz, on_1hz, NULL);
	ui_button_on_click(ui_button(p, 10, 180, 50, 22, "TS", false), on_ts, (void *)(intptr_t)0);
	G_UI.dial[0] = ui_dial(p, 70, 74, 120);
	lv_obj_add_event_cb(G_UI.dial[0], on_dial, LV_EVENT_ALL, (void *)(intptr_t)0);

	//
	// RIT / dTX / CLEAR and the RIT dial (10 Hz a step)
	//
	p = ui_panel(body, 895, 428, 197, 100, NULL);
	bind(ui_button(p, 12, 8, 74, 20, "RIT", true), CTL_RIT, B_RIG);
	bind(ui_button(p, 12, 38, 74, 20, "dTX", true), CTL_DTX, B_RIG);
	ui_button_on_click(ui_button(p, 12, 68, 74, 20, "CLEAR", false), on_rit_clear, NULL);
	ui_text(p, 126, 6, "RIT", UI_F_SMALL, UI_C_PANEL_TITLE);
	G_UI.dial[C_DIAL_RIT] = ui_dial(p, 108, 22, 60);
	lv_obj_add_event_cb(G_UI.dial[C_DIAL_RIT], on_dial, LV_EVENT_ALL, (void *)(intptr_t)C_DIAL_RIT);

	//
	// Two receivers: the SUB dial and TS. One: SIGNALING (TONE, VSC), as RS-BA1
	//
	p = ui_panel(body, 895, 538, 197, 100, G_UI.single ? "SIGNALING" : NULL);
	G_UI.dial[1] = ui_dial(sub_parent(p), 96, 8, 84);
	lv_obj_add_event_cb(G_UI.dial[1], on_dial, LV_EVENT_ALL, (void *)(intptr_t)1);
	if (G_UI.single) {
		G_UI.btn_tone = ui_button(p, 14, 44, 80, 22, "TON/DSQ", true);
		ui_button_on_click(G_UI.btn_tone, on_tone, NULL);
		G_UI.btn_vsc = bind(ui_button(p, 104, 44, 80, 22, "VSC", true), CTL_VSC, B_ACTIVE);
		G_UI.btn_finp = ui_button(p, 14, 72, 80, 22, "F-INP", true);	/* 2026-12-11 */
		ui_button_on_click(G_UI.btn_finp, on_finp, NULL);
	} else {
		ui_button_on_click(ui_button(p, 38, 70, 50, 22, "TS", false), on_ts, (void *)(intptr_t)1);
	}
}

//
// Window
//

//
// The body for the rig in use: two receivers (RS-BA1 for the IC-7610) or one (as RS-BA1
// for the IC-705: one LCD, one FILTER column, SPLIT / DUP / A/B / A=B, SIGNALING, one
// gain panel, one dial, one Scope). Built again when another rig connects; what lives
// outside the body (menu, toolbar, status bar, the settings it shows) is kept
//

static void rebuild_body(bool single, const struct rig_def *def, int model)
{
	struct ui_main keep = G_UI;

	if (G_UI.body != NULL) {
		for (int ms = 0; ms < 2; ms++)
			ui_arc_destroy(G_UI.arc[ms]);	/* their canvases first, the body after */
		lv_obj_delete(G_UI.body);
	}
	memset(&G_UI, 0, sizeof(G_UI));
	G_UI.ev = keep.ev;
	G_UI.tool_connect_tile = keep.tool_connect_tile;
	G_UI.tool_cw = keep.tool_cw;
	G_UI.tool_remote = keep.tool_remote;
	G_UI.tool_remote_text = keep.tool_remote_text;
	G_UI.rig_on = keep.rig_on;
	G_UI.remote_confirm = keep.remote_confirm;
	G_UI.power_on_sent = keep.power_on_sent;
	G_UI.tool_connect_text = keep.tool_connect_text;
	memcpy(G_UI.tool_scope_tile, keep.tool_scope_tile, sizeof(G_UI.tool_scope_tile));
	memcpy(G_UI.tool_scope_cap, keep.tool_scope_cap, sizeof(G_UI.tool_scope_cap));
	G_UI.tool_ascope_tile = keep.tool_ascope_tile;
	G_UI.tool_ascope_cap = keep.tool_ascope_cap;
	G_UI.tool_dstar_tile = keep.tool_dstar_tile;
	G_UI.tool_dstar_cap = keep.tool_dstar_cap;
	G_UI.tool_fdv_tile = keep.tool_fdv_tile;
	G_UI.tool_fdv_cap = keep.tool_fdv_cap;
	G_UI.tool_c4fm_tile = keep.tool_c4fm_tile;
	G_UI.tool_c4fm_cap = keep.tool_c4fm_cap;
	G_UI.tool_fdv_state = -1;
	G_UI.tool_c4fm_state = -1;
	memcpy(G_UI.tool_tail, keep.tool_tail, sizeof(G_UI.tool_tail));
	memcpy(G_UI.tool_tail_cap, keep.tool_tail_cap, sizeof(G_UI.tool_tail_cap));
	memcpy(G_UI.scope_open, keep.scope_open, sizeof(G_UI.scope_open));
	memcpy(G_UI.menu_title, keep.menu_title, sizeof(G_UI.menu_title));
	G_UI.menu_catcher = keep.menu_catcher;
	G_UI.menu_open = keep.menu_open;
	G_UI.page = keep.page;
	G_UI.menubar = keep.menubar;
	G_UI.toolbar = keep.toolbar;
	G_UI.statusbar = keep.statusbar;
	G_UI.status = keep.status;
	G_UI.clock = keep.clock;
	G_UI.clock_w = keep.clock_w;
	G_UI.clock_sec = keep.clock_sec;
	G_UI.net = keep.net;
	G_UI.net_w = keep.net_w;
	G_UI.bar_w = keep.bar_w;
	G_UI.net_shown = keep.net_shown;
	G_UI.meter_arc = keep.meter_arc;
	G_UI.one_hz = keep.one_hz;

	G_UI.single = single;
	G_UI.layout_model = model;
	G_BUILD_DEF = def;

	G_UI.body = ui_box(G_UI.page, 0, C_BODY_Y, UI_MAIN_W, C_BODY_H, UI_C_BODY_BG);
	lv_obj_move_background(G_UI.body);
	if (single) {
		G_UI.sink = lv_obj_create(G_UI.body);
		lv_obj_add_flag(G_UI.sink, LV_OBJ_FLAG_HIDDEN);
	}
	build_left(G_UI.body);
	build_lcd(G_UI.body);
	build_band(G_UI.body);
	build_filter(G_UI.body);
	build_lower(G_UI.body);
	build_mic_panel(G_UI.body);
	build_entry_panel(G_UI.body);
	build_finp_panel(G_UI.body);
	build_reg_panel(G_UI.body);
	G_BUILD_DEF = NULL;

	// One receiver, or one scope MAIN or SUB (IC-9700, IC-7110; 2026-12-18, was greyed out):
	// no Scope(SUB) tile, the rest moves up. The first stays Scope(MAIN) (2026-12-06:
	// "Scope" alone read as unclear next to Scope(Audio))
	G_UI.no_sub_scope = single || link_def_one_scope(def);
	lv_label_set_text(G_UI.tool_scope_cap[0], "Scope(MAIN)");
	lv_obj_update_flag(G_UI.tool_scope_tile[1], LV_OBJ_FLAG_HIDDEN, G_UI.no_sub_scope);
	lv_obj_update_flag(G_UI.tool_scope_cap[1], LV_OBJ_FLAG_HIDDEN, G_UI.no_sub_scope);
	lv_obj_set_x(G_UI.tool_ascope_tile, 556 - (G_UI.no_sub_scope ? 78 : 0) + 10);
	lv_obj_set_x(G_UI.tool_ascope_cap, 556 - (G_UI.no_sub_scope ? 78 : 0) - 5);
	// D-STAR (2026-12-10): a tile after Scope(Audio) on a rig with D-STAR call signs, the
	// tiles after it one along
	{
		const bool dv = def != NULL && rigfile_cmd(def, "DV TX Call") != NULL;
		const int32_t x = 634 - (G_UI.no_sub_scope ? 78 : 0);

		lv_obj_update_flag(G_UI.tool_dstar_tile, LV_OBJ_FLAG_HIDDEN, !dv);
		lv_obj_update_flag(G_UI.tool_dstar_cap, LV_OBJ_FLAG_HIDDEN, !dv);
		// FreeDV (2026-12-24): after D-STAR (or Scope(Audio)), when built with RADE
		const bool fdv = fdv_available();
		const int32_t xf = x + (dv ? 78 : 0);

		lv_obj_set_x(G_UI.tool_dstar_tile, x + 10);
		lv_obj_set_x(G_UI.tool_dstar_cap, x - 5);
		lv_obj_update_flag(G_UI.tool_fdv_tile, LV_OBJ_FLAG_HIDDEN, !fdv);
		lv_obj_update_flag(G_UI.tool_fdv_cap, LV_OBJ_FLAG_HIDDEN, !fdv);
		lv_obj_set_x(G_UI.tool_fdv_tile, xf + 10);
		lv_obj_set_x(G_UI.tool_fdv_cap, xf - 5);
		// C4FM (2027-01-02): after FreeDV, always
		const int32_t x4 = xf + (fdv ? 78 : 0);

		lv_obj_set_x(G_UI.tool_c4fm_tile, x4 + 10);
		lv_obj_set_x(G_UI.tool_c4fm_cap, x4 - 5);
		for (int i = 0; i < 3; i++) {
			const int32_t xt = x4 + 78 + i * 78;

			lv_obj_set_x(G_UI.tool_tail[i], xt + 10);
			lv_obj_set_x(G_UI.tool_tail_cap[i], xt - 5);
		}
	}
	ui_main_set_meter_arc(G_UI.meter_arc);
	ui_button_set_led(G_UI.btn_1hz, G_UI.one_hz);
}

static void status_width(void);	/* below */

void ui_main_create(lv_obj_t *page, const struct ui_main_events *ev)
{
	lv_obj_t *root = lv_obj_get_parent(page);

	memset(&G_UI, 0, sizeof(G_UI));
	G_UI.ev = ev;
	G_UI.page = page;

	// The screen: the body colour where the page does not reach; the menu bar, the
	// toolbar and the status bar across its whole width (ui_main_fit)
	lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_bg_color(root, lv_color_hex(UI_C_BODY_BG), 0);
	lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

	build_menu(root);
	build_toolbar(root);
	G_UI.statusbar = ui_box(root, 0, C_STATUS_Y, UI_MAIN_W, C_STATUS_H, UI_C_STATUS_BG);
	G_UI.status = ui_text(G_UI.statusbar, 8, 3, "Disconnected", UI_F_TEXT, UI_C_STATUS_TEXT);
	lv_label_set_long_mode(G_UI.status, LV_LABEL_LONG_CLIP);
	// The clock at the right end (ui_main_fit keeps it there), in fixed digit cells
	G_UI.clock_w = ui_digits_width(UI_F_TEXT, "UTC 0000-00-00T00:00:00Z LT 0000-00-00T00:00:00+00:00");
	G_UI.clock = ui_digits(G_UI.statusbar, UI_MAIN_W - G_UI.clock_w - 8, 3, G_UI.clock_w, UI_F_TEXT,
		UI_C_STATUS_TEXT);
	G_UI.net_w = ui_digits_width(UI_F_TEXT, "latency 0000 ms | rtt 000 ms | loss 00000 / 0000000");
	G_UI.net = ui_digits(G_UI.statusbar, UI_MAIN_W - G_UI.clock_w - G_UI.net_w - 32, 3, G_UI.net_w, UI_F_TEXT,
		UI_C_STATUS_TEXT);
	status_width();
	build_menu_catcher(root);

	// Two receivers until a rig says otherwise
	rebuild_body(false, NULL, -1);
	ui_main_update(NULL);
}


// The status text up to the network figures while they show, else up to the clock
// (2026-12-10: "Connecting to IC9700: IC-9700 busy (no client), retrying" was cut short
// beside empty network figures)
static void status_width(void)
{
	const int32_t w = G_UI.bar_w > 0 ? G_UI.bar_w : UI_MAIN_W;

	lv_obj_set_width(G_UI.status, w - G_UI.clock_w - (G_UI.net_shown ? G_UI.net_w + 48 : 24));
}
void ui_main_fit(int32_t w, int32_t h)
{
	// The page (the RS-BA1 body) in the middle; the bars as wide as the window, the
	// status bar at its foot
	lv_obj_set_x(G_UI.page, (w - UI_MAIN_W) / 2);
	lv_obj_set_width(G_UI.menubar, w);
	lv_obj_set_width(G_UI.toolbar, w);
	lv_obj_set_pos(G_UI.statusbar, 0, h - C_STATUS_H);
	lv_obj_set_width(G_UI.statusbar, w);
	lv_obj_set_x(G_UI.clock, w - G_UI.clock_w - 8);
	lv_obj_set_x(G_UI.net, w - G_UI.clock_w - G_UI.net_w - 32);
	G_UI.bar_w = w;
	status_width();
	lv_obj_set_size(G_UI.menu_catcher, w, h - C_MENU_H);
	for (int ms = 0; ms < 2; ms++)
		ui_arc_refresh(G_UI.arc[ms]);
}

void ui_main_set_status(const char *text)
{
	if (strcmp(lv_label_get_text(G_UI.status), text) != 0)
		lv_label_set_text(G_UI.status, text);
}

//
// The saved connection Connect uses, shown after "Disconnected" (the profile picked
// in Connect Set, or the one connected last)
//

void ui_main_set_profile(const char *label)
{
	snprintf(G_UI.profile, sizeof(G_UI.profile), "%s", label != NULL ? label : "");
}

//
// One receiver half: frequency (RS-BA1 style, 1 Hz digit with 1Hz on), mode,
// filter, tuning step and the receiver's tags. ms: MAIN (0) or SUB (1)
//


static void set_label(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0)
		lv_label_set_text(label, text);
}

static void update_rx_tags(struct rx_lcd *r, const struct radio_state *st, int ms, bool on)
{
	char t[32];
	int v = 0;
	int w = 0;
	const struct radio_value *fw = &st->rx[ms].filter_width;
	const bool selected = !st->rx_selected.valid || st->rx_selected.value == ms || st->receivers < 2;

	// BW and SFT
	if (on && st->rx[link_rx_index(st, ms)].mode[0].valid && strcmp(st->rx[link_rx_index(st, ms)].mode[0].name, "WFM") == 0) {
		ui_tag_set(r->bw, "BW 200k", UI_TAG_BOX);	/* WFM: a broadcast channel, no filter to choose */
	} else if (on && (fw->valid || (selected && st->filter_width.valid))) {
		ctl_bw_text(fw->valid ? fw->value : st->filter_width.value, t, sizeof(t));
		ui_tag_set(r->bw, t, UI_TAG_BOX);
	} else {
		ui_tag_set(r->bw, "BW ---", UI_TAG_DIM);
	}
	if (on && ctl_get(st, CTL_PBT_INNER, ms, &v) && ctl_get(st, CTL_PBT_OUTER, ms, &w)) {
		ctl_shift_text(v, w, t, sizeof(t));
		ui_tag_set(r->sft, t, UI_TAG_BOX);
	} else {
		ui_tag_set(r->sft, "SFT     0", UI_TAG_DIM);
	}

	// ANT, P.AMP, ATT, NOTCH
	if (on && ctl_get(st, CTL_ANT, ms, &v)) {
		int rx_ant = 0;
		int rx_io = 0;

		// RX-ANT on: ANT2 RX; IC-785x ANT-RX I/O: ANT1 IO-A / IO-B (I/O-B ran into P.AMP)
		snprintf(t, sizeof(t), "ANT%d%s%s", v + 1,
			ctl_get(st, CTL_RX_ANT, ms, &rx_ant) && rx_ant != 0 ? " RX" : "",
			link_rx_io() && ctl_get(st, CTL_RX_IO, ms, &rx_io) && rx_io > 0 ? (rx_io == 1 ? " IO-A" : " IO-B") : "");
		ui_tag_set(r->ant, t, UI_TAG_FILL);
	} else {
		ui_tag_set(r->ant, "ANT", UI_TAG_DIM);
	}
	v = 0;
	ctl_preamp_text(on && ctl_get(st, CTL_PREAMP, ms, &v) ? v : 0, t, sizeof(t));
	ui_tag_set(r->pamp, t, on && v > 0 ? UI_TAG_BOX : UI_TAG_DIM);
	v = 0;
	if (on && link_att_na(ms))
		snprintf(t, sizeof(t), "ATT N/A");	/* no attenuator on this band (IC-705 above 4 m) */
	else
		ctl_att_text(on && ctl_get(st, CTL_ATT, ms, &v) ? v : 0, t, sizeof(t));
	ui_tag_set(r->att, t, on && v > 0 ? UI_TAG_BOX : UI_TAG_DIM);
	if (on && ctl_get(st, CTL_NOTCH, ms, &v) && v != 0)
		ui_tag_set(r->notch, "NOTCH", UI_TAG_BOX);
	else if (on && ctl_get(st, CTL_AUTO_NOTCH, ms, &v) && v != 0)
		ui_tag_set(r->notch, "AN", UI_TAG_BOX);
	else
		ui_tag_set(r->notch, "NOTCH", UI_TAG_DIM);

	// AGC, NB, NR
	if (on && ctl_get(st, CTL_AGC, ms, &v)) {
		ctl_agc_text(v, t, sizeof(t));
		ui_tag_set(r->agc, t, UI_TAG_BOX);
	} else {
		ui_tag_set(r->agc, "AGC", UI_TAG_DIM);
	}
	ui_tag_set(r->nb, "NB", on && ctl_get(st, CTL_NB, ms, &v) && v != 0 ? UI_TAG_BOX : UI_TAG_DIM);
	ui_tag_set(r->nr, "NR", on && ctl_get(st, CTL_NR, ms, &v) && v != 0 ? UI_TAG_BOX : UI_TAG_DIM);
	ui_tag_set(r->vsc, "VSC", UI_TAG_DIM);

	// OVF (2026-12-24): the rig's ADC overflow (Overflow Status, read about twice a second,
	// a snapshot each time), red in the active half for 2 s after the last read that had
	// it: a lasting overload shows steadily, a single peak caught does not flicker. Not
	// while transmitting. One value for the rig, so one half shows it
	{
		const bool tx = st->transmit.valid && st->transmit.value != 0;
		bool lit;

		if (on && !tx && st->overflow.valid && st->overflow.value != 0)
			G_UI.ovf_seen = lv_tick_get() != 0 ? lv_tick_get() : 1;
		lit = on && !tx && ms == G_UI.active && G_UI.ovf_seen != 0 && lv_tick_elaps(G_UI.ovf_seen) < 2000u;
		ui_tag_set(r->ovf, "OVF", lit ? UI_TAG_BOX : UI_TAG_DIM);
		if (lit != r->ovf_lit) {	/* red only on a change: a poll does not redraw the LCD */
			r->ovf_lit = lit;
			if (lit) {
				lv_obj_set_style_text_color(r->ovf, lv_color_hex(UI_C_LCD_TX), 0);
				lv_obj_set_style_border_color(r->ovf, lv_color_hex(UI_C_LCD_TX), 0);
			}
		}
	}
}

// While transmitting with DUP- / DUP+ (Split/Duplex 11 / 12) the receive frequency from
// before the key-down minus / plus the duplex offset (core addition 44: the IC-9700 /
// IC-705), where the rig transmits; 0 otherwise, also while the offset is not known.
// The receive frequency kept from before TX: while keyed the IC-9700 reports its TX
// frequency itself, and the offset added to that showed 433.325 for 431.725 (2026-12-02).
// The TX band's duplex and offset (core addition 46): the IC-9700 transmits on MAIN with
// MAIN's duplex whichever band is selected
static uint64_t dup_tx_hz(const struct radio_state *st, uint64_t rx_hz, bool tx)
{
	const int v = st->tx_split.valid ? st->tx_split.value : 0;
	const struct radio_value *off = &st->tx_dup_offset;

	if (!tx || rx_hz == 0 || !off->valid || off->value <= 0)
		return 0;
	if (v == C_DUP_PLUS)
		return rx_hz + (uint64_t)off->value;
	if (v == C_DUP_MINUS && rx_hz > (uint64_t)off->value)
		return rx_hz - (uint64_t)off->value;
	return 0;
}

// tx_hz: the frequency shown instead of the receiver's while transmitting (duplex), 0 none
static void update_rx(struct rx_lcd *r, const struct radio_rx *rx, bool connected, bool active, uint32_t step_hz,
		uint64_t tx_hz)
{
	char text[32];
	const enum ui_tag_style box = connected ? UI_TAG_BOX : UI_TAG_DIM;

	if (connected && tx_hz != 0) {
		scale_freq_text(tx_hz, G_UI.one_hz, text, sizeof(text));
		ui_digits_set(r->freq, text);
	} else if (connected && rx != NULL && rx->freq_valid[0]) {
		scale_freq_text(rx->freq_hz[0], G_UI.one_hz, text, sizeof(text));
		ui_digits_set(r->freq, text);
	} else {
		ui_digits_set(r->freq, "--.---.--");
	}
	ui_digits_set_color(r->freq, connected && active ? UI_C_LCD_TEXT : UI_C_LCD_DIM);

	if (connected && rx != NULL && rx->mode[0].valid) {
		ui_tag_set(r->mode, rx->mode[0].name, active ? UI_TAG_FILL : UI_TAG_BOX);
		ui_tag_set(r->filter, strcmp(rx->mode[0].name, "WFM") == 0 ? "WIDE" :
			(rx->mode[0].filter_name[0] != '\0' ? rx->mode[0].filter_name : "FIL-"), box);
	} else {
		ui_tag_set(r->mode, "---", UI_TAG_DIM);
		ui_tag_set(r->filter, "FIL-", UI_TAG_DIM);
	}
	scale_step_text(step_hz, text, sizeof(text));
	ui_tag_set(r->step, text, box);
}

//
// The tags and lamps of the rig as a whole
//

static void update_rig_tags(const struct radio_state *st, bool on)
{
	char t[32];
	int v = 0;

	ui_tag_set(G_UI.rit_tag, "RIT", on && ctl_get(st, CTL_RIT, 0, &v) && v != 0 ? UI_TAG_BOX : UI_TAG_DIM);
	ui_tag_set(G_UI.dtx_tag, "dTX", on && ctl_get(st, CTL_DTX, 0, &v) && v != 0 ? UI_TAG_BOX : UI_TAG_DIM);
	// The offset: lit while RIT or dTX is on; CLEAR shows it back at 0
	{
		int rit = 0;
		int dtx = 0;
		int hz = 0;

		ctl_get(st, CTL_RIT, 0, &rit);
		ctl_get(st, CTL_DTX, 0, &dtx);
		if (on && ctl_get(st, CTL_RIT_HZ, 0, &hz))
			snprintf(t, sizeof(t), "%c%d.%02d", hz < 0 ? '-' : '+', abs(hz) / 1000, abs(hz) % 1000 / 10);
		else
			snprintf(t, sizeof(t), "%s", on ? "+0.00" : "-.--");
		ui_tag_set(G_UI.rit_hz_tag, t, on && (rit != 0 || dtx != 0) ? UI_TAG_BOX : UI_TAG_DIM);
	}
	ui_tag_set(G_UI.dualw_tag, "DUAL-W", on && ctl_get(st, CTL_DUAL_W, 0, &v) && v != 0 ? UI_TAG_BOX : UI_TAG_DIM);
	// Split/Duplex: SPLIT is 01 (and, on a rig with two receivers, anything else under 10);
	// one receiver: DUP- / DUP+ apart
	{
		const bool have = on && ctl_get(st, CTL_SPLIT, 0, &v);

		G_UI.split_v = have ? v : 0;
		if (G_UI.single) {
			ui_tag_set(G_UI.split_tag, "SPLIT", have && v == 1 ? UI_TAG_BOX : UI_TAG_DIM);
			ui_tag_set(G_UI.dup_tag, have && v == C_DUP_MINUS ? "DUP-" : have && v == C_DUP_PLUS ? "DUP+" : "DUP",
				have && (v == C_DUP_MINUS || v == C_DUP_PLUS) ? UI_TAG_BOX : UI_TAG_DIM);
			ui_button_set_led(G_UI.btn_split, have && v == 1);
			ui_button_set_led(G_UI.btn_dup, have && (v == C_DUP_MINUS || v == C_DUP_PLUS));
		} else {
			// Two receivers: SPLIT on anything under 10 (as the rig sends it); DUP- / DUP+
			// (IC-9700) in the same place, no split
			ui_tag_set(G_UI.split_tag, have && v == C_DUP_MINUS ? "DUP-" : have && v == C_DUP_PLUS ? "DUP+" : "SPLIT",
				have && v != 0 && v != C_DUP_OFF ? UI_TAG_BOX : UI_TAG_DIM);
			ui_button_set_led(G_UI.btn_split, have && v != 0 && v != C_DUP_OFF);
		}
	}
	if (on && ctl_get(st, CTL_TBW, 0, &v)) {
		ctl_tbw_text(v, t, sizeof(t));
		ui_tag_set(G_UI.tbw_tag, t, UI_TAG_BOX);
	} else {
		ui_tag_set(G_UI.tbw_tag, "TBW", UI_TAG_DIM);
	}
	if (on && ctl_get(st, CTL_BKIN, 0, &v) && v != 0)
		ui_tag_set(G_UI.bkin_tag, v == 2 ? "F-BKIN" : "BKIN", UI_TAG_BOX);
	else
		ui_tag_set(G_UI.bkin_tag, "BKIN", UI_TAG_DIM);
}

static void update_lamps(const struct radio_state *st, bool on)
{
	const bool tx = on && st->transmit.valid && st->transmit.value != 0;
	// RX as RS-BA1 (2026-12-20): white while receiving, green while a squelch is open (core
	// rig_rx_busy, the app's too; green as before where the rig file has no squelch status)
	const bool busy = on && !tx && rig_rx_busy(st);
	const uint32_t dim = UI_C_LCD_DIM;

	ui_tag_set(G_UI.tx_lamp, "TX", on ? UI_TAG_BOX : UI_TAG_DIM);
	ui_tag_set(G_UI.rx_lamp, "RX", on ? UI_TAG_BOX : UI_TAG_DIM);
	lv_obj_set_style_text_color(G_UI.tx_lamp, lv_color_hex(on && tx ? UI_C_LCD_TX : (on ? UI_C_LCD_TEXT : dim)), 0);
	lv_obj_set_style_border_color(G_UI.tx_lamp, lv_color_hex(on && tx ? UI_C_LCD_TX : (on ? UI_C_LCD_BOX : dim)), 0);
	lv_obj_set_style_text_color(G_UI.rx_lamp, lv_color_hex(busy ? UI_C_LCD_RX : (on ? UI_C_LCD_TEXT : dim)), 0);
	lv_obj_set_style_border_color(G_UI.rx_lamp, lv_color_hex(busy ? UI_C_LCD_RX : (on ? UI_C_LCD_BOX : dim)), 0);
}

// The S meter of each receiver: its own reading, or the single one for the selected
// receiver of a rig that does not answer per receiver. In TX the S/Po row of MAIN
// shows Po
static void update_s_meters(const struct radio_state *st, bool on, int receivers, bool tx)
{
	for (int ms = 0; ms < 2; ms++) {
		const struct radio_meter_value *m = &st->rx[ms].s_meter;
		int lit = 0;

		if (!m->valid && ms == G_UI.active)
			m = &st->meter[RADIO_METER_S];
		if (on && tx && ms == 0) {
			const struct radio_meter_value *po = &st->meter[RADIO_METER_POWER];

			lit = po->valid ? scale_po_ticks(po->raw, C_METER_TICKS) : 0;
		} else if (on && ms < receivers && m->valid) {
			lit = scale_s_ticks(m->raw, C_METER_TICKS);
		}
		s_meter_set(ms, lit);
	}
}

// The end of the Po scale under S: the full power of the band TX is on, in W (200W on
// the 7760 / 785x, 100W on the 7610 and 2 m; on the IC-9700 per band, 10W on 23 cm), as the
// app's arc meter and the rig's own; "100%" while not known (2026-12-06). TX is MAIN's
// band (the IC-9700 transmits on MAIN whichever band is selected)
static void update_po_full(const struct radio_state *st, bool on)
{
	const struct rig_def *def = on && link_session() != NULL ? session_rig_def(link_session()) : NULL;
	const struct radio_rx *rx = &st->rx[link_rx_index(st, 0)];
	char t[16];

	if (G_UI.po_lbl[4] == NULL)
		return;
	if (def != NULL && rx->freq_valid[0])
		snprintf(t, sizeof(t), "%.0fW", scale_po_full_w(def, rx->freq_hz[0]));
	else
		snprintf(t, sizeof(t), "100%%");
	if (strcmp(lv_label_get_text(G_UI.po_lbl[4]), t) != 0)
		lv_label_set_text(G_UI.po_lbl[4], t);
}

// By RF POWER: the setting in % and the watts it gives on the TX band (MAIN's), as the
// app's PWR (2026-12-06): "35%  69W", under 10 W to a tenth; % alone while the band's
// power is not known
static void update_pwr_val(const struct radio_state *st, bool on)
{
	const struct rig_def *def = on && link_session() != NULL ? session_rig_def(link_session()) : NULL;
	const struct radio_rx *rx = &st->rx[link_rx_index(st, 0)];
	int level = 0;
	char t[32];

	if (G_UI.pwr_val == NULL)
		return;
	if (!on || !ctl_get(st, CTL_RF_POWER, 0, &level)) {
		t[0] = '\0';
	} else {
		const bool am = rx->mode[0].valid && strncmp(rx->mode[0].name, "AM", 2) == 0;
		const double w = rx->freq_valid[0] ? scale_rf_power_w(def, rx->freq_hz[0], level, am) : 0.0;
		const int pct = (level * 100 + 127) / 255;

		if (w <= 0.0)
			snprintf(t, sizeof(t), "%d%%", pct);
		else if (w < 9.95)
			snprintf(t, sizeof(t), "%d%%  %.1fW", pct, w);
		else
			snprintf(t, sizeof(t), "%d%%  %.0fW", pct, w);
	}
	if (strcmp(lv_label_get_text(G_UI.pwr_val), t) != 0)
		lv_label_set_text(G_UI.pwr_val, t);
}

// The arc meters: S per receiver; in TX MAIN's shows Po (in W for the band) and SWR
static void update_arcs(const struct radio_state *st, bool on, int receivers, bool tx)
{
	if (!G_UI.meter_arc)
		return;
	for (int ms = 0; ms < 2; ms++) {
		struct ui_arc *a = G_UI.arc[ms];
		const struct radio_meter_value *m = &st->rx[ms].s_meter;

		if (a == NULL)
			continue;
		if (on && tx && ms == 0) {
			const struct radio_meter_value *po = &st->meter[RADIO_METER_POWER];
			const struct radio_meter_value *swr = &st->meter[RADIO_METER_SWR];
			const struct radio_rx *rx = &st->rx[link_rx_index(st, 0)];	/* MAIN transmits */
			const struct rig_def *def = link_session() != NULL ? session_rig_def(link_session()) : NULL;
			const uint64_t hz = rx->freq_valid[0] ? rx->freq_hz[0] : 0;

			ui_arc_tx(a, po->valid ? scale_po_watts(def, hz, po->cal) : 0.0, swr->valid ? swr->cal : 1.0,
				scale_po_full_w(def, hz));
			continue;
		}
		if (!m->valid && ms == G_UI.active)
			m = &st->meter[RADIO_METER_S];
		{
			const struct radio_rx *rx = &st->rx[link_rx_index(st, ms)];
			const struct rig_def *def = link_session() != NULL ? session_rig_def(link_session()) : NULL;

			ui_arc_set_full_w(a, scale_po_full_w(def, rx->freq_valid[0] ? rx->freq_hz[0] : 0));
		}
		ui_arc_rx(a, on && ms < receivers && m->valid, m->cal);
	}
}

// ALC, COMP and SWR while transmitting; dark in RX
static void update_tx_meters(const struct radio_state *st, bool tx)
{
	const struct radio_meter_value *alc = &st->meter[RADIO_METER_ALC];
	const struct radio_meter_value *comp = &st->meter[RADIO_METER_COMP];
	const struct radio_meter_value *swr = &st->meter[RADIO_METER_SWR];

	ticks_set(G_UI.tx_ticks[0], &G_UI.tx_lit[0], tx && alc->valid ? scale_alc_ticks(alc->raw, C_METER_TICKS) : 0);
	ticks_set(G_UI.tx_ticks[1], &G_UI.tx_lit[1], tx && comp->valid ? scale_comp_ticks(comp->cal, C_METER_TICKS) : 0);
	ticks_set(G_UI.tx_ticks[2], &G_UI.tx_lit[2], tx && swr->valid ? scale_swr_ticks(swr->cal, C_METER_TICKS) : 0);
}

// TRANSMIT red while PTT is on (ours), as the rig's TX lamp
static void update_transmit(bool ptt)
{
	if (ptt == G_UI.ptt)
		return;
	G_UI.ptt = ptt;
	lv_obj_set_style_bg_color(G_UI.btn_transmit, lv_color_hex(ptt ? 0xff4a3a : UI_C_BTN_TOP), 0);
	lv_obj_set_style_bg_grad_color(G_UI.btn_transmit, lv_color_hex(ptt ? 0xb81c10 : UI_C_BTN_BOTTOM), 0);
	lv_obj_set_style_text_color(G_UI.btn_transmit, lv_color_hex(ptt ? 0xffffff : UI_C_BTN_TEXT), 0);
	lv_obj_set_style_bg_grad_stop(G_UI.btn_transmit, ptt ? 255 : UI_C_BTN_GRAD_STOP, 0);
}

//
// D-STAR caller card: shown in DV for a caller heard while connected, till 10 s after its
// transmission (core dv_card_due, as libx6100_app and x6100_trx); distance and bearing
// from my_locator when the rig gives no position of its own (as the D-STAR window)
//

static void update_dvcard(const struct radio_state *st, bool connected, int receivers)
{
	const bool due = dv_card_due(&G_UI.dvc_timer, st, (int64_t)lv_tick_get(), DV_CARD_HOLD_S);
	int dv = -1;			/* the first receiver in DV */
	dv_card_t c;
	char body[160];
	char rpt[40];
	int k = 0;

	for (int i = 0; i < receivers && i < 2; i++)
		if (dv < 0 && st->rx[i].mode[0].valid && strcmp(st->rx[i].mode[0].name, "DV") == 0)
			dv = i;
	if (!connected || dv < 0 || !due || !dv_card_make(st, &c)) {
		lv_obj_add_flag(G_UI.dvc, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	if (c.pos_valid && !c.dist_valid && G_UI.my_locator != NULL) {
		double lat = 0.0;
		double lon = 0.0;

		if (dv_locator_pos(G_UI.my_locator, &lat, &lon)) {
			dv_distance(lat, lon, st->dv.gps_lat, st->dv.gps_lon, &c.km, &c.bearing);
			c.dist_valid = true;
		}
	}
	if (strcmp(lv_label_get_text(G_UI.dvc_call), c.call) != 0)
		lv_label_set_text(G_UI.dvc_call, c.call);
	lv_obj_set_style_text_color(G_UI.dvc_call, lv_color_hex(c.receiving ? UI_C_LCD_RX : UI_C_LCD_TEXT), 0);
	lv_label_set_text(G_UI.dvc_st, c.receiving ? "RX" : "heard");
	lv_obj_set_style_text_color(G_UI.dvc_st, lv_color_hex(c.receiving ? UI_C_LCD_RX : UI_C_LCD_SCALE), 0);

	body[0] = '\0';
	if (c.msg[0] != '\0')
		k += snprintf(body + k, sizeof(body) - (size_t)k, "%s", c.msg);
	if (c.pos_valid && k >= 0 && (size_t)k < sizeof(body))
		k += snprintf(body + k, sizeof(body) - (size_t)k, "%s%s  %s", k > 0 ? "\n" : "", c.lat, c.lon);
	if (c.dist_valid && k >= 0 && (size_t)k < sizeof(body))
		snprintf(body + k, sizeof(body) - (size_t)k, "%s%.0f km  %03d\xc2\xb0  %s", k > 0 ? "\n" : "", c.km,
			c.bearing, c.locator);
	else if (c.pos_valid && k >= 0 && (size_t)k < sizeof(body))
		snprintf(body + k, sizeof(body) - (size_t)k, "%s%s", k > 0 ? "\n" : "", c.locator);
	if (strcmp(lv_label_get_text(G_UI.dvc_body), body) != 0)
		lv_label_set_text(G_UI.dvc_body, body);
	lv_obj_update_flag(G_UI.dvc_body, LV_OBJ_FLAG_HIDDEN, body[0] == '\0');

	if (c.tx_kind != DV_NONE) {
		char tx[72];

		snprintf(tx, sizeof(tx), "TX %s", c.tx);
		if (strcmp(lv_label_get_text(G_UI.dvc_tx), tx) != 0)
			lv_label_set_text(G_UI.dvc_tx, tx);
		lv_obj_set_style_text_color(G_UI.dvc_tx,
			lv_color_hex(dv_route_is_command(c.tx_kind) ? 0xffb020 : UI_C_TOOL_ACTIVE), 0);
	}
	lv_obj_update_flag(G_UI.dvc_tx, LV_OBJ_FLAG_HIDDEN, c.tx_kind == DV_NONE);
	snprintf(rpt, sizeof(rpt), "R1 %s  to %s", c.r1, c.ur);
	if (strcmp(lv_label_get_text(G_UI.dvc_rpt), rpt) != 0)
		lv_label_set_text(G_UI.dvc_rpt, rpt);
	if (lv_obj_has_flag(G_UI.dvc, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_remove_flag(G_UI.dvc, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(G_UI.dvc);	/* over the meters and tags built after it */
		// Over the other receiver's half, clear of the DV frequency
		if (dv == 0)
			lv_obj_align(G_UI.dvc, LV_ALIGN_TOP_RIGHT, -8, 48);
		else
			lv_obj_align(G_UI.dvc, LV_ALIGN_TOP_LEFT, 56, 48);
	}
}

void ui_main_my_locator(const char *loc)
{
	G_UI.my_locator = loc;
}

void ui_main_update(const struct link_view *v)
{
	static const struct radio_state C_NONE;
	const bool connected = v != NULL && v->connected;
	const bool open = v != NULL && v->open;
	const struct radio_state *st = connected ? &v->radio : &C_NONE;
	const int receivers = connected && st->rig_valid ? st->receivers : 1;

	// The clock, from the computer's: a new second, a new text
	{
		const time_t now = time(NULL);

		if (now != G_UI.clock_sec) {
			char t[80];

			G_UI.clock_sec = now;
			scale_clock_text(now, t, sizeof(t));
			ui_digits_set(G_UI.clock, t);
		}
	}

	// The network while connected, as wfview's status line (libx6100_app addition 37)
	{
		char t[96];

		if (connected)
			scale_net_text(v->rx_latency_ms, v->rtt_ms, v->packets_sent, v->packets_lost, t, sizeof(t));
		else
			t[0] = '\0';
		ui_digits_set(G_UI.net, t);
		if ((t[0] != '\0') != G_UI.net_shown) {
			G_UI.net_shown = t[0] != '\0';
			status_width();
		}
	}
	const int active = connected && st->rx_selected.valid ? st->rx_selected.value : 0;
	const uint32_t step[2] = { v != NULL ? v->step_hz[0] : 100, v != NULL ? v->step_hz[1] : 100 };

	// Another rig: the body built for it (one receiver or two, its bands and modes)
	if (connected && st->rig_valid && st->model_id != G_UI.layout_model)
		rebuild_body(st->receivers < 2, link_session() != NULL ? session_rig_def(link_session()) : NULL,
			st->model_id);
	G_UI.connected = connected;
	G_UI.active = active == 1 && receivers > 1 ? 1 : 0;

	//
	// Toolbar Connect: cyan caption and a blue tile while connected, amber while connecting
	//
	lv_obj_set_style_text_color(G_UI.tool_connect_text,
		lv_color_hex(connected ? UI_C_TOOL_ACTIVE : (open ? 0xffb020 : UI_C_TOOL_TEXT)), 0);
	lv_obj_set_style_bg_color(G_UI.tool_connect_tile, lv_color_hex(connected ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
	lv_obj_set_style_bg_grad_color(G_UI.tool_connect_tile, lv_color_hex(connected ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);

	//
	// Toolbar FreeDV (2026-12-24): cyan caption while RADE receive runs, red while it
	// transmits, so it shows with the window closed
	//
	{
		struct fdv_status fs;
		int state;

		fdv_get(&fs);
		state = fs.tx ? 2 : fs.running ? 1 : 0;
		if (state != G_UI.tool_fdv_state) {
			G_UI.tool_fdv_state = state;
			lv_obj_set_style_text_color(G_UI.tool_fdv_cap,
				lv_color_hex(state == 2 ? 0xff5252 : state == 1 ? UI_C_TOOL_ACTIVE : UI_C_TOOL_TEXT), 0);
		}
	}

	//
	// Toolbar C4FM (2027-01-02): cyan caption while it receives, green with a signal
	//
	{
		struct c4fm_status cs;
		int state;

		c4fm_get(&cs);
		state = cs.sync ? 2 : cs.running ? 1 : 0;
		if (state != G_UI.tool_c4fm_state) {
			G_UI.tool_c4fm_state = state;
			lv_obj_set_style_text_color(G_UI.tool_c4fm_cap,
				lv_color_hex(state == 2 ? 0x4caf50 : state == 1 ? UI_C_TOOL_ACTIVE : UI_C_TOOL_TEXT), 0);
		}
	}

	//
	// Toolbar Remote: a blue tile while the rig is on; "Off?" while a switch-off waits for
	// its second click; dim when not connected or the rig cannot be switched
	//
	{
		G_UI.rig_on = connected && st->rig_valid;
		if (G_UI.rig_on || !connected)
			G_UI.power_on_sent = false;
		const bool confirm = G_UI.remote_confirm != 0 && lv_tick_elaps(G_UI.remote_confirm) < C_REMOTE_CONFIRM_MS;
		const bool usable = connected && (!G_UI.rig_on || link_has_power());

		if (!confirm)
			G_UI.remote_confirm = 0;
		set_label(G_UI.tool_remote_text, confirm ? "Stby?" : "Remote");
		lv_obj_set_style_text_color(G_UI.tool_remote_text, lv_color_hex(confirm ? 0xffb020 :
			!usable ? UI_C_LCD_DIM : G_UI.rig_on ? UI_C_TOOL_ACTIVE : UI_C_TOOL_TEXT), 0);
		lv_obj_set_style_bg_color(G_UI.tool_remote, lv_color_hex(G_UI.rig_on && usable ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
		lv_obj_set_style_bg_grad_color(G_UI.tool_remote, lv_color_hex(G_UI.rig_on && usable ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);
	}

	//
	// LCD
	//
	if (connected && st->rig_valid) {
		char text[96];

		snprintf(text, sizeof(text), "REMOTE CONTROL SOFTWARE   %s", st->model);
		set_label(G_UI.model, text);
	} else {
		set_label(G_UI.model, "REMOTE CONTROL SOFTWARE");
	}
	// The core's rx[0] is the selected receiver: put MAIN and SUB on their own halves
	{
		// MAIN transmits (the IC-9700 whichever band is selected, core addition 46): with
		// duplex its TX frequency on the MAIN half while keyed
		const bool keyed = connected && ((st->transmit.valid && st->transmit.value != 0) || (v != NULL && v->ptt));
		const struct radio_rx *mrx = connected ? &st->rx[link_rx_index(st, 0)] : NULL;
		const bool sub_on = connected && receivers > 1 && !st->sub_off;	/* core addition 45: MAIN alone */
		const struct radio_rx *srx = sub_on ? &st->rx[link_rx_index(st, 1)] : NULL;
		static uint64_t G_RX_HZ;	/* MAIN's frequency while not keyed */

		if (!keyed)
			G_RX_HZ = mrx != NULL && mrx->freq_valid[0] ? mrx->freq_hz[0] : 0;
		update_rx(&G_UI.rx[0], mrx, connected, G_UI.active == 0, step[0],
			dup_tx_hz(st, G_RX_HZ, keyed));
		update_rx(&G_UI.rx[1], srx, sub_on, G_UI.active == 1, step[1],
			0);
	}
	update_rx_tags(&G_UI.rx[0], st, 0, connected);
	update_rx_tags(&G_UI.rx[1], st, 1, connected && receivers > 1);
	update_rig_tags(st, connected);
	update_lamps(st, connected);
	// One scope rig (IC-9700, IC-7110): no SUB scope tile (rebuild_body, 2026-12-18; was
	// greyed out since 2026-12-03); the one scope window follows the rig's MAIN / SUB choice
	{
		const bool tx = connected && st->transmit.valid && st->transmit.value != 0;

		update_s_meters(st, connected, receivers, tx);
		scale_set_supply(connected && st->meter[RADIO_METER_VD].valid, st->meter[RADIO_METER_VD].cal);	/* 705 on battery: 5 W */
		update_po_full(st, connected);
		update_pwr_val(st, connected);
		update_rx_gain();
		update_pitch_val();
		update_supply(st, connected);
		update_reg_panel();
		update_tx_meters(st, tx);
		update_arcs(st, connected, receivers, tx);
		update_transmit(connected && v->ptt);
	}

	//
	// Buttons and sliders
	//
	update_binds(st);
	for (int ms = 0; ms < 2; ms++) {
		if (!lv_obj_has_state(G_UI.local_af[ms], LV_STATE_PRESSED) &&
				lv_slider_get_value(G_UI.local_af[ms]) != link_local_af(ms))
			lv_slider_set_value(G_UI.local_af[ms], link_local_af(ms), LV_ANIM_OFF);
		ui_button_set_led(G_UI.local_mute[ms], link_local_mute(ms));
	}

	//
	// APF works in CW only, TPF in RTTY only (the rig refuses them otherwise): dim
	// outside, per receiver
	//
	for (int ms = 0; ms < 2; ms++) {
		const struct radio_rx *mrx = &st->rx[link_rx_index(st, ms)];
		const char *mode = connected && ms < receivers && mrx->mode[0].valid ? mrx->mode[0].name : "";

		lv_obj_set_state(G_UI.btn_apf[ms], LV_STATE_DISABLED, strncmp(mode, "CW", 2) != 0 || !link_has(CTL_APF));
		lv_obj_set_state(G_UI.btn_tpf[ms], LV_STATE_DISABLED, strncmp(mode, "RTTY", 4) != 0 || !link_has(CTL_TPF));
	}

	// VSC (the selected receiver's) works in the voice modes: SSB, AM, FM
	if (G_UI.btn_vsc != NULL) {
		const struct radio_rx *arx = &st->rx[link_rx_index(st, G_UI.active)];
		const char *mode = connected && arx->mode[0].valid ? arx->mode[0].name : "";
		const bool voice = strcmp(mode, "LSB") == 0 || strcmp(mode, "USB") == 0 ||
			strcmp(mode, "AM") == 0 || strcmp(mode, "FM") == 0;

		lv_obj_set_state(G_UI.btn_vsc, LV_STATE_DISABLED, !voice || !link_has(CTL_VSC));
	}
	for (int ms = 0; ms < 2; ms++) {
		int in = 128;
		int out = 128;
		const bool have = connected && ctl_get(st, CTL_PBT_INNER, ms, &in) && ctl_get(st, CTL_PBT_OUTER, ms, &out);

		ui_button_set_led(G_UI.btn_select[ms], connected && G_UI.active == ms);
		ui_button_set_led(G_UI.btn_pbt_clr[ms], have && (in != 128 || out != 128));
	}

	//
	// TONE: the selected receiver's tone function, usable in FM only (as on the rig)
	//
	{
		const struct radio_rx *rx = &st->rx[link_rx_index(st, G_UI.active)];
		const bool by_type = connected && link_has(CTL_TONE_TYPE);
		const bool fm = connected && (by_type || link_has(CTL_TONE)) && rx->mode[0].valid &&
			strstr(rx->mode[0].name, "FM") != NULL;
		const int func = connected ? ctl_tone_func(st, G_UI.active) : -1;
		int type = 0;
		const bool have_type = by_type && ctl_get(st, CTL_TONE_TYPE, G_UI.active, &type);
		const char *off = G_UI.single ? "TON/DSQ" : "TONE";

		// TON/DSQ (IC-705, IC-9700): the rig's tone squelch type by name; else TONE / TSQL
		lv_obj_set_state(G_UI.btn_tone, LV_STATE_DISABLED, !fm);
		if (by_type) {
			ui_button_set_led(G_UI.btn_tone, fm && have_type && type > 0);
			set_label(lv_obj_get_child(G_UI.btn_tone, 0), have_type && type > 0 ? ctl_tone_type_name(type) : off);
		} else {
			ui_button_set_led(G_UI.btn_tone, fm && func > 0);
			set_label(lv_obj_get_child(G_UI.btn_tone, 0), func == 2 ? "TSQL" : func == 1 ? "TONE" : off);
		}
		if (G_UI.tone_tag != NULL) {
			const char *on = by_type ? (have_type && type > 0 ? ctl_tone_type_name(type) : NULL) :
				(func == 2 ? "TSQL" : func == 1 ? "TONE" : NULL);

			ui_tag_set(G_UI.tone_tag, on != NULL ? on : "TONE", on != NULL ? UI_TAG_BOX : UI_TAG_DIM);
		}

		//
		// MODE: the key of the selected receiver's mode in blue, as RS-BA1
		//
		{
			const char *k = connected && rx->mode[0].valid ? ctl_mode_key_of(rx->mode[0].name) : NULL;

			for (size_t i = 0; i < G_UI.n_mode_keys; i++) {
				const bool sel = k != NULL &&
					strcmp(lv_label_get_text(lv_obj_get_child(G_UI.btn_mode[i], 0)), k) == 0;

				lv_obj_set_state(G_UI.btn_mode[i], LV_STATE_CHECKED, sel);
			}
		}
	}

	//
	// MEMO: the rig's memory channel (known once it was selected from here) and its name
	//
	{
		char memo[48];
		struct radio_memory m;

		G_UI.mem_channel = connected && st->mem_channel.valid ? st->mem_channel.value : -1;
		if (G_UI.mem_channel < 0)
			snprintf(memo, sizeof(memo), "--");
		else if (!link_memory_get(G_UI.mem_channel, &m))
			snprintf(memo, sizeof(memo), "%d:", G_UI.mem_channel);
		else if (m.empty)
			snprintf(memo, sizeof(memo), "%d: - BLANK -", G_UI.mem_channel);
		else
			snprintf(memo, sizeof(memo), "%d: %s", G_UI.mem_channel, m.name);
		set_label(G_UI.rx[0].memo, memo);
		set_label(G_UI.rx[1].memo, memo);
	}

	// The D-STAR tile lit while its window is open, as Scope(Audio)'s (set on a change only)
	{
		static int lit = -1;
		const int dv_open = ui_dstar_is_open() ? 1 : 0;

		if (G_UI.tool_dstar_tile != NULL && dv_open != lit) {
			lit = dv_open;
			lv_obj_set_style_bg_color(G_UI.tool_dstar_tile, lv_color_hex(dv_open ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
			lv_obj_set_style_bg_grad_color(G_UI.tool_dstar_tile,
				lv_color_hex(dv_open ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);
		}
	}

	//
	// GROUP: the memory group the channels come from (addition 60), its keys on a rig with
	// groups: IC-705 / 905 (Memory Group), IC-9700 (a group per band: browsed, addition 62)
	//
	{
		const bool has = connected && link_memory_groups() > 1;	/* addition 62: the IC-9700 browses */
		char g[16];

		for (int i = 0; i < 2; i++)
			if (lv_obj_has_state(G_UI.btn_group[i], LV_STATE_DISABLED) == has)
				lv_obj_set_state(G_UI.btn_group[i], LV_STATE_DISABLED, !has);
		if (connected && st->mem_group.valid)
			snprintf(g, sizeof(g), "%d:", st->mem_group.value);
		else
			snprintf(g, sizeof(g), "1:");
		set_label(G_UI.rx[0].group_val, g);
		set_label(G_UI.rx[1].group_val, g);
	}

	//
	// Status bar: the connection, then TX: keyed (with the time-out left), held by
	// another client, no microphone
	//
	if (v != NULL) {
		char text[320];	/* the link text, the model and the longest remark */

		if (connected && v->ptt && v->ptt_remaining_s > 0)
			snprintf(text, sizeof(text), "%s   TX (PTT time-out in %d s)", v->text, v->ptt_remaining_s);
		else if (connected && v->ptt)
			snprintf(text, sizeof(text), "%s   TX", v->text);
		else if (connected && v->tx_refused)
			snprintf(text, sizeof(text), "%s   TX in use by another client", v->text);
		else if (connected && v->radio.refusing.valid && v->radio.refusing.value == 2)	/* libx6100_app addition 59 */
			snprintf(text, sizeof(text), "%s refuses all commands (DV access point?)",	/* in place of the link text: room */
				v->radio.model[0] != '\0' ? v->radio.model : "The rig");	/* the ID refused too */
		else if (connected && v->radio.refusing.valid && v->radio.refusing.value == 1)
			snprintf(text, sizeof(text), "%s refuses commands (DV terminal mode?)", v->radio.model);
		else if (connected && !v->radio.rig_valid)	/* the rig on / standby: as libx6100_app's overlay */
			snprintf(text, sizeof(text), "%s", G_UI.power_on_sent ? "Switching the rig on ..." :
				"Rig in standby? Remote switches it on");
		else if (connected && !v->capture)
			snprintf(text, sizeof(text), "%s   no microphone: TX off", v->text);
		else if (!v->open && !v->closing && G_UI.profile[0] != '\0')	/* which saved connection Connect uses */
			snprintf(text, sizeof(text), "%s  %s", v->text, G_UI.profile);
		else
			snprintf(text, sizeof(text), "%s", v->text);
		ui_main_set_status(text);
	}
	update_dvcard(st, connected, receivers);
}

void ui_main_set_scope_open(int main_sub, bool open)
{
	lv_obj_t *tile;

	if (main_sub < 0 || main_sub > 1 || G_UI.tool_scope_tile[main_sub] == NULL)
		return;
	G_UI.scope_open[main_sub] = open;
	tile = G_UI.tool_scope_tile[main_sub];
	lv_obj_set_style_bg_color(tile, lv_color_hex(open ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
	lv_obj_set_style_bg_grad_color(tile, lv_color_hex(open ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);
}

void ui_main_set_ascope_open(bool open)
{
	lv_obj_t *tile = G_UI.tool_ascope_tile;

	if (tile == NULL)
		return;
	lv_obj_set_style_bg_color(tile, lv_color_hex(open ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
	lv_obj_set_style_bg_grad_color(tile, lv_color_hex(open ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);
}

void ui_main_set_meter_arc(bool arc)
{
	G_UI.meter_arc = arc;
	lv_obj_update_flag(G_UI.meter_bars, LV_OBJ_FLAG_HIDDEN, arc);
	lv_obj_update_flag(G_UI.meter_arcs, LV_OBJ_FLAG_HIDDEN, !arc);
	// TBW / BKIN stacked in the gap between the two arcs
	lv_obj_set_pos(G_UI.tbw_tag, arc ? 280 : 370, arc ? 316 : 340);
	lv_obj_set_pos(G_UI.bkin_tag, arc ? 280 : 476, arc ? 342 : 340);
	for (int ms = 0; ms < 2; ms++) {
		lv_obj_update_flag(G_UI.rx[ms].group_tag, LV_OBJ_FLAG_HIDDEN, arc);
		lv_obj_update_flag(G_UI.rx[ms].group_val, LV_OBJ_FLAG_HIDDEN, arc);
	}
}
