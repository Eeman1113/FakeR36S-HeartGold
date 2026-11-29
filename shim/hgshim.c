/* hgshim: an LD_PRELOAD layer between DraStic (closed source, armv7) and SDL2.
 *
 * Fixed: the striped, blue picture (see SDL_CreateTexture). Diagnostics stay available: Log what DraStic asks SDL for (window, display
 * mode, texture format, update pitch, copy rects), and optionally report the display as
 * 16-bit (HG_FORCE16=1), since this DraStic build was made for 16-bit Raspberry Pi screens.
 * Later: the layout (big top screen, touch panel) is done here too, in SDL_RenderCopy.
 *
 * Log: stderr, so it lands in the port's log.txt. HG_SHIM_LOG=n caps calls logged per kind.
 */
#define _GNU_SOURCE
#include <SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

#define REAL(ret, name, args) \
	static ret (*real_##name) args; \
	if (!real_##name) real_##name = (ret (*) args) dlsym(RTLD_NEXT, #name)

static int cap(void)
{
	static int c = -1;
	if (c < 0) { const char *v = getenv("HG_SHIM_LOG"); c = v ? atoi(v) : 12; }
	return c;
}
#define LOGN(counter, ...) do { if ((counter)++ < cap()) { fprintf(stderr, "hgshim: " __VA_ARGS__); fflush(stderr); } } while (0)

static void rect(char *buf, size_t n, const SDL_Rect *r)
{
	if (r) snprintf(buf, n, "%d,%d %dx%d", r->x, r->y, r->w, r->h);
	else snprintf(buf, n, "full");
}

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags)
{
	REAL(SDL_Window *, SDL_CreateWindow, (const char *, int, int, int, int, Uint32));
	static int n;
	LOGN(n, "CreateWindow %dx%d flags 0x%x\n", w, h, flags);
	return real_SDL_CreateWindow(title, x, y, w, h, flags);
}

int SDL_GetCurrentDisplayMode(int i, SDL_DisplayMode *m)
{
	REAL(int, SDL_GetCurrentDisplayMode, (int, SDL_DisplayMode *));
	static int n;
	int r = real_SDL_GetCurrentDisplayMode(i, m);
	LOGN(n, "GetCurrentDisplayMode %dx%d %s\n", m->w, m->h, SDL_GetPixelFormatName(m->format));
	if (getenv("HG_FORCE16") && atoi(getenv("HG_FORCE16"))) {
		m->format = SDL_PIXELFORMAT_RGB565;
		LOGN(n, "  reporting RGB565 instead (HG_FORCE16)\n");
	}
	return r;
}

SDL_Texture *SDL_CreateTexture(SDL_Renderer *rd, Uint32 fmt, int access, int w, int h)
{
	REAL(SDL_Texture *, SDL_CreateTexture, (SDL_Renderer *, Uint32, int, int, int));
	static int n;
	SDL_Texture *t;
	/* THE STRIPES. DraStic creates its two screen textures with no format at all
	 * (SDL_PIXELFORMAT_UNKNOWN), so SDL picks the renderer's first one: ABGR8888 on this
	 * GLES2 renderer. But DraStic writes B,G,R,A bytes (XRGB8888 in SDL's naming), which
	 * swaps red and blue, and it never fills the alpha byte: 0xff on every 4th pixel, 0x00
	 * elsewhere. This display uses alpha, so those pixels are see-through and its blue
	 * background shows: the stripes. XRGB8888 (SDL "RGB888") has the right order and no
	 * alpha at all.
	 */
	if (fmt == SDL_PIXELFORMAT_UNKNOWN && !(getenv("HG_RAWFMT") && atoi(getenv("HG_RAWFMT"))))
		fmt = SDL_PIXELFORMAT_RGB888;
	t = real_SDL_CreateTexture(rd, fmt, access, w, h);
	LOGN(n, "CreateTexture %p %s access %d %dx%d\n", (void *) t, SDL_GetPixelFormatName(fmt), access, w, h);
	return t;
}

int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *px, int pitch)
{
	REAL(int, SDL_UpdateTexture, (SDL_Texture *, const SDL_Rect *, const void *, int));
	static int n;
	char b[48];
	rect(b, sizeof b, r);
	LOGN(n, "UpdateTexture %p rect %s pitch %d\n", (void *) t, b, pitch);
	{
		/* HG_DUMP=n: write the raw bytes of the n-th upload of each screen texture
		 * (192 rows of `pitch` bytes), plus the format SDL actually chose for it, so the
		 * pixel layout can be decoded on a computer.
		 */
		static SDL_Texture *seen[4];
		static int count[4];
		const char *d = getenv("HG_DUMP");
		int k;
		for (k = 0; k < 4 && seen[k] && seen[k] != t; k++)
			;
		if (d && k < 4) {
			seen[k] = t;
			if (++count[k] == atoi(d)) {
				Uint32 fmt = 0; int acc = 0, w = 0, h = 0;
				char path[512];
				FILE *f;
				SDL_QueryTexture(t, &fmt, &acc, &w, &h);
				snprintf(path, sizeof path, "%s/dump%d_%s_%dx%d_p%d.raw",
					getenv("HG_DUMP_DIR") ? getenv("HG_DUMP_DIR") : ".", k,
					SDL_GetPixelFormatName(fmt), w, h, pitch);
				if ((f = fopen(path, "wb"))) {
					fwrite(px, 1, (size_t) pitch * (h ? h : 192), f);
					fclose(f);
				}
				fprintf(stderr, "hgshim: dumped %s (SDL chose %s)\n", path, SDL_GetPixelFormatName(fmt));
			}
		}
	}
	return real_SDL_UpdateTexture(t, r, px, pitch);
}

