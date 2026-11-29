/* Renders the layout for a few scenes to PNG-ready BMPs, at 640x480, through compose.h. */
#include <stdio.h>
#include <stdlib.h>
#include "../shim/compose.h"

static uint32_t *load(const char *path)
{
	FILE *f = fopen(path, "rb"); uint32_t *p = calloc(DS_W * DS_H, 4);
	if (!f) { printf("missing %s\n", path); exit(2); }
	for (int y = 0; y < DS_H; y++) { unsigned char row[1024]; if (fread(row, 1, 1024, f) != 1024) exit(2);
		for (int x = 0; x < DS_W; x++) p[y * DS_W + x] = row[x*4] | row[x*4+1] << 8 | row[x*4+2] << 16; }
	fclose(f); return p;
}
static uint32_t *solid(uint32_t c) { uint32_t *p = malloc(DS_W*DS_H*4); for (int i = 0; i < DS_W*DS_H; i++) p[i] = c; return p; }
static void fill(uint32_t *p, LRect r, uint32_t c) { for (int y = r.y; y < r.y + r.h; y++) for (int x = r.x; x < r.x + r.w; x++) p[y*DS_W+x] = c; }
/* a fake label: a dark bar in the middle of a rect */
static void label(uint32_t *p, LRect r) { fill(p, (LRect){ r.x + r.w/2 - r.w/4, r.y + r.h/2 - 4, r.w/2, 8 }, 0x101010); }

static uint32_t *commands(int cursor)
{
	uint32_t *b = solid(0xE8F0E8);
	LRect R[4] = { { 30, 40, 196, 90 }, { 6, 152, 66, 34 }, { 94, 158, 68, 34 }, { 182, 151, 68, 34 } };
	uint32_t C[4] = { 0xE83020, 0xE89030, 0x3070E0, 0x40B040 };
	for (int i = 0; i < 4; i++) { fill(b, R[i], C[i]); label(b, R[i]); }
	if (cursor >= 0) { LRect r = R[cursor];
		for (int d = 0; d < 3; d++) { int xs[2] = { r.x - 2, r.x + r.w + 1 }, ys[2] = { r.y - 2, r.y + r.h + 1 };
			for (int a = 0; a < 2; a++) for (int c = 0; c < 2; c++) {
				int x = xs[a] + (a ? -d : d), y = ys[c]; if (x >= 0 && x < DS_W && y >= 0 && y < DS_H) b[y*DS_W+x] = 0xF80000;
				x = xs[a]; y = ys[c] + (c ? -d : d); if (x >= 0 && x < DS_W && y >= 0 && y < DS_H) b[y*DS_W+x] = 0xF80000; } } }
	return b;
}
static uint32_t *moves(void)
{
	uint32_t *b = solid(0xE8F0E8);
	for (int i = 0; i < 4; i++) { LRect r = { i & 1 ? 129 : 1, i < 2 ? 25 : 89, 126, 54 }; fill(b, r, 0x6090D0 + i * 0x101000); label(b, r); }
	fill(b, (LRect){ 0, 150, 256, 42 }, 0x3070E0);
	return b;
}
static uint32_t *yesno(void)
{
	uint32_t *b = solid(0xE8F0E8);
	/* each button: its outline (grey, rows 40 and 95 / 112 and 167), its colour inside */
	fill(b, (LRect){ 8, 40, 240, 56 }, 0x414141); fill(b, (LRect){ 10, 42, 236, 52 }, 0xE83020); label(b, (LRect){ 8, 40, 240, 56 });
	fill(b, (LRect){ 8, 112, 240, 56 }, 0x414141); fill(b, (LRect){ 10, 114, 236, 52 }, 0x3070E0); label(b, (LRect){ 8, 112, 240, 56 });
	for (int x = 10; x < 246; x++) b[165 * DS_W + x] = b[164 * DS_W + x] = b[166 * DS_W + x] = 0x414141;   /* the shaded bottom */
	return b;
}
/* a battle-ish top screen: sky, ground, two HP boxes, the message strip */
static uint32_t *battle_top(void)
{
	uint32_t *t = solid(0x88C8F8);
	fill(t, (LRect){ 0, 96, 256, 96 }, 0x70B060);
	fill(t, (LRect){ 0, 20, 110, 30 }, 0xF8F8E0);     /* foe's HP box */
	fill(t, (LRect){ 150, 100, 106, 39 }, 0xF8F8E0);  /* the player's: ends at row 139 */
	fill(t, (LRect){ 160, 40, 50, 40 }, 0xC04040);    /* foe */
	fill(t, (LRect){ 30, 90, 60, 50 }, 0x4040C0);     /* player's Pokemon */
	fill(t, (LRect){ 0, 144, 256, 48 }, 0xF8F8F8);    /* message box */
	label(t, (LRect){ 0, 144, 256, 48 });
	return t;
}

static int shot(SDL_Renderer *rd, Comp *c, SDL_Texture *tx[2], uint32_t *top, uint32_t *bottom, const char *name, Uint32 *now, int frames)
{
	const uint32_t *pix[2] = { top, bottom };
	SDL_UpdateTexture(tx[0], NULL, top, DS_W * 4);
	SDL_UpdateTexture(tx[1], NULL, bottom, DS_W * 4);
	for (int f = 0; f < frames; f++) { *now += 16; comp_draw(c, tx, pix, NULL, 0, *now, 640, 480); }
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_RenderReadPixels(rd, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
	char path[256]; snprintf(path, sizeof path, "out_%s.bmp", name);
	SDL_SaveBMP(s, path); SDL_FreeSurface(s);
	printf("%-12s focus %s panel %d\n", name, lay_shown(&c->lay) ? "BOTTOM" : "TOP", c->lay.panel);
	return 0;
}

int main(void)
{
	SDL_Init(SDL_INIT_VIDEO);
	SDL_Window *w = SDL_CreateWindow("t", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
	SDL_Renderer *rd = SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE);
	SDL_Texture *tx[2];
	for (int i = 0; i < 2; i++) tx[i] = SDL_CreateTexture(rd, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, DS_W, DS_H);
	Comp c; if (comp_init(&c, rd)) { printf("comp_init: %s\n", SDL_GetError()); return 1; }
	Uint32 now = 1000;
	uint32_t *ttop = load("frames/title_top.raw"), *tbot = load("frames/title_bottom.raw");
	shot(rd, &c, tx, ttop, tbot, "title", &now, 20);
	uint32_t *bt = battle_top();
	shot(rd, &c, tx, bt, commands(-1), "commands", &now, 20);
	shot(rd, &c, tx, bt, commands(0), "cmd_fight", &now, 5);
	shot(rd, &c, tx, bt, commands(2), "cmd_run", &now, 5);
	shot(rd, &c, tx, bt, moves(), "moves", &now, 20);
	shot(rd, &c, tx, bt, yesno(), "yesno", &now, 20);
	shot(rd, &c, tx, bt, commands(-1), "slide_mid", &now, 0);   /* panel change just happened: mid-slide below */
	return 0;
}
