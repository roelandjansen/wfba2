// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2: RS-BA1 style remote control for Icom LAN radios (Linux, SDL2, LVGL).
//
//	wfba2                    the main window
//	wfba2 --scope main|sub|both  open the scope window(s) at start
//	wfba2 --connect [NAME]   connect at start: to the saved connection NAME, else the
//	                         values in use
//	wfba2 --trace            every CI-V frame sent ("civ >") and received ("civ <") in
//	                         hex on stderr, and the windows' sizes and where the wheel and
//	                         the dials act
//	wfba2 --shot FILE.ppm    render the main window once and exit (no display needed
//	                         with SDL_VIDEODRIVER=dummy); --dialog adds Connect Set
//
// Closing the main window, Exit or Ctrl-C disconnect cleanly before the program ends;
// closing a scope window closes only that window.
//

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>
#include <lvgl.h>

#include "app/conns.h"
#include "app/link.h"
#include "app/log.h"
#include "app/paths.h"
#include "app/prefs.h"
#include "app/rxtap.h"
#include "app/scale.h"
#include "ui/ui_about.h"
#include "ui/ui_ascope.h"
#include "ui/ui_audio.h"
#include "ui/ui_connect.h"
#include "ui/ui_cwdec.h"
#include "ui/ui_c4fm.h"
#include "ui/ui_fdv.h"
#include "core/c4fm.h"
#include "core/fdv.h"
#include "core/fdv_reporter.h"
#include "core/fdv_rig.h"
#include "app/c4fm_glue.h"
#include "app/c4fm_txtest.h"
#include "app/fdv_glue.h"
#include "ui/ui_dstar.h"
#include "ui/ui_main.h"
#include "ui/ui_panels.h"
#include "ui/ui_scope.h"
#include "ui/ui_scope_set.h"
#include "ui/ui_sdl.h"

#define C_POLL_MS	50
#define C_WHEEL_QUEUE	32
#define C_RX_GAIN_SAVE_MS	1000

struct prog {
	struct conn_store conns;
	char conns_path[PATHS_MAX];
	char rig_dir[PATHS_MAX];
	struct prefs prefs;
	char prefs_path[PATHS_MAX];
	lv_obj_t *screen;
	lv_obj_t *page;		/* the main window's body, centred (ui_main_fit) */
	lv_display_t *display;
	volatile sig_atomic_t quit;

	//
	// Mouse wheel events, from the SDL event filter to the main loop
	//
	struct { uint32_t win; int32_t x; int32_t y; int dy; } wheel[C_WHEEL_QUEUE];
	size_t n_wheel;
	uint32_t ctl_notes_shown;	/* the link's refused-command notes shown */
	unsigned int rx_gain_seen;	/* RX GAIN as last seen on the link */
	uint32_t rx_gain_at;		/* SDL ticks it last changed, 0 = saved */
	char fdv_conn[CONN_HOST_MAX];	/* the connection FreeDV's settings are of (2026-12-26) */
	bool fdv_loaded;

	//
	// Windows: the main one quits when closed; scope windows closed (by SDL window
	// id) or toggled from the toolbar, handled in the main loop
	//
	uint32_t main_win;
	uint32_t closed[4];
	size_t n_closed;
	bool scope_toggle[2];
	bool cwdec_toggle;	/* the CW decoder window: open or close it in the main loop */
	bool memory_toggle;	/* the Memory window: the same (2026-12-22) */
	bool fdv_toggle;	/* the FreeDV window: the same (2026-12-24) */
	bool c4fm_toggle;
	bool dstar_toggle;	/* the D-STAR window: open or close it in the main loop */
	bool dstar_held;	/* remembered open, closed while the rig in use has no D-STAR (2026-12-13) */
	bool ascope_toggle;	/* the audio scope window: open or close it in the main loop */
};

static struct prog G;
static bool G_START_SCOPE[2];	/* --scope: opened before the main loop */

//
// Quit: window close, SDL quit, Ctrl-C. The event filter keeps LVGL's SDL driver
// from tearing the display down by itself
//

static int SDLCALL event_filter(void *user, SDL_Event *ev)
{
	(void)user;
	// Resizing scales the window's design size (ui_sdl): LVGL must not change the resolution
	if (ui_sdl_drop_event(ev))
		return 0;
	if (ev->type == SDL_QUIT) {
		G.quit = 1;
		return 0;
	}
	if (ev->type == SDL_WINDOWEVENT && ev->window.event == SDL_WINDOWEVENT_CLOSE) {
		if (ev->window.windowID == G.main_win || G.main_win == 0)
			G.quit = 1;
		else if (G.n_closed < sizeof(G.closed) / sizeof(G.closed[0]))
			G.closed[G.n_closed++] = ev->window.windowID;
		return 0;
	}

	//
	// The mouse wheel tunes where the pointer is (dials, the LCD halves): taken here
	// and handled in the main loop, not given to LVGL
	//
	if (ev->type == SDL_MOUSEWHEEL) {
		const int dy = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y;

		if (dy != 0 && G.n_wheel < C_WHEEL_QUEUE) {
			G.wheel[G.n_wheel].win = ev->wheel.windowID;
			G.wheel[G.n_wheel].x = ev->wheel.mouseX;
			G.wheel[G.n_wheel].y = ev->wheel.mouseY;
			G.wheel[G.n_wheel].dy = dy;
			G.n_wheel++;
		}
		return 0;
	}
	return 1;
}

