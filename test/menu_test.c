/* DraStic's menu path, through hgshim: an 800x480 RGB565 texture drawn while the logical size
 * is 800x480 (letterboxed on 640x480 without the shim). It must fill the whole screen. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
int main(void)
{
	SDL_Init(SDL_INIT_VIDEO);
	SDL_Window *w = SDL_CreateWindow("m", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
	SDL_Renderer *r = SDL_CreateRenderer(w, -1, 0);
	SDL_Texture *m = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, 800, 480);
	static unsigned short px[800 * 480];
	for (int i = 0; i < 800 * 480; i++) px[i] = 0xF800;             /* red */
	SDL_UpdateTexture(m, NULL, px, 1600);
	SDL_RenderSetLogicalSize(r, 800, 480);
	SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
	SDL_RenderClear(r);
	SDL_RenderCopy(r, m, NULL, NULL);
	Uint32 out[640 * 480];
	SDL_RenderSetLogicalSize(r, 0, 0);
	SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, out, 640 * 4);
	int black = 0;
	for (int i = 0; i < 640 * 480; i++) black += (out[i] & 0xFFFFFF) == 0;
	printf("menu: %d black pixels of %d (corners %06x %06x)\n", black, 640 * 480, out[0] & 0xFFFFFF, out[640 * 480 - 1] & 0xFFFFFF);
	return black != 0;
}
