/* The one-screen layout for a 640x480 display, after FullDex's (github.com/mamesj/fulldex,
 * GPL-3.0): what each of the two DS screens shows decides what this one screen shows.
 *
 * A DS screen is 256x192, 4:3 like this display, which fits one exactly at 2.5x. So:
 *   FIELD   the top screen fills the display.
 *   TOUCH   the touch screen fills it (bag, party, Pokegear, naming: menus played there).
 *   BATTLE  the battle fills it, and when it asks for a command, a move or yes / no, those
 *           buttons are cut from the touch screen into a panel over its message strip, the
 *           battle and both HP boxes still in sight. The game's own cursor works as ever.
 *
 * Which screen matters is read from the pixels only, as FullDex does for HeartGold and
 * SoulSilver (this layer cannot watch the game's code the way FullDex does on melonDS):
 *   - the battle panels by the colours of their buttons (FullDex's gen4BattleInput probes);
 *   - otherwise, focus follows the screen that answers the buttons: after a press, if only
 *     the touch screen changes, it is the one being played; if only the top screen, that one.
 *   - and the touch screen the overworld leaves up (learnt while walking) means the top screen.
 * Plain C, no SDL here: it is unit tested on a computer against frames dumped on the device.
 */
#pragma once
#include <stdint.h>
#include <string.h>

enum { DS_W = 256, DS_H = 192 };

typedef struct { int x, y, w, h; } LRect;          /* in DS pixels of one screen */

enum Focus { FOCUS_TOP = 0, FOCUS_BOTTOM = 1 };
enum Panel { PANEL_NONE = 0, PANEL_COMMANDS, PANEL_MOVES, PANEL_YESNO };

/* ---- colours (frames are XRGB8888: 0x00RRGGBB) --------------------------------------- */
static inline void lay_rgb(const uint32_t *px, int x, int y, int *r, int *g, int *b)
{
	const uint32_t c = px[y * DS_W + x];
	*r = (c >> 16) & 0xFF; *g = (c >> 8) & 0xFF; *b = c & 0xFF;
}
/* FullDex's HeartGold / SoulSilver battle colours (main.cpp, gen4BattleInput) */
static inline int lay_blue(const uint32_t *p, int x, int y) { int r, g, b; lay_rgb(p, x, y, &r, &g, &b); return b > 150 && r < 110 && g > 90 && g < 200 && b > r + 60; }
static inline int lay_red(const uint32_t *p, int x, int y) { int r, g, b; lay_rgb(p, x, y, &r, &g, &b); return r > 180 && g < 120 && b < 120; }
static inline int lay_orange(const uint32_t *p, int x, int y) { int r, g, b; lay_rgb(p, x, y, &r, &g, &b); return r > 180 && g > 110 && g < 200 && b < 110; }
static inline int lay_lit(const uint32_t *p, int x, int y) { int r, g, b; lay_rgb(p, x, y, &r, &g, &b); return r > 160 && g > 160 && b > 160; }
static inline int lay_edge(const uint32_t *p, int x, int y)
{
	int r, g, b, hi, lo;
	lay_rgb(p, x, y, &r, &g, &b);
	hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
	lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
	return hi - lo < 16 && r < 200;
}

/* A screen that is one colour (or nearly): nothing on it to show. */
static inline int lay_blank(const uint32_t *p)
{
	const uint32_t c0 = p[96 * DS_W + 128] & 0xFFFFFF;
	int x, y, odd = 0;
	for (y = 4; y < DS_H; y += 8)
		for (x = 4; x < DS_W; x += 8)
			odd += (p[y * DS_W + x] & 0xFFFFFF) != c0;
	return odd < 8;
}