static void handle_wheel(void)
{
	for (size_t i = 0; i < G.n_wheel; i++) {
		const int scope = ui_scope_window(G.wheel[i].win);

		ui_sdl_to_design(G.wheel[i].win, &G.wheel[i].x, &G.wheel[i].y);

		if (ui_sdl_wheel_widget(G.wheel[i].win, G.wheel[i].dy))
			continue;
		if (scope >= 0)
			ui_scope_wheel(scope, G.wheel[i].x, G.wheel[i].y, G.wheel[i].dy);
		else if (G.wheel[i].win == G.main_win && !ui_connect_is_open() && !ui_panels_keyer_open() && !ui_panels_voice_open() &&
				!ui_panels_setmode_open())	/* Memory: a window of its own (2026-12-22) */
			ui_main_wheel(G.wheel[i].x, G.wheel[i].y, G.wheel[i].dy);
	}
	G.n_wheel = 0;
}

//
//
// Settings: saved when a keyer memory changes and at the end; window positions
//

static void prefs_store(void)
{
	if (G.prefs_path[0] != '\0' && prefs_save(&G.prefs, G.prefs_path) != 0)
		log_msg("could not write %s", G.prefs_path);
}


// The main window resized: its bars across, its page centred
static void main_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)user;
	ui_main_fit(w, h);
}
static SDL_Window *main_window(void)
{
	return SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.display));
}

// A scope window's place and state into the settings (before it closes, and at the end)
static void remember_scope(int ms, bool open)
{
	struct prefs_win *w = &G.prefs.win[ms == 0 ? PREFS_WIN_SCOPE_MAIN : PREFS_WIN_SCOPE_SUB];
	int x;
	int y;

	if (ui_scope_position(ms, &x, &y)) {
		int width;
		int height;

		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_scope_size(ms, &width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

//
// The D-STAR window: as the CW decoder window
//

static void remember_dstar(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_DSTAR];
	int x;
	int y;
	int width;
	int height;

	if (ui_dstar_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_dstar_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void dstar_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_DSTAR];

	if (ui_dstar_is_open()) {
		remember_dstar(false);
		ui_dstar_close();
		return;
	}
	if (!ui_dstar_open()) {
		ui_main_set_status("Could not open the D-STAR window");
		return;
	}
	if (w->valid)
		ui_dstar_place(w->x, w->y, w->w, w->h);
}

static void on_dstar_toggle(void)
{
	G.dstar_toggle = true;
}

// The D-STAR window follows the rig (2026-12-13): closed, still remembered open, while the
// rig in use has no D-STAR (a switch from the IC-9700 to the IC-7851); back where it was
// with a D-STAR rig. Nothing while no rig is known (disconnected, connecting)
static void dstar_follow_rig(void)
{
	const int dv = link_dstar();

	if (dv == 0 && ui_dstar_is_open()) {
		remember_dstar(true);
		ui_dstar_close();
		G.dstar_held = true;
	} else if (dv == 1 && G.dstar_held) {
		G.dstar_held = false;
		if (!ui_dstar_is_open())
			G.dstar_toggle = true;
	}
}

//
// The CW decoder window: where it was, opened and closed in the main loop as a scope
//

static void remember_cwdec(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_CWDEC];
	int x;
	int y;
	int width;
	int height;

	if (ui_cwdec_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_cwdec_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void cwdec_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_CWDEC];

	if (ui_cwdec_is_open()) {
		remember_cwdec(false);
		ui_cwdec_close();
		return;
	}
	if (!ui_cwdec_open()) {
		ui_main_set_status("Could not open the CW decoder window");
		return;
	}
	if (w->valid)
		ui_cwdec_place(w->x, w->y, w->w, w->h);
}

static void on_cwdec_toggle(void)
{
	G.cwdec_toggle = true;
}
//
// The FreeDV window (2026-12-24): where it was, opened and closed in the main loop as a scope
//

static void remember_fdv(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_FDV];
	int x;
	int y;
	int width;
	int height;

	if (ui_fdv_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_fdv_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void fdv_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_FDV];

	if (ui_fdv_is_open()) {
		remember_fdv(false);
		ui_fdv_close();
		return;
	}
	if (!ui_fdv_open()) {
		ui_main_set_status("Could not open the FreeDV window");
		return;
	}
	// A size with the shape of the layout before REPORTER (520 x 144, 2026-12-24): the
	// position only, the design size; any other size as it was left
	if (w->valid) {
		const long shape = (long)w->w * 144 - (long)w->h * 520;
		const bool old = w->w > 0 && w->h > 0 && labs(shape) * 50 <= (long)w->w * 144;

		ui_fdv_place(w->x, w->y, old ? 0 : w->w, old ? 0 : w->h);
	}
}

