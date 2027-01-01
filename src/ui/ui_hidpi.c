// SPDX-License-Identifier: GPL-3.0-or-later
//
// Drawing at the window's own pixels (2027-01-01). LVGL lays everything out in points and
// puts what is to be drawn in a list of tasks (fill, border, text, line, arc, image); its
// software renderer then draws them one by one. This takes that renderer's place for a
// display with more pixels than points: each task is enlarged and drawn by the same
// renderer in a buffer of the window's size. The layout, the pointer and every widget know
// nothing of it, and a display with a pixel to a point is drawn exactly as before.
//
// Text: where each letter goes is LVGL's layout; its shape comes from the same font as
// outlines (ui_font_ttf.c), at the size in pixels. Words keep their places in the layout.
//
// LVGL 9.2.2's private structures are used (the draw unit, the layers); LVGL itself is not
// changed.
//

#include "ui/ui_hidpi.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <src/lvgl_private.h>

#include "app/log.h"
#include "ui/ui_font_ttf.h"

// LVGL's copy of stb_truetype, here reading from memory
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <src/libs/tiny_ttf/stb_truetype_htcw.h>

LV_FONT_DECLARE(ui_font_mono_12)
LV_FONT_DECLARE(ui_font_mono_14)
LV_FONT_DECLARE(ui_font_mono_16)
LV_FONT_DECLARE(ui_font_mono_20)
LV_FONT_DECLARE(ui_font_mono_24)

#define C_SURFACES	10
#define C_PICS		16
#define C_UNIT_SW	1	/* DRAW_UNIT_ID_SW in lv_draw_sw.c */

struct surface {
	lv_display_t *disp;
	SDL_Renderer *r;
	SDL_Texture *tex;
	lv_draw_buf_t *buf;
	int pw;
	int ph;
	double kx;
	double ky;
	double k;		/* the smaller: sizes that have no direction (text, widths, radii) */
	lv_display_flush_cb_t flush;	/* the SDL driver's */
};

static struct {
	struct surface surf[C_SURFACES];
	struct ui_hidpi_pic *pic[C_PICS];
	int32_t (*sw_dispatch)(lv_draw_unit_t *u, lv_layer_t *layer);
} G;

static struct surface *surface_of(const lv_display_t *disp)
{
	for (int i = 0; disp != NULL && i < C_SURFACES; i++) {
		if (G.surf[i].disp == disp)
			return &G.surf[i];
	}
	return NULL;
}

//
// Points to pixels: an edge lands on the same pixel whichever box it belongs to, so what
// touches in points touches in pixels
//

static int32_t edge(double v, double k)
{
	return (int32_t)floor(v * k + 0.5);
}

static lv_area_t to_px(const struct surface *s, const lv_area_t *a)
{
	lv_area_t o;

	o.x1 = edge(a->x1, s->kx);
	o.y1 = edge(a->y1, s->ky);
	o.x2 = edge(a->x2 + 1, s->kx) - 1;
	o.y2 = edge(a->y2 + 1, s->ky) - 1;
	return o;
}

// A width or radius; what was there stays at least a pixel
static int32_t size_px(const struct surface *s, int32_t v)
{
	if (v <= 0 || v == LV_RADIUS_CIRCLE)
		return v;
	return LV_MAX(edge(v, s->k), 1);
}

//
// Outline fonts: the faces, and which one and what size a built-in font was made from
//

enum { FACE_TEXT, FACE_ICONS, FACE_MONO, FACES };

static struct {
	bool tried;
	bool ok;
	stbtt_fontinfo info;
} G_FACE[FACES];

static const stbtt_fontinfo *face(int n)
{
	static const unsigned char *const C_DATA[FACES] = { ui_ttf_text, ui_ttf_icons, ui_ttf_mono };

	if (!G_FACE[n].tried) {
		G_FACE[n].tried = true;
		G_FACE[n].ok = stbtt_InitFont(&G_FACE[n].info, C_DATA[n], 0) != 0;
	}
	return G_FACE[n].ok ? &G_FACE[n].info : NULL;
}

// The font's size (em, as lv_font_conv made it) in points; *mono: DejaVu Sans Mono first
static double font_size(const lv_font_t *f, bool *mono)
{
	static const struct { const lv_font_t *f; int size; bool mono; } C_FONTS[] = {
		{ &lv_font_montserrat_8, 8, false }, { &lv_font_montserrat_10, 10, false },
		{ &lv_font_montserrat_12, 12, false }, { &lv_font_montserrat_14, 14, false },
		{ &lv_font_montserrat_16, 16, false }, { &lv_font_montserrat_20, 20, false },
		{ &lv_font_montserrat_24, 24, false }, { &lv_font_montserrat_40, 40, false },
		{ &ui_font_mono_12, 12, true }, { &ui_font_mono_14, 14, true }, { &ui_font_mono_16, 16, true },
		{ &ui_font_mono_20, 20, true }, { &ui_font_mono_24, 24, true },
	};

	for (size_t i = 0; i < sizeof(C_FONTS) / sizeof(C_FONTS[0]); i++) {
		if (C_FONTS[i].f == f) {
			*mono = C_FONTS[i].mono;
			return C_FONTS[i].size;
		}
	}
	// A font added without an entry here: about the right size
	*mono = false;
	return f->line_height * 0.9;
}