/* Which battle panel the touch screen shows, if any (HeartGold / SoulSilver). */
static inline enum Panel lay_battle_panel(const uint32_t *b)
{
	const int cmd = lay_red(b, 128, 60) && lay_orange(b, 40, 160) && lay_blue(b, 128, 166);
	const int moves = !cmd && lay_blue(b, 40, 166) && lay_blue(b, 128, 166) && lay_blue(b, 216, 166);
	const int yes = lay_red(b, 128, 50) || lay_red(b, 128, 64), no = lay_blue(b, 128, 124) || lay_blue(b, 128, 136);
	/* FullDex's "fitted": the two buttons' grey outlines where HeartGold draws them (x 8-247,
	 * y 40-95 and 112-167), the touch screen's background just outside. Red and blue alone were
	 * fooled by the title screen (Ho-Oh, red, over a blue sky). */
	const int fitted = lay_edge(b, 8, 64) && lay_edge(b, 247, 64) && lay_edge(b, 128, 40) && lay_edge(b, 128, 167) &&
	                   !lay_edge(b, 4, 64) && !lay_edge(b, 128, 37);
	const int yesno = fitted && !lay_blue(b, 128, 166) && !lay_orange(b, 40, 160) &&
	                  ((yes && no) || (yes && lay_lit(b, 128, 124) && lay_edge(b, 128, 112)) ||
	                   (no && lay_lit(b, 128, 50) && lay_edge(b, 128, 40)));
	return cmd ? PANEL_COMMANDS : moves ? PANEL_MOVES : yesno ? PANEL_YESNO : PANEL_NONE;
}

/* ---- the panel's pieces ----------------------------------------------------------------
 * Source rectangles on the touch screen (FullDex's measurements for HeartGold / SoulSilver)
 * and where they go, in DS pixels of the top screen, inside the band of its message strip
 * (y 144-191; the player's HP box ends at y 139). Each is cut along the button exactly (FullDex's
 * cuts), so nothing of the touch screen's background comes with it; the button the game's
 * cursor is on is outlined instead (lay_cursor).
 */
typedef struct { LRect src; float dx, dy, scale; LRect button; } Piece;
typedef struct { int n; Piece p[8]; float bx, by, bw, bh; } PanelLayout;

static inline void lay_place_rows(PanelLayout *L, const LRect *row1, int n1, const LRect *row2, int n2,
                                  const LRect *btn1, const LRect *btn2)
{
	/* Two rows, each centred, one scale for all, as large as fits the band. */
	const float bandY = 141, bandH = 51, gap = 3, pad = 2;
	float w1 = gap * (n1 - 1), w2 = gap * (n2 - 1), h1 = 0, h2 = 0, s, y;
	int i;
	for (i = 0; i < n1; i++) { w1 += row1[i].w; if (row1[i].h > h1) h1 = row1[i].h; }
	for (i = 0; i < n2; i++) { w2 += row2[i].w; if (row2[i].h > h2) h2 = row2[i].h; }
	s = (bandH - 2 * pad - gap) / (h1 + h2);
	{
		const float wmax = (w1 > w2 ? w1 : w2);
		if ((DS_W - 2 * pad) / wmax < s) s = (DS_W - 2 * pad) / wmax;
	}
	y = bandY + pad + ((bandH - 2 * pad) - (h1 + h2) * s - gap) / 2;
	L->n = 0;
	{
		float x = (DS_W - (w1 - gap * (n1 - 1)) * s - gap * (n1 - 1)) / 2;
		for (i = 0; i < n1; i++) {
			L->p[L->n++] = (Piece){ row1[i], x, y, s, btn1[i] };
			x += row1[i].w * s + gap;
		}
	}
	y += h1 * s + gap;
	{
		float x = (DS_W - (w2 - gap * (n2 - 1)) * s - gap * (n2 - 1)) / 2;
		for (i = 0; i < n2; i++) {
			L->p[L->n++] = (Piece){ row2[i], x, y, s, btn2[i] };
			x += row2[i].w * s + gap;
		}
	}
	L->bx = 0; L->by = bandY; L->bw = DS_W; L->bh = bandH;
}