static void on_fdv_toggle(void)
{
	G.fdv_toggle = true;
}

//
// The C4FM window (2027-01-02): as the FreeDV window
//

static void remember_c4fm(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_C4FM];
	int x;
	int y;
	int width;
	int height;

	if (ui_c4fm_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_c4fm_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void c4fm_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_C4FM];

	if (ui_c4fm_is_open()) {
		remember_c4fm(false);
		ui_c4fm_close();
		return;
	}
	if (!ui_c4fm_open()) {
		ui_main_set_status("Could not open the C4FM window");
		return;
	}
	if (w->valid)
		ui_c4fm_place(w->x, w->y, w->w, w->h);
}

static void on_c4fm_toggle(void)
{
	G.c4fm_toggle = true;
}

//
// The Memory window (2026-12-22: was a panel inside the main window): where it was, opened
// and closed in the main loop as the CW decoder window
//

static void remember_memory(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_MEMORY];
	int x;
	int y;
	int width;
	int height;

	if (ui_panels_memory_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_panels_memory_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void memory_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_MEMORY];

	if (ui_panels_memory_open()) {
		remember_memory(false);
		ui_panels_memory_close();
		return;
	}
	ui_panels_memory_toggle();
	if (!ui_panels_memory_open()) {
		ui_main_set_status("Could not open the Memory window");
		return;
	}
	if (w->valid)
		ui_panels_memory_place(w->x, w->y, w->w, w->h);
}

//
// The audio scope window: as the CW decoder window
//

static void remember_ascope(bool open)
{
	struct prefs_win *w = &G.prefs.win[PREFS_WIN_ASCOPE];
	int x;
	int y;
	int width;
	int height;

	if (ui_ascope_position(&x, &y)) {
		w->valid = true;
		w->x = x;
		w->y = y;
		if (ui_ascope_size(&width, &height)) {
			w->w = width;
			w->h = height;
		}
	}
	w->open = open;
}

static void ascope_toggle_now(void)
{
	const struct prefs_win *w = &G.prefs.win[PREFS_WIN_ASCOPE];

	if (ui_ascope_is_open()) {
		remember_ascope(false);
		ui_ascope_close();
	} else if (!ui_ascope_open()) {
		ui_main_set_status("Could not open the audio scope window");
	} else if (w->valid) {
		ui_ascope_place(w->x, w->y, w->w, w->h);
	}
	ui_main_set_ascope_open(ui_ascope_is_open());
}

static void on_ascope_toggle(void)
{
	G.ascope_toggle = true;
}

static const char *on_keyer_text(int i)
{
	return i >= 0 && i < PREFS_KEYER_N ? G.prefs.keyer[i] : NULL;
}

static void open_scope(int ms)
{
	const struct prefs_win *w = &G.prefs.win[ms == 0 ? PREFS_WIN_SCOPE_MAIN : PREFS_WIN_SCOPE_SUB];

	if (ms == 1 && link_one_scope()) {
		ui_main_set_status("This rig has one scope, MAIN");
		return;
	}
	if (!ui_scope_open(ms)) {
		ui_main_set_status("Could not open the scope window");
		return;
	}
	if (w->valid)
		ui_scope_move(ms, w->x, w->y);
	if (w->valid && w->w > 0)
		ui_scope_resize(ms, w->w, w->h);
}

static void remember_windows(void)
{
	SDL_Window *mw = main_window();
	int x;
	int y;

	if (mw != NULL) {
		SDL_GetWindowPosition(mw, &x, &y);
		int width;
		int height;

		SDL_GetWindowSize(mw, &width, &height);
		G.prefs.win[PREFS_WIN_MAIN] = (struct prefs_win){ true, x, y, true, width, height };
	}
	for (int ms = 0; ms < 2; ms++)
		remember_scope(ms, ui_scope_is_open(ms));
	remember_cwdec(ui_cwdec_is_open());
	remember_fdv(ui_fdv_is_open());
	remember_c4fm(ui_c4fm_is_open());
	snprintf(G.prefs.fdv_call, sizeof(G.prefs.fdv_call), "%s", fdv_callsign());
	G.prefs.fdvr_on = fdvr_enabled();
	remember_memory(ui_panels_memory_open());
	remember_dstar(ui_dstar_is_open() || G.dstar_held);	/* held: still open for a D-STAR rig */
	remember_ascope(ui_ascope_is_open());
}

// Scope windows: opened and closed here, outside any LVGL event of their own;
// the radio gets single or dual scope to match
//