// The face with this character, and its glyph there; -1: none
static int find_face(uint32_t cp, bool mono, int *glyph)
{
	const int order[] = { mono ? FACE_MONO : FACE_TEXT, FACE_TEXT, FACE_ICONS };

	for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
		const stbtt_fontinfo *fi = face(order[i]);

		*glyph = fi != NULL ? stbtt_FindGlyphIndex(fi, (int)cp) : 0;
		if (*glyph != 0)
			return order[i];
	}
	return -1;
}

//
// Drawn letters, kept: an alpha picture for a face, glyph, size (1/64 pixel) and the
// quarter of a pixel it starts at. Emptied when it grows full (many sizes, while a window
// is dragged larger)
//

#define C_GLYPHS	4096	/* a power of two */
#define C_PHASES	4

struct glyph {
	uint32_t key;		/* 0: free */
	uint32_t size;
	int w;
	int h;
	int x;			/* from the pen, to the right */
	int y;			/* from the baseline, down */
	uint8_t *a;
};

static struct glyph G_GLYPH[C_GLYPHS];
static unsigned int G_GLYPH_N;

static const struct glyph *glyph_get(int fc, int gl, double size, int phase)
{
	const uint32_t sz = (uint32_t)lround(size * 64.0);
	const uint32_t key = ((uint32_t)gl << 5) | ((uint32_t)fc << 3) | ((uint32_t)phase << 1) | 1u;
	uint32_t i = (key * 2654435761u ^ sz * 40503u) >> 7;
	const stbtt_fontinfo *fi = face(fc);
	struct glyph *g;
	float sc;
	float sub;
	int x0;
	int y0;
	int x1;
	int y1;

	if (G_GLYPH_N > C_GLYPHS * 3 / 4) {
		for (int n = 0; n < C_GLYPHS; n++)
			free(G_GLYPH[n].a);
		memset(G_GLYPH, 0, sizeof(G_GLYPH));
		G_GLYPH_N = 0;
	}
	for (;; i++) {
		g = &G_GLYPH[i & (C_GLYPHS - 1)];
		if (g->key == 0)
			break;
		if (g->key == key && g->size == sz)
			return g;
	}
	if (fi == NULL)
		return NULL;
	sc = stbtt_ScaleForMappingEmToPixels(fi, (float)sz / 64.0f);
	sub = (float)phase / (float)C_PHASES;
	stbtt_GetGlyphBitmapBoxSubpixel(fi, gl, sc, sc, sub, 0.0f, &x0, &y0, &x1, &y1);
	if (x1 > x0 && y1 > y0) {
		g->a = calloc((size_t)(x1 - x0) * (size_t)(y1 - y0), 1);
		if (g->a == NULL)
			return NULL;
		stbtt_MakeGlyphBitmapSubpixel(fi, g->a, x1 - x0, y1 - y0, x1 - x0, sc, sc, sub, 0.0f, gl);
	}
	g->key = key;
	g->size = sz;
	g->w = x1 > x0 ? x1 - x0 : 0;
	g->h = y1 > y0 ? y1 - y0 : 0;
	g->x = x0;
	g->y = y0;
	G_GLYPH_N++;
	return g;
}

//
// Kerning between two characters of Montserrat, as a share of the font's size: from the
// largest built-in font's table, which has it to 1/640. (The outline font's own table is not
// found by LVGL's stb_truetype: it reads its offset from the start of the file)
//

static double kerning(uint32_t a, uint32_t b)
{
	const lv_font_t *font = &lv_font_montserrat_40;
	const lv_font_fmt_txt_dsc_t *d = font->dsc;
	const lv_font_fmt_txt_kern_classes_t *k = d->kern_dsc;
	lv_font_glyph_dsc_t ga;
	lv_font_glyph_dsc_t gb;
	int l;
	int r;

	if (a < 0x20 || a > 0x7f || b < 0x20 || b > 0x7f || d->kern_classes == 0 || k == NULL)
		return 0.0;
	memset(&ga, 0, sizeof(ga));
	memset(&gb, 0, sizeof(gb));
	if (!font->get_glyph_dsc(font, &ga, a, 0) || !font->get_glyph_dsc(font, &gb, b, 0))
		return 0.0;
	l = k->left_class_mapping[ga.gid.index];
	r = k->right_class_mapping[gb.gid.index];
	if (l == 0 || r == 0)
		return 0.0;
	return k->class_pair_values[(l - 1) * k->right_class_cnt + (r - 1)] * (double)d->kern_scale / 16.0 / 16.0 / 40.0;
}

// A letter's own width, with the kerning to the next character (0: none)
static double advance(int fc, int gl, uint32_t cp, uint32_t next, double size)
{
	const stbtt_fontinfo *fi = face(fc);
	int adv;
	int lsb;

	if (fi == NULL)
		return 0.0;
	stbtt_GetGlyphHMetrics(fi, gl, &adv, &lsb);
	return adv * (double)stbtt_ScaleForMappingEmToPixels(fi, (float)size) +
		(fc == FACE_TEXT && next != 0 ? kerning(cp, next) * size : 0.0);
}

