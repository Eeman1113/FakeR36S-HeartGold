/* Makes DraStic's SDL calls (as logged on the device) through hgshim, linked in: textures
 * with no format, a 256x384 logical size, the two screens drawn stacked, the touch cursor. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
static unsigned char *load(const char *p) { FILE *f = fopen(p, "rb"); unsigned char *b = malloc(1024 * 192); if (!f || fread(b, 1, 1024 * 192, f) != 1024 * 192) exit(2); fclose(f); return b; }
int main(int argc, char **argv)
{
	SDL_Init(SDL_INIT_VIDEO);
	SDL_Window *w = SDL_CreateWindow("fake", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
	SDL_Renderer *r = SDL_CreateRenderer(w, -1, 0);
	SDL_Texture *cur = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, 0, 32, 64);
	SDL_SetTextureBlendMode(cur, SDL_BLENDMODE_BLEND);
	SDL_RenderSetLogicalSize(r, 640, 480);
	SDL_RenderSetLogicalSize(r, 0, 0);
	SDL_Texture *t0 = SDL_CreateTexture(r, SDL_PIXELFORMAT_UNKNOWN, 1, 256, 192);
	SDL_Texture *t1 = SDL_CreateTexture(r, SDL_PIXELFORMAT_UNKNOWN, 1, 256, 192);
	unsigned char *top = load(argv[1]), *bot = load(argv[2]);
	SDL_Rect a = { 0, 0, 256, 192 }, b = { 0, 192, 256, 192 }, cs = { 0, 0, 32, 32 }, cd = { 100, 250, 32, 32 };
	for (int f = 0; f < atoi(argv[3]); f++) {
		SDL_RenderSetLogicalSize(r, 256, 384);
		SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
		SDL_RenderClear(r);
		SDL_UpdateTexture(t0, NULL, top, 1024);
		SDL_RenderCopy(r, t0, NULL, &a);
		SDL_UpdateTexture(t1, NULL, bot, 1024);
		SDL_RenderCopy(r, t1, NULL, &b);
		SDL_RenderCopy(r, cur, &cs, &cd);
		SDL_RenderPresent(r);
		SDL_Delay(16);
	}
	return 0;
}