static void scope_sync(void)
{
	for (int i = 0; i < 2; i++)
		ui_main_set_scope_open(i, ui_scope_is_open(i));
	link_scope_windows(ui_scope_is_open(0), ui_scope_is_open(1));
}

static void handle_windows(void)
{
	bool changed = false;

	for (size_t i = 0; i < G.n_closed; i++) {
		const int scope = ui_scope_window(G.closed[i]);

		if (ui_ascope_window(G.closed[i])) {	/* the audio scope window's close button */
			remember_ascope(false);
			ui_ascope_close();
			ui_main_set_ascope_open(false);
			continue;
		}
		if (ui_dstar_window(G.closed[i])) {	/* the D-STAR window's close button */
			remember_dstar(false);
			ui_dstar_close();
			continue;
		}
		if (ui_panels_memory_window(G.closed[i])) {	/* the Memory window's close button */
			remember_memory(false);
			ui_panels_memory_close();
			continue;
		}
		if (ui_fdv_window(G.closed[i])) {	/* the FreeDV window's close button: receiving goes on */
			remember_fdv(false);
			ui_fdv_close();
			continue;
		}
		if (ui_c4fm_window(G.closed[i])) {	/* the C4FM window's close button: receiving goes on */
			remember_c4fm(false);
			ui_c4fm_close();
			continue;
		}
		if (ui_cwdec_window(G.closed[i])) {	/* the CW decoder window's close button */
			remember_cwdec(false);
			ui_cwdec_close();
			continue;
		}

		if (scope >= 0) {
			remember_scope(scope, false);
			ui_scope_set_forget(scope);
			ui_scope_close(scope);
			changed = true;
		}
	}
	G.n_closed = 0;
	if (G.ascope_toggle) {
		G.ascope_toggle = false;
		ascope_toggle_now();
	}
	dstar_follow_rig();
	if (G.dstar_toggle) {
		G.dstar_toggle = false;
		dstar_toggle_now();
	}
	if (ui_panels_memory_take_close()) {	/* its CLOSE button */
		remember_memory(false);
		ui_panels_memory_close();
	}
	if (G.memory_toggle) {
		G.memory_toggle = false;
		memory_toggle_now();
	}
	if (G.fdv_toggle) {
		G.fdv_toggle = false;
		fdv_toggle_now();
	}
	if (G.c4fm_toggle) {
		G.c4fm_toggle = false;
		c4fm_toggle_now();
	}
	if (G.cwdec_toggle) {
		G.cwdec_toggle = false;
		cwdec_toggle_now();
	}
	// One scope rig (IC-9700): a SUB scope window from the last session closed again
	if (ui_scope_is_open(1) && link_one_scope()) {
		ui_scope_close(1);
		changed = true;
	}
	for (int i = 0; i < 2; i++) {
		if (!G.scope_toggle[i])
			continue;
		G.scope_toggle[i] = false;
		if (ui_scope_is_open(i)) {
			remember_scope(i, false);
			ui_scope_set_forget(i);
			ui_scope_close(i);
		} else {
			open_scope(i);
		}
		changed = true;
	}
	if (changed)
		scope_sync();
}

static void on_scope_toggle(int main_sub)
{
	if (main_sub >= 0 && main_sub <= 1)
		G.scope_toggle[main_sub] = true;
}

static void on_signal(int sig)
{
	(void)sig;
	G.quit = 1;
}

//
// Connection actions
//

//
// FreeDV's settings (and C4FM's, 2027-01-02) belong to a connection (2026-12-26): RECEIVE and TX RADE lit for one rig
// were on for the next one too. Another connection: the last one's into its entry, then the
// new one's. The same again: as it is
//

static const char *conn_id(const struct conn *c)
{
	return c->label[0] != '\0' ? c->label : c->host;
}

static void fdv_keep_now(void)
{
	struct conn_fdv f;
	struct conn_c4fm f4;
	bool changed = false;

	if (!G.fdv_loaded)
		return;
	ui_fdv_store(&f);
	ui_c4fm_store(&f4);
	for (size_t i = 0; i <= G.conns.count; i++) {
		struct conn *c = i < G.conns.count ? &G.conns.list[i] : &G.conns.current;

		if (strcmp(conn_id(c), G.fdv_conn) == 0 && (memcmp(&c->fdv, &f, sizeof(f)) != 0 || memcmp(&c->c4fm, &f4, sizeof(f4)) != 0)) {
			c->fdv = f;
			c->c4fm = f4;
			changed = true;
		}
	}
	if (changed && G.conns_path[0] != '\0' && conns_save(&G.conns, G.conns_path) != 0)
		log_msg("could not write %s", G.conns_path);
}

static void fdv_for(const struct conn *c)
{
	if (G.fdv_loaded && strcmp(conn_id(c), G.fdv_conn) == 0)
		return;
	fdv_keep_now();
	snprintf(G.fdv_conn, sizeof(G.fdv_conn), "%s", conn_id(c));
	fdv_rig_set_key(G.fdv_conn);
	G.fdv_loaded = true;
	ui_fdv_restore(&c->fdv);
	ui_c4fm_restore(&c->c4fm);
}