//
// A built-in font hands out its own glyph numbers: the character of each, found once by
// asking the font for every character it can have
//

#define C_MAPS		16
#define C_MAP_N		256

struct map {
	const lv_font_t *font;
	uint16_t cp[C_MAP_N];
};

static void map_add(struct map *m, uint32_t cp)
{
	lv_font_glyph_dsc_t g;

	memset(&g, 0, sizeof(g));
	if (m->font->get_glyph_dsc(m->font, &g, cp, 0) && !g.is_placeholder && g.gid.index < C_MAP_N)
		m->cp[g.gid.index] = (uint16_t)cp;
}

static uint32_t char_of(const lv_font_t *font, uint32_t index)
{
	static struct map C_MAP[C_MAPS];
	struct map *m = NULL;

	if (font == NULL || index >= C_MAP_N)
		return 0;
	for (int i = 0; i < C_MAPS; i++) {
		if (C_MAP[i].font == font)
			return C_MAP[i].cp[index];
		if (C_MAP[i].font == NULL) {
			m = &C_MAP[i];
			break;
		}
	}
	if (m == NULL)
		return 0;
	m->font = font;
	for (uint32_t cp = 0x20; cp < 0x100; cp++)
		map_add(m, cp);
	map_add(m, 0x2022);
	for (uint32_t cp = 0xf000; cp < 0xf8ff; cp++)	/* the icons */
		map_add(m, cp);
	return m->cp[index];
}

//
// Text. Each word starts and ends where the layout has it (so a cursor fits, and nothing
// before a changing number moves); its letters lie at the font's own distances, what the
// layout's whole points make more or less shared among them
//

#define C_WORD		64	/* letters; a longer word goes on as the next */

struct letter {
	uint32_t cp;
	int fc;
	int gl;
	lv_color_t color;
	lv_opa_t opa;
	double x;		/* from the word's start, pixels */
};

// The label being drawn: LVGL goes over its letters in points and calls label_cb
static struct {
	const struct surface *s;
	lv_draw_unit_t *u;		/* the pixels */
	const lv_draw_label_dsc_t *dsc;
	double size;			/* pixels */
	bool mono;

	//
	// The word so far: its first letter and the last one's place, in points
	//
	struct letter word[C_WORD];
	int n;
	int32_t x0;
	int32_t pen;
	int32_t top;
} G_LBL;

static void glyph_draw(lv_draw_unit_t *u, const struct glyph *g, int32_t x, int32_t base, lv_color_t color, lv_opa_t opa)
{
	lv_draw_sw_blend_dsc_t b;
	lv_area_t a;

	if (g == NULL || g->a == NULL)
		return;
	a.x1 = x + g->x;
	a.y1 = base + g->y;
	a.x2 = a.x1 + g->w - 1;
	a.y2 = a.y1 + g->h - 1;
	memset(&b, 0, sizeof(b));
	b.color = color;
	b.opa = opa;
	b.mask_buf = g->a;
	b.mask_area = &a;
	b.mask_stride = g->w;
	b.blend_area = &a;
	b.mask_res = LV_DRAW_SW_MASK_RES_CHANGED;
	lv_draw_sw_blend(u, &b);
}

static void word_draw(void)
{
	const struct surface *s = G_LBL.s;
	const lv_font_t *font = G_LBL.dsc->font;
	const struct letter *last;
	int32_t base;
	double wide;
	double more;

	if (G_LBL.n == 0)
		return;
	last = &G_LBL.word[G_LBL.n - 1];
	// The word's width in the layout less its own, a share for each letter
	wide = (G_LBL.pen - G_LBL.x0 + lv_font_get_glyph_width(font, last->cp, 0)) * s->kx;
	more = (wide - last->x - advance(last->fc, last->gl, last->cp, 0, G_LBL.size)) / G_LBL.n;
	base = edge(G_LBL.top + font->line_height - font->base_line, s->ky);
	for (int i = 0; i < G_LBL.n; i++) {
		const struct letter *l = &G_LBL.word[i];
		const double x = G_LBL.x0 * s->kx + l->x + more * (i + 0.5) + 0.5 / C_PHASES;
		const int32_t xi = (int32_t)floor(x);

		glyph_draw(G_LBL.u, glyph_get(l->fc, l->gl, G_LBL.size, (int)((x - xi) * C_PHASES)), xi, base,
			l->color, l->opa);
	}
	G_LBL.n = 0;
}

