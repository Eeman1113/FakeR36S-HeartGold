/* Unit tests for shim/layout.h: run on a computer, `make -C test`.
 * Frames: test/frames/NAME.raw are dumps from the device (XRGB8888, 256x192, pitch 1024).
 */
#include <stdio.h>
#include <stdlib.h>
#include "../shim/layout.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t *load(const char *path)
{
	FILE *f = fopen(path, "rb");
	uint32_t *p = calloc(DS_W * DS_H, 4);
	if (!f) { printf("missing %s\n", path); exit(2); }
	for (int y = 0; y < DS_H; y++) {
		unsigned char row[1024];
		if (fread(row, 1, 1024, f) != 1024) { printf("short %s\n", path); exit(2); }
		for (int x = 0; x < DS_W; x++)
			p[y * DS_W + x] = row[x * 4] | row[x * 4 + 1] << 8 | row[x * 4 + 2] << 16;   /* B,G,R,X */
	}
	fclose(f);
	return p;
}
static uint32_t *solid(uint32_t c) { uint32_t *p = malloc(DS_W * DS_H * 4); for (int i = 0; i < DS_W * DS_H; i++) p[i] = c; return p; }
static void fill(uint32_t *p, LRect r, uint32_t c) { for (int y = r.y; y < r.y + r.h; y++) for (int x = r.x; x < r.x + r.w; x++) p[y * DS_W + x] = c; }

/* the touch screens the battle probes read, drawn from FullDex's measurements */
static uint32_t *commands_screen(void)
{
	uint32_t *b = solid(0xF8F8F8);
	fill(b, (LRect){ 30, 40, 196, 90 }, 0xE83020);   /* FIGHT, red */
	fill(b, (LRect){ 6, 152, 66, 34 }, 0xE89030);    /* BAG, orange */
	fill(b, (LRect){ 94, 158, 68, 34 }, 0x3070E0);   /* RUN, blue */
	fill(b, (LRect){ 182, 151, 68, 34 }, 0x40B040);  /* POKEMON, green */
	return b;
}
static uint32_t *moves_screen(void)
{
	uint32_t *b = solid(0xF8F8F8);
	for (int i = 0; i < 4; i++) fill(b, (LRect){ i & 1 ? 129 : 1, i < 2 ? 25 : 89, 126, 54 }, 0xD0D0D0);
	fill(b, (LRect){ 0, 150, 256, 42 }, 0x3070E0);   /* CANCEL */
	return b;
}