// Kept for all connections in one until 2026-12-26: to the one in use
static void fdv_from_prefs(void)
{
	struct conn *c = &G.conns.current;
	const int at = conns_find(&G.conns, c->label);

	if (G.prefs.fdv.keep && !c->fdv.keep) {
		c->fdv = G.prefs.fdv;
		if (at >= 0)
			G.conns.list[at].fdv = G.prefs.fdv;
		if (G.conns_path[0] != '\0' && conns_save(&G.conns, G.conns_path) != 0)
			log_msg("could not write %s", G.conns_path);
	}
	memset(&G.prefs.fdv, 0, sizeof(G.prefs.fdv));
}

static void do_connect(const struct conn *c)
{
	if (c->host[0] == '\0') {
		ui_main_set_status("No server set: open Connect Set");
		return;
	}
	if (G.rig_dir[0] == '\0') {
		ui_main_set_status("No rig files found (set WFBA2_RIG_DIR)");
		log_msg("no rig files directory found");
		return;
	}
	fdv_for(c);	/* before the old session goes: RADE keyed on it ends there */
	c4fm_txtest_stop();	/* and the C4FM transmit test */
	if (link_open(c, G.rig_dir, true) != 0)
		ui_main_set_status("Could not start the connection");
}

static void on_tune(int main_sub, int steps)
{
	link_tune(main_sub, steps);	/* refused (locked, not connected): nothing happens */
}

// MP-W: the receiver's frequency and mode to the newest memo pad (saved at once). MP-R:
// the next pad, newest first, to the receiver (app/memopad.h)
static void on_memo_pad(int main_sub, bool write)
{
	struct link_view v;
	const struct radio_rx *rx;
	const struct memopad_entry *e;
	char t[64];

	link_poll(&v);
	if (!v.connected)
		return;
	if (write) {
		rx = &v.radio.rx[link_rx_index(&v.radio, main_sub)];
		if (!rx->freq_valid[0])
			return;
		memopad_write(&G.prefs.memopad, rx->freq_hz[0], rx->mode[0].valid ? rx->mode[0].name : "",
			rx->mode[0].valid ? rx->mode[0].data : 0, rx->mode[0].valid ? rx->mode[0].filter : 1);
		prefs_store();
		snprintf(t, sizeof(t), "Memo pad written (%d of %d)", memopad_count(&G.prefs.memopad), MEMOPAD_N);
		ui_main_set_status(t);
		return;
	}
	e = memopad_read(&G.prefs.memopad);
	if (e == NULL) {
		ui_main_set_status("Memo pads empty: MP-W writes one");
		return;
	}
	if (link_set_freq(main_sub, e->freq_hz) == 0 && e->mode[0] != '\0')
		link_set_mode_name(main_sub, e->mode, e->data, e->filter);
}

static void on_step_next(int main_sub)
{
	link_set_step(main_sub, scale_next_step(link_get_step(main_sub)));
}

// 1Hz (by the MAIN dial): 1 Hz steps on MAIN while on; the step before comes back when off
static void on_one_hz(bool on)
{
	static uint32_t G_SAVED_STEP = 100;

	if (on) {
		G_SAVED_STEP = link_get_step(0);
		link_set_step(0, 1);
	} else {
		link_set_step(0, G_SAVED_STEP);
	}
}

static void on_connect_set(void);

static void on_connect_toggle(void)
{
	struct link_view v;

	link_poll(&v);
	if (v.open) {
		c4fm_txtest_stop();	/* before the disconnect: the mode goes back with it */
		link_close();
		return;
	}
	if (G.conns.current.host[0] == '\0') {
		on_connect_set();
		return;
	}
	do_connect(&G.conns.current);
}

static const struct ui_connect_events C_CONNECT_EVENTS = { do_connect, NULL };

static void on_connect_set(void)
{
	ui_connect_open(G.page, &G.conns, G.conns_path[0] != '\0' ? G.conns_path : NULL, &C_CONNECT_EVENTS);
}

static void on_quit(void)
{
	G.quit = 1;
}

static void on_voice_toggle(void)
{
	ui_panels_voice_toggle();
}

static void on_keyer_toggle(void)
{
	ui_panels_keyer_toggle();
}

static void on_setmode_toggle(void)
{
	ui_panels_setmode_toggle();
}

static void on_memory_toggle(void)
{
	G.memory_toggle = true;	/* a window: opened in the main loop, outside the toolbar's event */
}

// AF / MUTE (wfba2's own level per receiver) into the settings
static void on_local_audio_changed(void)
{
	for (int ms = 0; ms < 2; ms++) {
		G.prefs.af[ms] = link_local_af(ms);
		G.prefs.mute[ms] = link_local_mute(ms);
	}
	prefs_store();
}