static void letter_add(const lv_draw_glyph_dsc_t *gd)
{
	const uint32_t cp = char_of(gd->g->resolved_font, gd->g->gid.index);
	const int32_t pen = gd->bg_coords->x1;
	const int32_t top = gd->bg_coords->y1;
	const int32_t space = G_LBL.dsc->letter_space;
	struct letter *l;
	int gl;
	const int fc = find_face(cp, G_LBL.mono, &gl);
	double x = 0.0;

	if (fc < 0)
		return;
	if (G_LBL.n > 0) {
		const struct letter *p = &G_LBL.word[G_LBL.n - 1];

		// Straight after the letter before it: the same word
		if (G_LBL.n < C_WORD && top == G_LBL.top &&
				pen == G_LBL.pen + space + lv_font_get_glyph_width(G_LBL.dsc->font, p->cp, cp))
			x = p->x + advance(p->fc, p->gl, p->cp, fc == p->fc ? cp : 0, G_LBL.size) + space * G_LBL.s->kx;
		else
			word_draw();
	}
	if (G_LBL.n == 0)
		G_LBL.x0 = pen;
	l = &G_LBL.word[G_LBL.n++];
	l->cp = cp;
	l->fc = fc;
	l->gl = gl;
	l->color = gd->color;
	l->opa = gd->opa;
	l->x = x;
	G_LBL.pen = pen;
	G_LBL.top = top;
}

static void label_cb(lv_draw_unit_t *u, lv_draw_glyph_dsc_t *gd, lv_draw_fill_dsc_t *fd, const lv_area_t *fa)
{
	(void)u;
	if (gd != NULL && gd->g != NULL && gd->format != LV_FONT_GLYPH_FORMAT_NONE)
		letter_add(gd);
	if (fd != NULL && fa != NULL) {
		const lv_area_t a = to_px(G_LBL.s, fa);

		lv_draw_sw_fill(G_LBL.u, fd, &a);
	}
}

static void label(const struct surface *s, lv_draw_unit_t *u, const lv_draw_task_t *t)
{
	const lv_draw_label_dsc_t *d = t->draw_dsc;
	lv_draw_unit_t pt;
	lv_area_t clip = t->clip_area;

	if (d->opa <= LV_OPA_MIN)
		return;
	// In points, whole lines (a word's place hangs on its first letter) and a point more
	// above and below (a letter's edge may round over the limit)
	memset(&pt, 0, sizeof(pt));
	clip.x1 = LV_MIN(clip.x1, t->area.x1) - 4096;
	clip.x2 = LV_MAX(clip.x2, t->area.x2) + 4096;
	clip.y1 -= 2;
	clip.y2 += 2;
	pt.target_layer = u->target_layer;
	pt.clip_area = &clip;
	G_LBL.n = 0;
	G_LBL.s = s;
	G_LBL.u = u;
	G_LBL.dsc = d;
	G_LBL.size = font_size(d->font, &G_LBL.mono) * s->k;
	lv_draw_label_iterate_characters(&pt, d, &t->area, label_cb);
	word_draw();
}

//
// Images: canvases only. With a picture in pixels (ui_hidpi_pic) that one, else enlarged:
// whole pixels at a whole scale, smoothed between
//

static uint32_t image_px(const lv_draw_buf_t *b, int x, int y)
{
	const uint8_t *row = b->data + (size_t)y * b->header.stride;

	if (b->header.cf == LV_COLOR_FORMAT_RGB565) {
		uint16_t v;

		memcpy(&v, row + (size_t)x * 2, 2);
		return 0xff000000u | (uint32_t)((v >> 11) * 255 / 31) << 16 | (uint32_t)(((v >> 5) & 63) * 255 / 63) << 8 |
			(uint32_t)((v & 31) * 255 / 31);
	} else {
		uint32_t v;

		memcpy(&v, row + (size_t)x * 4, 4);
		return v | 0xff000000u;
	}
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t f)	/* f 0 .. 256 */
{
	const uint32_t rb = ((a & 0xff00ffu) * (256 - f) + (b & 0xff00ffu) * f) >> 8 & 0xff00ffu;
	const uint32_t g = ((a & 0xff00u) * (256 - f) + (b & 0xff00u) * f) >> 8 & 0xff00u;

	return 0xff000000u | rb | g;
}

static const struct ui_hidpi_pic *pic_of(const void *data)
{
	for (int i = 0; i < C_PICS; i++) {
		if (G.pic[i] != NULL && G.pic[i]->of == data)
			return G.pic[i];
	}
	return NULL;
}

// Where pixel i of n falls in m points: the point and the share of the next (of 256)
struct from {
	int32_t at;
	uint32_t f;
};

static struct from from_px(int i, int n, int m, bool whole)
{
	struct from o = { 0, 0 };
	double p;

	if (whole) {
		o.at = LV_MIN(i * m / n, m - 1);
		return o;
	}
	p = LV_MAX((i + 0.5) * m / n - 0.5, 0.0);
	o.at = LV_MIN((int32_t)p, m - 1);
	if (o.at < m - 1)
		o.f = (uint32_t)((p - o.at) * 256.0);
	return o;
}

static uint32_t *out_row(const lv_layer_t *l, const lv_area_t *c, int32_t y)
{
	return lv_draw_buf_goto_xy(l->draw_buf, (uint32_t)(c->x1 - l->buf_area.x1), (uint32_t)(y - l->buf_area.y1));
}