static inline int lay_panel_layout(enum Panel panel, PanelLayout *L, int textEnd)
{
	memset(L, 0, sizeof *L);
	if (panel == PANEL_COMMANDS) {
		/* FIGHT (its label strip) above BAG, RUN and POKEMON, as on the touch screen */
		static const LRect r1[1] = { { 30, 60, 196, 34 } };
		static const LRect r2[3] = { { 6, 152, 66, 34 }, { 94, 158, 68, 34 }, { 182, 151, 68, 34 } };
		/* the whole buttons, round which the game draws its cursor: FIGHT, then BAG, RUN, POKEMON */
		static const LRect b1[1] = { { 30, 40, 196, 90 } };
		static const LRect b2[3] = { { 6, 152, 66, 34 }, { 94, 158, 68, 34 }, { 182, 151, 68, 34 } };
		lay_place_rows(L, r1, 1, r2, 3, b1, b2);
		return 1;
	}
	if (panel == PANEL_MOVES) {
		/* the four moves two by two: name, type and PP (rows 9-46 of each button); B cancels */
		static const LRect r1[2] = { { 1, 34, 126, 38 }, { 129, 34, 126, 38 } };
		static const LRect r2[2] = { { 1, 98, 126, 38 }, { 129, 98, 126, 38 } };
		static const LRect b1[2] = { { 1, 25, 126, 54 }, { 129, 25, 126, 54 } };
		static const LRect b2[2] = { { 1, 89, 126, 54 }, { 129, 89, 126, 54 } };
		lay_place_rows(L, r1, 2, r2, 2, b1, b2);
		return 1;
	}
	if (panel == PANEL_YESNO) {
		/* the two answers one above the other, at the band's right end, right of where the
		 * question's text ends (textEnd, read off the top screen: lay_text_end) */
		const float bandY = 141, bandH = 51, gap = 2, pad = 2;
		const LRect yes = { 8, 40, 240, 56 }, no = { 8, 112, 240, 56 };
		const float room = DS_W - 4 - (textEnd + 6);
		float s = (bandH - 2 * pad - gap) / (2 * 56.0f);
		if (240 * s > room) s = room / 240;
		if (s < 0.2f) s = 0.2f;
		{
			const float h = 56 * s, x = DS_W - 240 * s - 4, y0 = bandY + (bandH - 2 * h - gap) / 2;
			L->n = 2;
			L->p[0] = (Piece){ yes, x, y0, s, yes };
			L->p[1] = (Piece){ no, x, y0 + h + gap, s, no };
			L->bx = x - 3; L->by = bandY; L->bw = DS_W - (x - 3); L->bh = bandH;
		}
		return 1;
	}
	return 0;
}

/* The last column of the message box's text on the top screen (dark letters in rows 150-186,
 * from x 166 on, where FullDex finds HeartGold's questions end), or 166. */
static inline int lay_text_end(const uint32_t *top)
{
	int x, y, end = 166;
	for (y = 150; y < 187; y++)
		for (x = 250; x > end; x--) {
			int r, g, b;
			lay_rgb(top, x, y, &r, &g, &b);
			if (r + g + b < 3 * 110) { end = x; break; }
		}
	return end;
}

/* ---- focus -----------------------------------------------------------------------------
 * A coarse signature of a screen (a 32x24 grid of its pixels), and how much of it changed.
 */
enum { SIG_W = 32, SIG_H = 24, SIG_N = SIG_W * SIG_H };
static inline void lay_signature(const uint32_t *p, uint32_t sig[SIG_N])
{
	int x, y;
	for (y = 0; y < SIG_H; y++)
		for (x = 0; x < SIG_W; x++)
			sig[y * SIG_W + x] = p[(y * 8 + 4) * DS_W + x * 8 + 4] & 0xF8F8F8;
}
static inline int lay_changed(const uint32_t a[SIG_N], const uint32_t b[SIG_N])
{
	int i, n = 0;
	for (i = 0; i < SIG_N; i++) n += a[i] != b[i];
	return n;   /* of SIG_N = 768 */
}
/* The same over the touch screen's left 160 pixels only. In HeartGold's overworld the touch
 * screen is its menu (left) beside a context button and the registered item (right). The
 * button changes as the player turns to face things ("TALK", "CHECK"), which is no sign of the
 * touch screen being played; the menu changing is. */
enum { MENU_COLS = 20 };
static inline int lay_changed_menu(const uint32_t a[SIG_N], const uint32_t b[SIG_N])
{
	int x, y, n = 0;
	for (y = 0; y < SIG_H; y++)
		for (x = 0; x < MENU_COLS; x++) n += a[y * SIG_W + x] != b[y * SIG_W + x];
	return n;
}