// Option > Arc meter into the settings
static void on_meter_changed(bool arc)
{
	G.prefs.meter_arc = arc;
	prefs_store();
}

// Option > SUB band read into the settings
static void on_band_exchange_changed(bool on)
{
	G.prefs.band_exchange = on;
	prefs_store();
}

static const struct ui_main_events C_MAIN_EVENTS = {
	on_connect_toggle, on_connect_set, on_quit, on_tune, on_step_next, on_one_hz, on_scope_toggle,
	on_voice_toggle, on_keyer_toggle, on_setmode_toggle, on_memory_toggle,
	on_local_audio_changed, on_meter_changed, on_band_exchange_changed, on_keyer_text, on_cwdec_toggle,
	on_ascope_toggle, on_dstar_toggle, on_fdv_toggle, on_c4fm_toggle,
	on_memo_pad
};

//
// RX GAIN moved on the main window: into the connection in use and its saved entry,
// once the slider has stood still for C_RX_GAIN_SAVE_MS (2026-12-12)
//

static void keep_rx_gain(void)
{
	const unsigned int pct = link_get_rx_gain();
	const uint32_t now = SDL_GetTicks();

	if (G.rx_gain_seen == 0) {	/* the first look: nothing moved yet */
		G.rx_gain_seen = pct;
		return;
	}
	if (pct != G.rx_gain_seen) {
		G.rx_gain_seen = pct;
		G.rx_gain_at = now;
		return;
	}
	if (G.rx_gain_at == 0 || now - G.rx_gain_at < C_RX_GAIN_SAVE_MS)
		return;
	G.rx_gain_at = 0;
	if (pct == G.conns.current.rx_gain)
		return;	/* a connect picks up the connection's own value: nothing new */
	G.conns.current.rx_gain = pct;
	for (size_t i = 0; i < G.conns.count; i++)
		if (strcmp(G.conns.list[i].label, G.conns.current.label) == 0)
			G.conns.list[i].rx_gain = pct;
	if (G.conns_path[0] != '\0' && conns_save(&G.conns, G.conns_path) != 0)
		log_msg("could not write %s", G.conns_path);
}

//
// Poll the connection a few times a second
//

static void poll_timer(lv_timer_t *t)
{
	struct link_view v;

	(void)t;
	link_poll(&v);
	ui_main_set_profile(G.conns.current.label);	/* Connect Set may have picked another */
	ui_main_update(&v);
	keep_rx_gain();
	if (v.ctl_notes != G.ctl_notes_shown) {	/* a refused command (2026-12-12) */
		G.ctl_notes_shown = v.ctl_notes;
		ui_main_set_status(v.ctl_note);
	}
	ui_scope_update(&v);
	ui_panels_update(&v);
	rxtap_pump(v.connected ? link_session() : NULL);	/* the pass's RX audio for the decoder and the audio scope */
	ui_cwdec_update(&v);	/* the decoder fed every 50 ms */
	fdv_glue_pass(&v);	/* FreeDV RADE and Reporter (core additions 91 / 92): the pass's audio and frequency */
	c4fm_glue_pass();	/* C4FM receive (core addition 96) */
	c4fm_txtest_pass(&v);	/* its transmit test (core addition 97) */
	ui_fdv_update(&v);
	ui_c4fm_update(&v);
	ui_dstar_update(&v);	/* the D-STAR book learns, the window */
	ui_ascope_update(&v);
	ui_audio_update();
	ui_scope_set_update(&v);
}

//
// Shot mode: render and write the screen as PPM (P6)
//

static int write_shot(const char *path)
{
	lv_draw_buf_t *buf;
	FILE *f;
	int rc = 0;

	for (int i = 0; i < 10; i++) {
		lv_timer_handler();
		SDL_Delay(5);
	}
	lv_refr_now(G.display);

	buf = lv_snapshot_take(G.screen, LV_COLOR_FORMAT_RGB888);
	if (buf == NULL)
		return -1;
	f = fopen(path, "wb");
	if (f == NULL) {
		lv_draw_buf_destroy(buf);
		return -1;
	}
	fprintf(f, "P6\n%u %u\n255\n", (unsigned int)buf->header.w, (unsigned int)buf->header.h);
	for (uint32_t y = 0; y < buf->header.h; y++) {
		const uint8_t *row = buf->data + (size_t)y * buf->header.stride;

		for (uint32_t x = 0; x < buf->header.w; x++) {
			const uint8_t px[3] = { row[3 * x + 2], row[3 * x + 1], row[3 * x] };	/* stored B, G, R */

			if (fwrite(px, 1, 3, f) != 3)
				rc = -1;
		}
	}
	if (fclose(f) != 0)
		rc = -1;
	lv_draw_buf_destroy(buf);
	return rc;
}

//
// Start-up
//