static void enlarge(const lv_layer_t *l, const lv_draw_buf_t *src, const lv_area_t *a, const lv_area_t *c)
{
	static struct from G_AT[8192];
	const int w = lv_area_get_width(a);
	const int h = lv_area_get_height(a);
	const int n = LV_MIN(lv_area_get_width(c), (int32_t)(sizeof(G_AT) / sizeof(G_AT[0])));
	const bool whole = w % src->header.w == 0 && h % src->header.h == 0;
	int32_t before = -1;

	for (int i = 0; i < n; i++)
		G_AT[i] = from_px(c->x1 - a->x1 + i, w, src->header.w, whole);
	for (int32_t y = c->y1; y <= c->y2; y++) {
		uint32_t *out = out_row(l, c, y);
		const struct from fy = from_px(y - a->y1, h, src->header.h, whole);

		if (whole && fy.at == before) {		/* the same points as the row above */
			memcpy(out, out_row(l, c, y - 1), (size_t)n * sizeof(uint32_t));
			continue;
		}
		before = fy.at;
		for (int i = 0; i < n; i++) {
			const int32_t sx = G_AT[i].at;
			const uint32_t fx = G_AT[i].f;
			uint32_t v = image_px(src, sx, fy.at);

			if (fx != 0)
				v = mix(v, image_px(src, sx + 1, fy.at), fx);
			if (fy.f != 0) {
				uint32_t v2 = image_px(src, sx, fy.at + 1);

				if (fx != 0)
					v2 = mix(v2, image_px(src, sx + 1, fy.at + 1), fx);
				v = mix(v, v2, fy.f);
			}
			out[i] = v;
		}
	}
}

static void image(lv_draw_unit_t *u, const lv_draw_image_dsc_t *d, const lv_area_t *a)
{
	const lv_draw_buf_t *src = d->src;
	const lv_layer_t *l = u->target_layer;
	const struct ui_hidpi_pic *p;
	lv_area_t c;

	if (d->opa <= LV_OPA_MIN || lv_image_src_get_type(d->src) != LV_IMAGE_SRC_VARIABLE ||
			!lv_area_intersect(&c, a, u->clip_area) ||
			(src->header.cf != LV_COLOR_FORMAT_RGB565 && src->header.cf != LV_COLOR_FORMAT_ARGB8888 &&
			src->header.cf != LV_COLOR_FORMAT_XRGB8888))
		return;
	p = pic_of(src->data);
	// A pixel more or less than the picture (the canvas starts between pixels) is no matter
	if (p == NULL || p->buf == NULL || abs(p->w - lv_area_get_width(a)) > 1 || abs(p->h - lv_area_get_height(a)) > 1) {
		enlarge(l, src, a, &c);
		return;
	}
	for (int32_t y = c.y1; y <= c.y2; y++) {
		uint32_t *out = out_row(l, &c, y);
		const uint32_t *in = p->px + (size_t)LV_MIN(y - a->y1, p->h - 1) * (size_t)p->w;
		const int32_t n = LV_MIN(c.x2 - a->x1 + 1, p->w) - (c.x1 - a->x1);

		if (n > 0)
			memcpy(out, in + (c.x1 - a->x1), (size_t)n * sizeof(uint32_t));
		if (c.x2 - a->x1 >= p->w)
			out[c.x2 - c.x1] = in[p->w - 1];
	}
}

//
// One task, enlarged
//