int SDL_RenderCopy(SDL_Renderer *rd, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst)
{
	REAL(int, SDL_RenderCopy, (SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *));
	static int n;
	char a[48], b[48];
	rect(a, sizeof a, src);
	rect(b, sizeof b, dst);
	LOGN(n, "RenderCopy %p src %s dst %s\n", (void *) t, a, b);
	return real_SDL_RenderCopy(rd, t, src, dst);
}

/* The borders and clears must be opaque too, or the display's background shows through */
int SDL_SetRenderDrawColor(SDL_Renderer *rd, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
	REAL(int, SDL_SetRenderDrawColor, (SDL_Renderer *, Uint8, Uint8, Uint8, Uint8));
	static int n;
	LOGN(n, "SetRenderDrawColor %d,%d,%d,%d\n", r, g, b, a);
	return real_SDL_SetRenderDrawColor(rd, r, g, b, 255);
}

int SDL_SetTextureBlendMode(SDL_Texture *t, SDL_BlendMode m)
{
	REAL(int, SDL_SetTextureBlendMode, (SDL_Texture *, SDL_BlendMode));
	static int n;
	LOGN(n, "SetTextureBlendMode %p %d\n", (void *) t, (int) m);
	return real_SDL_SetTextureBlendMode(t, m);
}

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, Uint32 flags)
{
	REAL(SDL_Renderer *, SDL_CreateRenderer, (SDL_Window *, int, Uint32));
	static int n;
	SDL_Renderer *r = real_SDL_CreateRenderer(w, index, flags);
	SDL_RendererInfo info;
	if (r && SDL_GetRendererInfo(r, &info) == 0) {
		Uint32 i;
		LOGN(n, "CreateRenderer %s flags 0x%x, formats:", info.name, flags);
		for (i = 0; i < info.num_texture_formats; i++)
			fprintf(stderr, " %s", SDL_GetPixelFormatName(info.texture_formats[i]));
		fprintf(stderr, "\n");
	}
	return r;
}

int SDL_RenderSetLogicalSize(SDL_Renderer *rd, int w, int h)
{
	REAL(int, SDL_RenderSetLogicalSize, (SDL_Renderer *, int, int));
	static int n;
	LOGN(n, "RenderSetLogicalSize %dx%d\n", w, h);
	return real_SDL_RenderSetLogicalSize(rd, w, h);
}
