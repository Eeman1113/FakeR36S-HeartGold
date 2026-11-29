/* Draws the one-screen layout (layout.h decides it) with SDL's renderer.
 *
 * Sharp scaling: each DS screen is first doubled with nearest pixels into a 512x384 texture,
 * then that is drawn to the display (640x480: 2.5x) with linear filtering. Pixels stay square
 * and crisp, without the uneven 2-and-3-pixel columns nearest scaling at 2.5x would give.
 *
 * Changing screen crossfades in 140 ms; a battle panel slides up into its band in 120 ms.
 * Used by hgshim on the device and by test/render_test on a computer.
 */
#pragma once
#include <SDL.h>
#include "layout.h"

enum { FADE_MS = 140, SLIDE_MS = 120 };

typedef struct {
	SDL_Texture *tex;
	SDL_Rect src, dst;     /* dst in DraStic's 256x384 logical space (top screen above the bottom) */
} CompSprite;

typedef struct {
	SDL_Renderer *rd;
	SDL_Texture *sharp[2];       /* the two screens doubled, nearest */
	LayState lay;
	enum Focus shown, from;
	Uint32 switch_ms;
	enum Panel panel;
	Uint32 panel_ms;
	int ready;
} Comp;

static int comp_init(Comp *c, SDL_Renderer *rd)
{
	int i;
	memset(c, 0, sizeof *c);
	c->rd = rd;
	lay_init(&c->lay);
	for (i = 0; i < 2; i++) {
		c->sharp[i] = SDL_CreateTexture(rd, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, DS_W * 2, DS_H * 2);
		if (!c->sharp[i]) return -1;
		SDL_SetTextureScaleMode(c->sharp[i], SDL_ScaleModeLinear);
		SDL_SetTextureBlendMode(c->sharp[i], SDL_BLENDMODE_NONE);
	}
	c->ready = 1;
	return 0;
}

static float comp_clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }

static void comp_outline(SDL_Renderer *rd, SDL_Rect r, int t)
{
	SDL_Rect e[4] = { { r.x - t, r.y - t, r.w + 2 * t, t }, { r.x - t, r.y + r.h, r.w + 2 * t, t },
	                  { r.x - t, r.y, t, r.h }, { r.x + r.w, r.y, t, r.h } };
	SDL_RenderFillRects(rd, e, 4);
}

/* One frame. screen[0] / [1]: DraStic's top and bottom screen textures (nearest);
 * pix: their pixels for layout.h; sprites: DraStic's other draws this frame (the touch
 * cursor), shown with the touch screen. The renderer's target and logical size must be the
 * window's (the caller sees to that). */