static void draw_task(const struct surface *s, lv_draw_unit_t *u, const lv_draw_task_t *t)
{
	lv_area_t a = to_px(s, &t->area);

	switch (t->type) {
	case LV_DRAW_TASK_TYPE_FILL: {
		lv_draw_fill_dsc_t d = *(const lv_draw_fill_dsc_t *)t->draw_dsc;

		// A line one point thick is as thick everywhere, not now one pixel and then two
		if (t->area.x1 == t->area.x2)
			a.x2 = a.x1 + size_px(s, 1) - 1;
		if (t->area.y1 == t->area.y2)
			a.y2 = a.y1 + size_px(s, 1) - 1;
		d.radius = size_px(s, d.radius);
		lv_draw_sw_fill(u, &d, &a);
		break;
	}
	case LV_DRAW_TASK_TYPE_BORDER: {
		lv_draw_border_dsc_t d = *(const lv_draw_border_dsc_t *)t->draw_dsc;

		d.radius = size_px(s, d.radius);
		d.width = size_px(s, d.width);
		lv_draw_sw_border(u, &d, &a);
		break;
	}
	case LV_DRAW_TASK_TYPE_BOX_SHADOW: {
		lv_draw_box_shadow_dsc_t d = *(const lv_draw_box_shadow_dsc_t *)t->draw_dsc;

		d.radius = size_px(s, d.radius);
		d.width = size_px(s, d.width);
		d.spread = edge(d.spread, s->k);
		d.ofs_x = edge(d.ofs_x, s->k);
		d.ofs_y = edge(d.ofs_y, s->k);
		lv_draw_sw_box_shadow(u, &d, &a);
		break;
	}
	case LV_DRAW_TASK_TYPE_LABEL:
		label(s, u, t);
		break;
	case LV_DRAW_TASK_TYPE_IMAGE:
		image(u, t->draw_dsc, &a);
		break;
	case LV_DRAW_TASK_TYPE_ARC: {
		lv_draw_arc_dsc_t d = *(const lv_draw_arc_dsc_t *)t->draw_dsc;

		d.center.x = edge(d.center.x, s->kx);
		d.center.y = edge(d.center.y, s->ky);
		d.radius = (uint16_t)size_px(s, d.radius);
		d.width = size_px(s, d.width);
		lv_draw_sw_arc(u, &d, &a);
		break;
	}
	case LV_DRAW_TASK_TYPE_LINE: {
		lv_draw_line_dsc_t d = *(const lv_draw_line_dsc_t *)t->draw_dsc;

		d.p1.x = (lv_value_precise_t)((d.p1.x + 0.5) * s->kx);
		d.p1.y = (lv_value_precise_t)((d.p1.y + 0.5) * s->ky);
		d.p2.x = (lv_value_precise_t)((d.p2.x + 0.5) * s->kx);
		d.p2.y = (lv_value_precise_t)((d.p2.y + 0.5) * s->ky);
		d.width = size_px(s, d.width);
		d.dash_width = size_px(s, d.dash_width);
		d.dash_gap = size_px(s, d.dash_gap);
		lv_draw_sw_line(u, &d);
		break;
	}
	case LV_DRAW_TASK_TYPE_TRIANGLE: {
		lv_draw_triangle_dsc_t d = *(const lv_draw_triangle_dsc_t *)t->draw_dsc;

		for (int i = 0; i < 3; i++) {
			d.p[i].x = (lv_value_precise_t)(d.p[i].x * s->kx);
			d.p[i].y = (lv_value_precise_t)(d.p[i].y * s->ky);
		}
		lv_draw_sw_triangle(u, &d);
		break;
	}
	case LV_DRAW_TASK_TYPE_LAYER: {
		lv_draw_image_dsc_t d = *(const lv_draw_image_dsc_t *)t->draw_dsc;

		d.pivot.x = edge(d.pivot.x, s->kx);
		d.pivot.y = edge(d.pivot.y, s->ky);
		d.image_area = to_px(s, &d.image_area);
		d.clip_radius = size_px(s, d.clip_radius);
		lv_draw_sw_layer(u, &d, &a);
		break;
	}
	case LV_DRAW_TASK_TYPE_MASK_RECTANGLE: {
		lv_draw_mask_rect_dsc_t d = *(const lv_draw_mask_rect_dsc_t *)t->draw_dsc;

		d.area = to_px(s, &d.area);
		d.radius = size_px(s, d.radius);
		lv_draw_sw_mask_rect(u, &d, &a);
		break;
	}
	default:
		break;
	}
}

//
// In place of the software renderer's dispatch: takes the next task of a layer. Layers of
// a display drawn here only; canvases and screenshots go on to the renderer's own
//

static const struct surface *surface_for(const lv_layer_t *layer, const lv_layer_t **root)
{
	while (layer->parent != NULL)
		layer = layer->parent;
	*root = layer;
	for (int i = 0; layer->draw_buf != NULL && i < C_SURFACES; i++) {
		if (G.surf[i].disp != NULL && G.surf[i].disp->buf_act == layer->draw_buf)
			return &G.surf[i];
	}
	return NULL;
}

// A layer in between (something drawn half transparent): LVGL frees its buffer and counts
// it as this does
static bool layer_buf(const struct surface *s, lv_layer_t *layer)
{
	const lv_area_t a = to_px(s, &layer->buf_area);
	uint32_t bytes;

	if (layer->draw_buf != NULL)
		return true;
	layer->draw_buf = lv_draw_buf_create((uint32_t)lv_area_get_width(&a), (uint32_t)lv_area_get_height(&a),
		layer->color_format, 0);
	if (layer->draw_buf == NULL)
		return false;
	bytes = (uint32_t)lv_area_get_height(&layer->buf_area) * layer->draw_buf->header.stride;
	LV_GLOBAL_DEFAULT()->draw_info.used_memory_for_layers_kb += bytes < 1024 ? 1 : bytes >> 10;
	if (lv_color_format_has_alpha(layer->color_format))
		lv_draw_buf_clear(layer->draw_buf, NULL);
	return true;
}

static int32_t dispatch(lv_draw_unit_t *unit, lv_layer_t *layer)
{
	const lv_layer_t *root;
	const struct surface *s = surface_for(layer, &root);
	lv_draw_sw_unit_t u = *(lv_draw_sw_unit_t *)unit;
	lv_layer_t target;
	lv_draw_task_t *t;
	lv_area_t clip;

	if (s == NULL)
		return G.sw_dispatch(unit, layer);
	t = lv_draw_get_next_available_task(layer, NULL, C_UNIT_SW);
	if (t == NULL || (layer != root && !layer_buf(s, layer)))
		return LV_DRAW_UNIT_IDLE;
	memset(&target, 0, sizeof(target));
	target.draw_buf = layer == root ? s->buf : layer->draw_buf;
	target.color_format = (lv_color_format_t)target.draw_buf->header.cf;
	target.buf_area = to_px(s, &layer->buf_area);
	clip = to_px(s, &t->clip_area);
	if (lv_area_intersect(&clip, &clip, &target.buf_area)) {
		target._clip_area = clip;
		target.phy_clip_area = clip;
		u.base_unit.target_layer = &target;
		u.base_unit.clip_area = &clip;
		u.task_act = t;
		draw_task(s, &u.base_unit, t);
	}
	t->state = LV_DRAW_TASK_STATE_READY;
	lv_draw_dispatch_request();
	return 1;
}