static void load_settings(void)
{
	conns_init(&G.conns);
	if (paths_connections_file(G.conns_path, sizeof(G.conns_path)) != 0) {
		G.conns_path[0] = '\0';
		log_msg("no settings directory: connections are not kept");
	} else if (conns_load(&G.conns, G.conns_path) != 0) {
		log_msg("could not read %s", G.conns_path);
	} else {
		log_msg("connections: %s (%zu saved)", G.conns_path, G.conns.count);
	}
	prefs_init(&G.prefs);
	if (prefs_file(G.prefs_path, sizeof(G.prefs_path)) != 0)
		G.prefs_path[0] = '\0';
	else
		prefs_load(&G.prefs, G.prefs_path);
	if (paths_rig_dir(G.rig_dir, sizeof(G.rig_dir)) != 0)
		G.rig_dir[0] = '\0';
	else
		log_msg("rig files: %s", G.rig_dir);
}

int main(int argc, char *argv[])
{
	const char *shot = NULL;
	const char *connect_name = NULL;
	bool shot_dialog = false;
	bool connect_now = false;
	struct sigaction sa;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) {
			shot = argv[++i];
		} else if (strcmp(argv[i], "--scope") == 0 && i + 1 < argc) {
			const char *which = argv[++i];

			G_START_SCOPE[0] = strcmp(which, "main") == 0 || strcmp(which, "both") == 0;
			G_START_SCOPE[1] = strcmp(which, "sub") == 0 || strcmp(which, "both") == 0;
			if (!G_START_SCOPE[0] && !G_START_SCOPE[1]) {
				fprintf(stderr, "error: --scope main|sub|both\n");
				return EXIT_FAILURE;
			}
		} else if (strcmp(argv[i], "--trace") == 0) {
			link_set_trace(true);
			ui_sdl_set_trace(true);
		} else if (strcmp(argv[i], "--dialog") == 0) {
			shot_dialog = true;
		} else if (strcmp(argv[i], "--connect") == 0) {
			connect_now = true;
			if (i + 1 < argc && argv[i + 1][0] != '-')
				connect_name = argv[++i];
		} else {
			fprintf(stderr, "usage: %s [--connect [NAME]] [--scope main|sub|both] [--trace] [--shot FILE.ppm [--dialog]]\n", argv[0]);
			return EXIT_FAILURE;
		}
	}

	memset(&G, 0, sizeof(G));
	load_settings();
	link_set_rx_gain(G.conns.current.rx_gain);	/* RX GAIN shows the connection in use before a connect */

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	lv_init();
	ui_sdl_init();
	G.display = lv_sdl_window_create(UI_MAIN_W, UI_MAIN_H);
	if (G.display == NULL) {
		fprintf(stderr, "error: cannot open the window\n");
		return EXIT_FAILURE;
	}
	lv_sdl_window_set_title(G.display, "wfba2 Remote Control");
	ui_sdl_scalable(G.display, UI_MAIN_W, UI_MAIN_H, main_fit, NULL);
	{
		SDL_Window *w = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.display));

		G.main_win = w != NULL ? SDL_GetWindowID(w) : 0;
		ui_sdl_set_owner(w);
	}
	{
		// Which SDL and video driver: under Wayland a program cannot place its windows
		// (the desktop does), so the saved window places are not applied there
		SDL_version v;
		const char *drv = SDL_GetCurrentVideoDriver();

		SDL_GetVersion(&v);
		log_msg("SDL %u.%u.%u, video driver %s", (unsigned int)v.major, (unsigned int)v.minor,
			(unsigned int)v.patch, drv != NULL ? drv : "none");
	}
	SDL_SetEventFilter(event_filter, NULL);

	{
		lv_group_t *g = lv_group_create();
		lv_indev_t *kb;

		lv_group_set_default(g);
		lv_sdl_mouse_create();
		lv_sdl_mousewheel_create();
		kb = lv_sdl_keyboard_create();
		lv_indev_set_group(kb, g);
	}

	G.screen = lv_screen_active();
	for (int ms = 0; ms < 2; ms++) {
		link_set_local_af(ms, G.prefs.af[ms]);
		link_set_local_mute(ms, G.prefs.mute[ms]);
	}
	link_set_band_exchange(G.prefs.band_exchange);
	// The body in a page of the design size (centred as the window grows), the bars on
	// the screen
	G.page = lv_obj_create(G.screen);
	lv_obj_remove_style_all(G.page);
	lv_obj_set_size(G.page, UI_MAIN_W, UI_MAIN_H);
	lv_obj_remove_flag(G.page, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(G.page, LV_OBJ_FLAG_SCROLLABLE);
	ui_main_create(G.page, &C_MAIN_EVENTS);
	ui_main_set_meter_arc(G.prefs.meter_arc);
	ui_panels_create(G.page, &G.prefs, prefs_store);
	ui_audio_create(G.page, &G.prefs, prefs_store);
	ui_about_create(G.page);
	link_set_audio_devices(G.prefs.audio_out, G.prefs.audio_in);
	ui_scope_settings(&G.prefs.scope, ui_scope_set_toggle, prefs_store);
	ui_scope_set_init(&G.prefs.scope, prefs_store);
	ui_ascope_settings(&G.prefs.ascope, &G.prefs.scope, prefs_store);
	if (G.prefs.win[PREFS_WIN_MAIN].valid && main_window() != NULL) {
		SDL_SetWindowPosition(main_window(), G.prefs.win[PREFS_WIN_MAIN].x, G.prefs.win[PREFS_WIN_MAIN].y);
		ui_sdl_set_size(G.display, G.prefs.win[PREFS_WIN_MAIN].w, G.prefs.win[PREFS_WIN_MAIN].h);
	}
	ui_main_set_profile(G.conns.current.label);
	if (G.conns.current.label[0] != '\0') {
		char text[CONN_LABEL_MAX + 32];

		snprintf(text, sizeof(text), "Disconnected  %s", G.conns.current.label);
		ui_main_set_status(text);
	}

	if (shot != NULL) {
		int rc;

		if (shot_dialog)
			on_connect_set();
		rc = write_shot(shot);
		if (rc != 0)
			fprintf(stderr, "error: cannot write %s\n", shot);
		return rc == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
	}

	// FreeDV before the first connect, which takes its connection's settings
	fdv_glue_init();	/* the core's FreeDV with wfba2 as its host */
	c4fm_glue_init();	/* C4FM receive (2027-01-02) */
	fdv_set_callsign(G.prefs.fdv_call);	/* the call sign RADE transmit sends */
	fdvr_set_host(G.prefs.fdvr_host);	/* FreeDV Reporter (2026-12-24): grid square = my_locator */
	fdvr_set_grid(G.prefs.my_locator);
	fdvr_set_enabled(G.prefs.fdvr_on);
	ui_fdv_my_locator(G.prefs.my_locator, sizeof(G.prefs.my_locator));
	fdv_from_prefs();

	if (connect_now) {
		const int at = connect_name != NULL ? conns_find(&G.conns, connect_name) : -1;

		if (connect_name != NULL && at < 0) {
			fprintf(stderr, "error: no saved connection named %s\n", connect_name);
			return EXIT_FAILURE;
		}
		if (at >= 0)
			G.conns.current = G.conns.list[at];
		do_connect(&G.conns.current);
	}

	// The scope windows of --scope, else those open at the end of the last run
	if (!G_START_SCOPE[0] && !G_START_SCOPE[1]) {
		G_START_SCOPE[0] = G.prefs.win[PREFS_WIN_SCOPE_MAIN].open;
		G_START_SCOPE[1] = G.prefs.win[PREFS_WIN_SCOPE_SUB].open;
	}
	G.scope_toggle[0] = G_START_SCOPE[0];
	G.scope_toggle[1] = G_START_SCOPE[1];
	G.cwdec_toggle = G.prefs.win[PREFS_WIN_CWDEC].open;	/* open at the end of the last run */
	G.fdv_toggle = G.prefs.win[PREFS_WIN_FDV].open;
	G.c4fm_toggle = G.prefs.win[PREFS_WIN_C4FM].open;
	fdv_for(&G.conns.current);	/* not connected at the start: those of the one Connect uses */
	G.memory_toggle = G.prefs.win[PREFS_WIN_MEMORY].open;
	G.dstar_held = G.prefs.win[PREFS_WIN_DSTAR].open;	/* opened once a rig with D-STAR is connected */
	ui_dstar_book(&G.prefs.dstar, &G.prefs.dstar_acc, prefs_store);
	ui_dstar_my_locator(G.prefs.my_locator);
	ui_main_my_locator(G.prefs.my_locator);
	G.ascope_toggle = G.prefs.win[PREFS_WIN_ASCOPE].open;
	lv_timer_create(poll_timer, C_POLL_MS, NULL);
	while (!G.quit) {
		uint32_t wait = lv_timer_handler();

		handle_windows();
		ui_sdl_process();	/* windows resized: laid out for their new size */
		handle_wheel();

		SDL_Delay(wait > 10 ? 10 : (wait == 0 ? 1 : wait));
	}

	//
	// Leave the radio cleanly: PTT off and disconnect go out before the window closes;
	// the window positions and the open scope windows kept for the next run
	//
	fdv_keep_now();	/* before RADE stops: RECEIVE as it was left */
	fdvr_shutdown();	/* off qso.freedv.org */
	fdv_shutdown();	/* FreeDV receive stopped, the receiver's audio back (2026-12-24) */
	c4fm_txtest_stop();	/* unkeyed, the mode back, before the disconnect */
	c4fm_shutdown();
	remember_windows();
	prefs_store();
	link_close();
	link_wait();
	log_msg("exit");
	return EXIT_SUCCESS;
}