static int overlap(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh)
{
	return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

int main(void)
{
	/* ---- every panel: pieces inside the band, never over each other, never above row 140
	 * (the player's HP box ends at 139; the Pokemon are above it) */
	for (int panel = PANEL_COMMANDS; panel <= PANEL_YESNO; panel++) {
		PanelLayout L;
		CHECK(lay_panel_layout(panel, &L, 166), "panel %d has no layout", panel);
		CHECK(L.by >= 140, "panel %d band starts at %.1f, over the HP box", panel, L.by);
		for (int i = 0; i < L.n; i++) {
			const Piece *a = &L.p[i];
			const float w = a->src.w * a->scale, h = a->src.h * a->scale;
			CHECK(a->dx >= 0 && a->dx + w <= DS_W + 0.01f, "panel %d piece %d leaves the screen sideways (%.1f..%.1f)", panel, i, a->dx, a->dx + w);
			CHECK(a->dy >= L.by - 0.01f && a->dy + h <= L.by + L.bh + 0.01f, "panel %d piece %d leaves the band (%.1f..%.1f of %.1f..%.1f)", panel, i, a->dy, a->dy + h, L.by, L.by + L.bh);
			CHECK(a->dy >= 140, "panel %d piece %d reaches row %.1f, over the HP box", panel, i, a->dy);
			CHECK(w >= 30 && h >= 12, "panel %d piece %d is too small to read (%.1f x %.1f)", panel, i, w, h);
			for (int j = i + 1; j < L.n; j++) {
				const Piece *b = &L.p[j];
				CHECK(!overlap(a->dx, a->dy, w, h, b->dx, b->dy, b->src.w * b->scale, b->src.h * b->scale),
				      "panel %d pieces %d and %d overlap", panel, i, j);
			}
			CHECK(a->src.x >= 0 && a->src.y >= 0 && a->src.x + a->src.w <= DS_W && a->src.y + a->src.h <= DS_H,
			      "panel %d piece %d cuts outside the touch screen", panel, i);
		}
	}

	/* ---- yes / no: never over the question's text, however far it reaches */
	for (int end = 120; end <= 200; end += 10) {
		PanelLayout L;
		lay_panel_layout(PANEL_YESNO, &L, end);
		for (int i = 0; i < L.n; i++)
			CHECK(L.p[i].dx > end + 2, "yes/no piece %d at %.1f covers text ending at %d", i, L.p[i].dx, end);
		CHECK(L.bx > end, "yes/no backing at %.1f covers text ending at %d", L.bx, end);
	}

	/* ---- the battle probes */
	CHECK(lay_battle_panel(commands_screen()) == PANEL_COMMANDS, "commands not recognised");
	CHECK(lay_battle_panel(moves_screen()) == PANEL_MOVES, "moves not recognised");
	CHECK(lay_battle_panel(solid(0xF8F8F8)) == PANEL_NONE, "a white screen taken for a panel");

	/* ---- the game's cursor: red corners round BAG */
	{
		uint32_t *b = commands_screen();
		PanelLayout L;
		lay_panel_layout(PANEL_COMMANDS, &L, 166);
		CHECK(lay_cursor(b, &L) == -1, "a cursor found where there is none");
		const LRect bag = { 6, 152, 66, 34 };
		for (int d = 0; d < 3; d++) {
			const int xs[2] = { bag.x - 2, bag.x + bag.w + 1 }, ys[2] = { bag.y - 2, bag.y + bag.h + 1 };
			for (int a = 0; a < 2; a++) for (int c = 0; c < 2; c++) {
				int x = xs[a] + (a ? -d : d), y = ys[c];
				if (x >= 0 && x < DS_W && y >= 0 && y < DS_H) b[y * DS_W + x] = 0xF80000;
				x = xs[a]; y = ys[c] + (c ? -d : d);
				if (x >= 0 && x < DS_W && y >= 0 && y < DS_H) b[y * DS_W + x] = 0xF80000;
			}
		}
		CHECK(lay_cursor(b, &L) == 1, "cursor on BAG read as %d", lay_cursor(b, &L));
	}

	/* ---- real frames from the device: the title screen is no battle, and shows the top */
	{
		uint32_t *top = load("frames/title_top.raw"), *bottom = load("frames/title_bottom.raw");
		LayState s; lay_init(&s);
		for (int f = 0; f < 10; f++) lay_frame(&s, top, bottom, 1000 + f * 16);
		CHECK(s.panel == PANEL_NONE, "title screen read as a battle panel");
		CHECK(lay_shown(&s) == FOCUS_TOP, "title screen shows the touch screen");
		lay_manual(&s);
		CHECK(lay_shown(&s) == FOCUS_BOTTOM, "L2 did not show the touch screen");
		lay_manual(&s);
	}

	/* ---- focus follows the screen that answers a press */
	{
		LayState s; lay_init(&s);
		uint32_t *top = solid(0x204060), *idle = solid(0x80A0C0), *menu;
		for (int i = 0; i < 12; i++) fill(idle, (LRect){ 8 + i * 20, 60 + (i % 3) * 30, 14, 14 }, 0x305070);  /* icons */
		menu = malloc(DS_W * DS_H * 4); memcpy(menu, idle, DS_W * DS_H * 4);
		fill(menu, (LRect){ 20, 20, 200, 150 }, 0xF0F0F0);
		uint32_t t = 0;
		/* walking: the top screen moving, the touch screen still for over a second */
		for (int f = 0; f < 120; f++, t += 16) { top[(f % 190) * DS_W + 10] ^= 0xFFFFFF; fill(top, (LRect){ (f * 2) % 200, 40, 40, 40 }, f & 1 ? 0x204060 : 0x406080); lay_frame(&s, top, idle, t); }
		CHECK(s.have_idle, "the overworld's touch screen was not learnt");
		CHECK(lay_shown(&s) == FOCUS_TOP, "walking shows the touch screen");
		/* X: the menu comes up on the touch screen, the top screen stays */
		lay_press(&s, t, 0);
		for (int f = 0; f < 10; f++, t += 16) lay_frame(&s, top, menu, t);
		CHECK(lay_shown(&s) == FOCUS_BOTTOM, "a menu on the touch screen was not shown");
		/* B: back to the overworld's touch screen, the top screen again */
		lay_press(&s, t, 0);
		for (int f = 0; f < 10; f++, t += 16) lay_frame(&s, top, idle, t);
		CHECK(lay_shown(&s) == FOCUS_TOP, "leaving the menu did not show the top screen");
		/* a battle panel always shows the battle with its buttons */
		lay_press(&s, t, 0);
		for (int f = 0; f < 5; f++, t += 16) lay_frame(&s, top, commands_screen(), t);
		CHECK(s.panel == PANEL_COMMANDS && lay_shown(&s) == FOCUS_TOP, "battle commands not shown as a panel over the battle");
	}

	/* ---- real HeartGold frames (DeSmuME framebuffers): the overworld's touch screen is its menu,
	 * beside a context button that changes as the player turns */
	{
		uint32_t *rt = load("frames/hg_route_top.raw"), *rb = load("frames/hg_route_bottom.raw");
		uint32_t *tb = load("frames/hg_town_bottom.raw");
		CHECK(lay_battle_panel(rb) == PANEL_NONE && lay_battle_panel(tb) == PANEL_NONE, "the overworld menu read as a battle panel");
		CHECK(!lay_blank(rb) && !lay_blank(tb), "the overworld menu read as blank");
		LayState s; lay_init(&s);
		uint32_t t = 0, *moved = malloc(DS_W * DS_H * 4);
		/* walking about: the top screen changing (scrolling: shift the route frame), the touch screen still */
		for (int f = 0; f < 90; f++, t += 16) {
			for (int y = 0; y < DS_H; y++) for (int x = 0; x < DS_W; x++) moved[y * DS_W + x] = rt[y * DS_W + (x + f * 2) % DS_W];
			if (f % 6 == 0) lay_press(&s, t, 0);
			lay_frame(&s, moved, rb, t);
		}
		CHECK(lay_shown(&s) == FOCUS_TOP && s.have_idle, "walking in HeartGold: top %d, idle learnt %d", lay_shown(&s) == FOCUS_TOP, s.have_idle);
		/* turning to face someone: one small change on top, the context button changes (TALK to CHECK) */
		{
			uint32_t *turned = malloc(DS_W * DS_H * 4), *ctx = malloc(DS_W * DS_H * 4);
			memcpy(turned, moved, DS_W * DS_H * 4); fill(turned, (LRect){ 120, 88, 16, 16 }, 0x885533);
			memcpy(ctx, rb, DS_W * DS_H * 4);
			for (int y = 0; y < DS_H; y++) for (int x = 160; x < DS_W; x++) ctx[y * DS_W + x] = tb[y * DS_W + x];
			lay_press(&s, t, 0);
			for (int f = 0; f < 40; f++, t += 16) lay_frame(&s, turned, ctx, t);
			CHECK(lay_shown(&s) == FOCUS_TOP, "turning (context button changing) switched to the touch screen");
		}
		/* X: the menu's cursor comes up (a highlight on an icon), the top screen still */
		{
			uint32_t *hl = malloc(DS_W * DS_H * 4);
			memcpy(hl, rb, DS_W * DS_H * 4);
			for (int y = 100; y < 130; y++) for (int x = 14; x < 70; x++) hl[y * DS_W + x] ^= 0x303030;
			lay_press(&s, t, 1);
			for (int f = 0; f < 10; f++, t += 16) lay_frame(&s, moved, hl, t);
			CHECK(lay_shown(&s) == FOCUS_BOTTOM, "X with the menu's cursor coming up did not show the touch screen");
			/* B: the cursor gone, the overworld's menu as it was: the top screen */
			lay_press(&s, t, 0);
			for (int f = 0; f < 10; f++, t += 16) lay_frame(&s, moved, rb, t);
			CHECK(lay_shown(&s) == FOCUS_TOP, "closing the menu did not go back to the top screen");
		}
	}

	/* ---- frames captured on the device in a real game (hgshim's captures) */
	{
		uint32_t *cmd = load("frames/dev_007_commands_bottom.raw"), *mv = load("frames/dev_008_moves_bottom.raw");
		uint32_t *title = load("frames/dev_003_yesno_bottom.raw");
		PanelLayout L;
		CHECK(lay_battle_panel(cmd) == PANEL_COMMANDS, "real commands panel read as %d", lay_battle_panel(cmd));
		CHECK(lay_battle_panel(mv) == PANEL_MOVES, "real moves panel read as %d", lay_battle_panel(mv));
		CHECK(lay_battle_panel(title) == PANEL_NONE, "the title screen (Ho-Oh over the sky) read as a panel (%d)", lay_battle_panel(title));
		CHECK(lay_battle_panel(load("frames/dev_000_touch_bottom.raw")) == PANEL_NONE, "a real touch screen read as a panel");
		CHECK(lay_battle_panel(load("frames/dev_005_touch_bottom.raw")) == PANEL_NONE, "a real touch screen read as a panel");
		lay_panel_layout(PANEL_MOVES, &L, 166);
		CHECK(lay_cursor(mv, &L) == 0, "the cursor on Scratch (the first move) read as %d", lay_cursor(mv, &L));
		lay_panel_layout(PANEL_COMMANDS, &L, 166);
		CHECK(lay_cursor(cmd, &L) == -1, "a cursor found on the commands, which have none (%d)", lay_cursor(cmd, &L));
		/* the cursor's corners pulsing outwards: still Scratch, never Leer beside it */
		{
			uint32_t *pulse = malloc(DS_W * DS_H * 4);
			for (int shift = 0; shift <= 3; shift++) {
				memcpy(pulse, mv, DS_W * DS_H * 4);
				/* move every pure red pixel of the Scratch corners `shift` pixels outwards */
				for (int y = 20; y < DS_H; y++) for (int x = 0; x < DS_W; x++)
					if (lay_cursor_red(mv, x, y)) {
						pulse[y * DS_W + x] = mv[(y < 52 ? 30 : 60) * DS_W + 64];   /* the button's own colour */
						const int nx = x + (x > 64 ? shift : -shift), ny = y + (y > 52 ? shift : -shift);
						if (nx >= 0 && nx < DS_W && ny >= 20 && ny < DS_H) pulse[ny * DS_W + nx] = 0xF80000;
					}
				lay_panel_layout(PANEL_MOVES, &L, 166);
				CHECK(lay_cursor(pulse, &L) == 0, "corners %d px out read as %d, not Scratch", shift, lay_cursor(pulse, &L));
			}
		}
		/* steadied: one odd frame does not move the outline */
		{
			LayState st; lay_init(&st); st.panel = PANEL_MOVES;
			lay_panel_layout(PANEL_MOVES, &L, 166);
			for (int f = 0; f < 4; f++) lay_selected(&st, mv, &L);
			uint32_t *odd = malloc(DS_W * DS_H * 4); memcpy(odd, mv, DS_W * DS_H * 4);
			for (int y = 20; y < DS_H; y++) for (int x = 0; x < DS_W; x++) if (lay_cursor_red(mv, x, y)) odd[y * DS_W + x] = 0xC0C0C0;
			for (int y = 89; y < 95; y++) for (int x = 129; x < 140; x++) odd[y * DS_W + x] = 0xF80000;   /* a stray red near another move */
			CHECK(lay_selected(&st, odd, &L) == 0, "one odd frame moved the outline");
			CHECK(lay_selected(&st, mv, &L) == 0, "the outline left Scratch");
		}
		/* yes / no outside a battle never shows */
		LayState s; lay_init(&s);
		for (int f = 0; f < 10; f++) lay_frame(&s, load("frames/dev_003_yesno_top.raw"), title, 1000 + f * 16);
		CHECK(s.panel == PANEL_NONE, "a panel shown over the title screen");
	}

	printf(fails ? "%d FAILED\n" : "all passed\n", fails);
	return fails != 0;
}