static bool install(void)
{
	lv_draw_unit_t *u = LV_GLOBAL_DEFAULT()->draw_info.unit_head;

	if (G.sw_dispatch != NULL)
		return true;
	if (u == NULL || u->next != NULL)	/* the software renderer alone */
		return false;
	G.sw_dispatch = u->dispatch_cb;
	u->dispatch_cb = dispatch;
	return true;
}

//
// To the window
//

static void present(const struct surface *s)
{
	int lw;
	int lh;
	int ow;
	int oh;
	SDL_Rect dst;

	// A pixel of the buffer on a pixel of the window: without SDL's scaling to the
	// display's points, which stays set for the pointer
	SDL_RenderGetLogicalSize(s->r, &lw, &lh);
	SDL_RenderSetLogicalSize(s->r, 0, 0);
	if (SDL_GetRendererOutputSize(s->r, &ow, &oh) != 0) {
		ow = s->pw;
		oh = s->ph;
	}
	dst.x = (ow - s->pw) / 2;
	dst.y = (oh - s->ph) / 2;
	dst.w = s->pw;
	dst.h = s->ph;
	SDL_RenderClear(s->r);
	SDL_RenderCopy(s->r, s->tex, NULL, &dst);
	SDL_RenderPresent(s->r);
	SDL_RenderSetLogicalSize(s->r, lw, lh);
}

static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
	struct surface *s = surface_of(disp);
	lv_area_t a;
	SDL_Rect rc;

	(void)px;
	if (s != NULL) {
		const lv_area_t all = { 0, 0, s->pw - 1, s->ph - 1 };

		a = to_px(s, area);
		if (lv_area_intersect(&a, &a, &all)) {
			rc.x = a.x1;
			rc.y = a.y1;
			rc.w = lv_area_get_width(&a);
			rc.h = lv_area_get_height(&a);
			SDL_UpdateTexture(s->tex, &rc, lv_draw_buf_goto_xy(s->buf, (uint32_t)a.x1, (uint32_t)a.y1),
				(int)s->buf->header.stride);
		}
		if (lv_display_flush_is_last(disp))
			present(s);
	}
	lv_display_flush_ready(disp);
}

void ui_hidpi_present(lv_display_t *disp)
{
	const struct surface *s = surface_of(disp);

	if (s != NULL)
		present(s);
}

bool ui_hidpi_active(lv_display_t *disp)
{
	return surface_of(disp) != NULL;
}

void ui_hidpi_off(lv_display_t *disp)
{
	struct surface *s = surface_of(disp);

	if (s == NULL)
		return;
	lv_display_set_flush_cb(disp, s->flush);
	if (s->tex != NULL)
		SDL_DestroyTexture(s->tex);
	if (s->buf != NULL)
		lv_draw_buf_destroy(s->buf);
	memset(s, 0, sizeof(*s));
}

bool ui_hidpi_on(lv_display_t *disp, SDL_Renderer *r, int pw, int ph, double kx, double ky)
{
	struct surface *s = surface_of(disp);
	SDL_RendererInfo info;

	if (s != NULL && s->pw == pw && s->ph == ph) {
		s->kx = kx;
		s->ky = ky;
		s->k = LV_MIN(kx, ky);
		return true;
	}
	ui_hidpi_off(disp);
	if (!install() || lv_display_get_color_format(disp) != LV_COLOR_FORMAT_XRGB8888)
		return false;
	if (SDL_GetRendererInfo(r, &info) == 0 && ((info.max_texture_width > 0 && pw > info.max_texture_width) ||
			(info.max_texture_height > 0 && ph > info.max_texture_height)))
		return false;
	s = NULL;
	for (int i = 0; i < C_SURFACES && s == NULL; i++) {
		if (G.surf[i].disp == NULL)
			s = &G.surf[i];
	}
	if (s == NULL)
		return false;
	s->buf = lv_draw_buf_create((uint32_t)pw, (uint32_t)ph, LV_COLOR_FORMAT_XRGB8888, 0);
	s->tex = s->buf != NULL ? SDL_CreateTexture(r, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STATIC, pw, ph) : NULL;
	if (s->tex == NULL) {
		if (s->buf != NULL)
			lv_draw_buf_destroy(s->buf);
		memset(s, 0, sizeof(*s));
		return false;
	}
	SDL_SetTextureScaleMode(s->tex, SDL_ScaleModeNearest);
	lv_draw_buf_clear(s->buf, NULL);
	s->disp = disp;
	s->r = r;
	s->pw = pw;
	s->ph = ph;
	s->kx = kx;
	s->ky = ky;
	s->k = LV_MIN(kx, ky);
	s->flush = disp->flush_cb;
	lv_display_set_flush_cb(disp, flush);
	return true;
}