typedef struct {
	enum Focus focus;
	enum Panel panel;
	int manual;                       /* L2: show the other screen until focus changes by itself */
	uint32_t sig[2][SIG_N];           /* last frame's */
	uint32_t at_press[2][SIG_N];      /* at the last button press */
	uint32_t idle[SIG_N];             /* the touch screen the overworld leaves up */
	int have_idle, have_sig;
	uint32_t press_ms, top_still_since, bottom_still_since;
	int watching;                     /* a press is being watched for an answer */
	int press_menu;                   /* that press was the menu button (X in HeartGold) */
	int panel_frames;                 /* frames the current panel has been seen (debounce) */
	uint32_t battle_ms;               /* last time a battle's commands or moves were shown */
	int sel, sel_cand, sel_frames;    /* the outlined button: changes once read alike on 2 frames */
	enum Panel sel_panel;
	int in_battle;
	enum Panel seen;
} LayState;

/* After a press, how long to wait for a screen to answer, and how much change counts:
 * MOVED cells of the top screen (walking, a text box), MENU_MOVED of the touch screen's menu
 * (a list or a highlight coming up), TOP_CALM at most of the top meanwhile (water and flowers
 * keep moving on it). */
enum { ANSWER_MS = 450, MOVED = 24, MENU_MOVED = 6, TOP_CALM = 8, STILL = 3 };

static inline void lay_init(LayState *s) { memset(s, 0, sizeof *s); }

/* A button was pressed (not L2, which lay_manual handles); menu: it was the game's menu
 * button (X). */
static inline void lay_press(LayState *s, uint32_t now, int menu)
{
	if (!s->have_sig) return;
	memcpy(s->at_press, s->sig, sizeof s->at_press);
	s->press_ms = now;
	s->watching = 1;
	s->press_menu = menu;
}

static inline void lay_manual(LayState *s) { s->manual = !s->manual; }

/* One frame: both screens' pixels. Updates focus and panel. */
static inline void lay_frame(LayState *s, const uint32_t *top, const uint32_t *bottom, uint32_t now)
{
	uint32_t sig[2][SIG_N];
	enum Focus before = s->focus;
	enum Panel p;
	int dt, db;

	lay_signature(top, sig[0]);
	lay_signature(bottom, sig[1]);
	dt = s->have_sig ? lay_changed(sig[0], s->sig[0]) : SIG_N;
	db = s->have_sig ? lay_changed_menu(sig[1], s->sig[1]) : SIG_N;
	if (dt > STILL) s->top_still_since = now;
	if (db > STILL) s->bottom_still_since = now;
	memcpy(s->sig, sig, sizeof sig);
	s->have_sig = 1;

	/* Battle panels: seen on 3 frames in a row before shown (a panel sliding in passes
	 * through colours that are not it), dropped at once. */
	p = lay_battle_panel(bottom);
	if (p == s->seen) { if (s->panel_frames < 1000) s->panel_frames++; }
	else { s->seen = p; s->panel_frames = 1; }
	/* A panel shows once seen on 3 frames in a row, and goes once none has been seen on 6:
	 * the game's cursor pulsing, or a frame drawn mid-change, never makes it flicker or slide
	 * in again. */
	if (p != PANEL_NONE && s->panel_frames >= 3) s->panel = p;
	else if (p == PANEL_NONE && s->panel_frames >= 6) s->panel = PANEL_NONE;
	/* Yes / no only in a battle: its commands or moves shown in the last 3 minutes. */
	if (s->panel == PANEL_COMMANDS || s->panel == PANEL_MOVES) { s->battle_ms = now; s->in_battle = 1; }
	if (s->in_battle && now - s->battle_ms > 180000) s->in_battle = 0;
	if (s->panel == PANEL_YESNO && !s->in_battle) s->panel = PANEL_NONE;
	if (s->panel != PANEL_NONE) {
		s->focus = FOCUS_TOP;
		s->watching = 0;
		goto done;
	}

	/* Nothing on the touch screen: the top screen. */
	if (lay_blank(bottom)) {
		s->focus = FOCUS_TOP;
		goto done;
	}

	/* Answer to a press: the screen that changed, if only one did. */
	if (s->watching) {
		const int at = lay_changed(sig[0], s->at_press[0]);
		const int am = lay_changed_menu(sig[1], s->at_press[1]), ab = lay_changed(sig[1], s->at_press[1]);
		if (s->press_menu && s->focus == FOCUS_TOP && am >= 2 && at <= TOP_CALM) { s->focus = FOCUS_BOTTOM; s->watching = 0; }
		else if ((am >= MENU_MOVED || ab >= MOVED) && at <= TOP_CALM && am > 0) { s->focus = FOCUS_BOTTOM; s->watching = 0; }
		else if (at >= MOVED && am < MENU_MOVED) { s->focus = FOCUS_TOP; s->watching = 0; }
		else if (now - s->press_ms > ANSWER_MS) s->watching = 0;
	}

	/* Walking about (the top screen moving, the touch screen still for a second): learn the
	 * touch screen the overworld leaves up. Back on it, the top screen is the one to show. */
	if (s->focus == FOCUS_TOP && now - s->bottom_still_since > 1000 && now - s->top_still_since < 200) {
		memcpy(s->idle, sig[1], sizeof s->idle);
		s->have_idle = 1;
	}
	if (s->focus == FOCUS_BOTTOM && s->have_idle && lay_changed_menu(sig[1], s->idle) <= 1)
		s->focus = FOCUS_TOP;
done:
	if (s->focus != before) s->manual = 0;
}