static void comp_draw(Comp *c, SDL_Texture *screen[2], const uint32_t *pix[2],
                      const CompSprite *sprites, int nsprites, Uint32 now, int outW, int outH)
{
	SDL_Renderer *rd = c->rd;
	const float k = (float) outW / DS_W, ky = (float) outH / DS_H;
	const SDL_Rect full = { 0, 0, outW, outH };
	enum Focus shown;
	int i;

	lay_frame(&c->lay, pix[0], pix[1], now);
	shown = lay_shown(&c->lay);
	if (shown != c->shown) { c->from = c->shown; c->shown = shown; c->switch_ms = now; }
	if (c->lay.panel != c->panel) { c->panel = c->lay.panel; c->panel_ms = now; }

	for (i = 0; i < 2; i++) {
		SDL_SetTextureScaleMode(screen[i], SDL_ScaleModeNearest);
		SDL_SetTextureBlendMode(screen[i], SDL_BLENDMODE_NONE);
		SDL_SetRenderTarget(rd, c->sharp[i]);
		SDL_RenderCopy(rd, screen[i], NULL, NULL);
	}
	SDL_SetRenderTarget(rd, NULL);
	SDL_SetRenderDrawColor(rd, 0, 0, 0, 255);
	SDL_RenderClear(rd);

	/* the screen shown, crossfading from the last one */
	SDL_SetTextureBlendMode(c->sharp[shown], SDL_BLENDMODE_NONE);
	SDL_RenderCopy(rd, c->sharp[shown], NULL, &full);
	{
		const float t = comp_clamp01((float) (now - c->switch_ms) / FADE_MS);
		if (t < 1) {
			SDL_SetTextureBlendMode(c->sharp[c->from], SDL_BLENDMODE_BLEND);
			SDL_SetTextureAlphaMod(c->sharp[c->from], (Uint8) (255 * (1 - t)));
			SDL_RenderCopy(rd, c->sharp[c->from], NULL, &full);
			SDL_SetTextureAlphaMod(c->sharp[c->from], 255);
			SDL_SetTextureBlendMode(c->sharp[c->from], SDL_BLENDMODE_NONE);
		}
	}

	/* the battle's buttons, in the band of its message strip */
	if (c->panel != PANEL_NONE && shown == FOCUS_TOP) {
		PanelLayout L;
		const float u = comp_clamp01((float) (now - c->panel_ms) / SLIDE_MS);
		const float ease = 1 - (1 - u) * (1 - u);
		if (lay_panel_layout(c->panel, &L, lay_text_end(pix[0]))) {
			const float off = (1 - ease) * L.bh * ky;
			const int sel = lay_selected(&c->lay, pix[1], &L);
			SDL_Rect band = { (int) (L.bx * k), (int) (L.by * ky + off), (int) (L.bw * k + 0.5f), outH - (int) (L.by * ky) };
			SDL_SetRenderDrawBlendMode(rd, SDL_BLENDMODE_BLEND);
			SDL_SetRenderDrawColor(rd, 14, 16, 22, (Uint8) (255 * ease));   /* opaque: no ghost of the message behind the buttons */
			SDL_RenderFillRect(rd, &band);
			SDL_SetRenderDrawColor(rd, 255, 255, 255, (Uint8) (40 * ease));
			{ SDL_Rect line = { band.x, band.y, band.w, 1 }; SDL_RenderFillRect(rd, &line); }
			SDL_SetTextureBlendMode(c->sharp[1], SDL_BLENDMODE_BLEND);
			SDL_SetTextureAlphaMod(c->sharp[1], (Uint8) (255 * ease));
			for (i = 0; i < L.n; i++) {
				const Piece *p = &L.p[i];
				const SDL_Rect src = { p->src.x * 2, p->src.y * 2, p->src.w * 2, p->src.h * 2 };
				const SDL_Rect dst = { (int) (p->dx * k + 0.5f), (int) (p->dy * ky + off + 0.5f),
				                       (int) (p->src.w * p->scale * k + 0.5f), (int) (p->src.h * p->scale * ky + 0.5f) };
				SDL_RenderCopy(rd, c->sharp[1], &src, &dst);
				if (i == sel) {
					SDL_SetRenderDrawColor(rd, 255, 255, 255, (Uint8) (255 * ease));
					comp_outline(rd, dst, 2);
				}
			}
			SDL_SetTextureAlphaMod(c->sharp[1], 255);
			SDL_SetTextureBlendMode(c->sharp[1], SDL_BLENDMODE_NONE);
			SDL_SetRenderDrawBlendMode(rd, SDL_BLENDMODE_NONE);
		}
	}

	/* DraStic's touch cursor, with the touch screen */
	if (shown == FOCUS_BOTTOM)
		for (i = 0; i < nsprites; i++) {
			const SDL_Rect d = sprites[i].dst;
			if (d.y < DS_H) continue;
			{
				const SDL_Rect m = { (int) (d.x * k), (int) ((d.y - DS_H) * ky), (int) (d.w * k), (int) (d.h * ky) };
				SDL_RenderCopy(rd, sprites[i].tex, &sprites[i].src, &m);
			}
		}
}