//
// A canvas's own picture in pixels
//

void ui_hidpi_pic_free(struct ui_hidpi_pic *p)
{
	for (int i = 0; i < C_PICS; i++) {
		if (G.pic[i] == p)
			G.pic[i] = NULL;
	}
	if (p->buf != NULL)
		lv_draw_buf_destroy(p->buf);
	memset(p, 0, sizeof(*p));
}

bool ui_hidpi_pic(struct ui_hidpi_pic *p, lv_obj_t *canvas, bool *fresh)
{
	const struct surface *s = surface_of(lv_obj_get_display(canvas));
	const lv_draw_buf_t *own = lv_canvas_get_draw_buf(canvas);
	int w;
	int h;
	int slot = -1;

	*fresh = false;
	if (s == NULL || own == NULL) {
		ui_hidpi_pic_free(p);
		return false;
	}
	w = edge(own->header.w, s->kx);
	h = edge(own->header.h, s->ky);
	if (p->buf != NULL && p->w == w && p->h == h && p->of == own->data && fabs(p->k - s->k) < 1e-6)
		return true;
	ui_hidpi_pic_free(p);
	for (int i = 0; i < C_PICS && slot < 0; i++) {
		if (G.pic[i] == NULL)
			slot = i;
	}
	if (slot < 0)
		return false;
	p->buf = lv_draw_buf_create((uint32_t)w, (uint32_t)h, LV_COLOR_FORMAT_XRGB8888, (uint32_t)w * 4);
	if (p->buf == NULL)
		return false;
	memset(p->buf->data, 0, (size_t)w * (size_t)h * 4);
	p->px = (uint32_t *)(void *)p->buf->data;
	p->w = w;
	p->h = h;
	p->k = s->k;
	p->of = own->data;
	G.pic[slot] = p;
	*fresh = true;
	return true;
}

void ui_hidpi_pic_layer(const struct ui_hidpi_pic *p, lv_layer_t *layer)
{
	const lv_area_t a = { 0, 0, p->w - 1, p->h - 1 };

	memset(layer, 0, sizeof(*layer));
	layer->draw_buf = p->buf;
	layer->color_format = LV_COLOR_FORMAT_XRGB8888;
	layer->buf_area = a;
	layer->_clip_area = a;
	layer->phy_clip_area = a;
}

//
// An enlarged font for LVGL's own renderer, for the pictures above
//

static bool font_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *g, uint32_t cp, uint32_t next)
{
	const struct ui_hidpi_font *f = font->dsc;
	bool mono;
	const double size = font_size(f->base, &mono) * f->k;
	int gl;
	int gl2 = 0;
	const int fc = find_face(cp, mono, &gl);
	const struct glyph *b;

	if (fc < 0)
		return false;
	if (next != 0 && find_face(next, mono, &gl2) != fc)
		next = 0;
	b = glyph_get(fc, gl, size, 0);
	if (b == NULL)
		return false;
	g->adv_w = (uint16_t)lround(advance(fc, gl, cp, next, size));
	g->box_w = (uint16_t)b->w;
	g->box_h = (uint16_t)b->h;
	g->ofs_x = (int16_t)b->x;
	g->ofs_y = (int16_t)(-b->y - b->h);
	g->format = LV_FONT_GLYPH_FORMAT_A8;
	g->is_placeholder = false;
	g->gid.index = cp;
	g->entry = NULL;
	return true;
}

static const void *font_bitmap(lv_font_glyph_dsc_t *g, lv_draw_buf_t *buf)
{
	const struct ui_hidpi_font *f = g->resolved_font->dsc;
	bool mono;
	const double size = font_size(f->base, &mono) * f->k;
	int gl;
	const int fc = find_face(g->gid.index, mono, &gl);
	const struct glyph *b = fc >= 0 ? glyph_get(fc, gl, size, 0) : NULL;

	if (b == NULL || b->a == NULL)
		return NULL;
	for (int y = 0; y < b->h; y++)
		memcpy(buf->data + (size_t)y * buf->header.stride, b->a + (size_t)y * (size_t)b->w, (size_t)b->w);
	return buf;
}

void ui_hidpi_font(struct ui_hidpi_font *f, const lv_font_t *base, double k)
{
	memset(f, 0, sizeof(*f));
	f->base = base;
	f->k = k;
	f->font.get_glyph_dsc = font_dsc;
	f->font.get_glyph_bitmap = font_bitmap;
	f->font.line_height = edge(base->line_height, k);
	f->font.base_line = edge(base->base_line, k);
	f->font.underline_position = (int8_t)edge(base->underline_position, k);
	f->font.underline_thickness = (int8_t)LV_MAX(edge(base->underline_thickness, k), 1);
	f->font.dsc = f;
}