/* The screen to show full size (after L2). */
static inline enum Focus lay_shown(const LayState *s)
{
	return s->manual ? (enum Focus) !s->focus : s->focus;
}

/* The button the game's cursor is on: it draws thick red corners on the chosen button's own
 * corners, in pure red (248, 0, 0; measured on the device), unlike the FIGHT button's softer red
 * (232, 56, 56). The button with the most pure red within 4 pixels of its edge has it; -1 if
 * none (the cursor shows after the first d-pad press). The party's balls (rows 7-11) are
 * above every button and never counted. */
static inline int lay_cursor_red(const uint32_t *p, int x, int y)
{
	int r, g, b;
	lay_rgb(p, x, y, &r, &g, &b);
	return r > 200 && g < 24 && b < 24;
}
/* Distance from a point to a rectangle (0 inside). */
static inline int lay_dist(LRect r, int x, int y)
{
	const int dx = x < r.x ? r.x - x : x >= r.x + r.w ? x - (r.x + r.w - 1) : 0;
	const int dy = y < r.y ? r.y - y : y >= r.y + r.h ? y - (r.y + r.h - 1) : 0;
	return dx > dy ? dx : dy;
}
static inline int lay_cursor(const uint32_t *b, const PanelLayout *L)
{
	/* Each pure red pixel counts once, for the button it is nearest (within 4 pixels): two
	 * moves are only 3 pixels apart, and the corners of one, pulsing, were counted for both. */
	int count[8] = { 0 }, i, x, y, best = -1, bestn = 7;
	for (y = 20; y < DS_H; y++)
		for (x = 0; x < DS_W; x++) {
			int near = -1, nd = 5;
			if (!lay_cursor_red(b, x, y)) continue;
			for (i = 0; i < L->n; i++) {
				const int d = lay_dist(L->p[i].button, x, y);
				if (d < nd) { nd = d; near = i; }
			}
			if (near >= 0) count[near]++;
		}
	for (i = 0; i < L->n; i++)
		if (count[i] > bestn) { bestn = count[i]; best = i; }
	return best;
}

/* The button to outline: lay_cursor, steadied. A new reading replaces the shown one only once it
 * has been read on 2 frames in a row (the cursor's corners pulse); no reading for 8 frames in a
 * row drops the outline. */
static inline int lay_selected(LayState *s, const uint32_t *b, const PanelLayout *L)
{
	const int c = lay_cursor(b, L);
	if (s->sel_panel != s->panel) { s->sel_panel = s->panel; s->sel = -1; s->sel_cand = -2; s->sel_frames = 0; }
	if (c == s->sel_cand) s->sel_frames++;
	else { s->sel_cand = c; s->sel_frames = 1; }
	if (c >= 0 && s->sel_frames >= 2) s->sel = c;
	else if (c < 0 && s->sel_frames >= 8) s->sel = -1;
	return s->sel;
}
