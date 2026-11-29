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
#include <stdint.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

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


/* ---- auto-save ------------------------------------------------------------------------
 * Like RetroArch's on this OS: the game resumes where it was left. DraStic r2.5.0.4 (armv7,
 * sha256 caecd505...) keeps its whole DS in one global, nds_system, and has save_state_index
 * and load_state_index, which its own save-state hotkeys call from update_input during a
 * frame. This binary is not position independent, so all three sit at fixed addresses; each
 * function's first 16 bytes are checked before anything is called, and on any other build
 * auto-save switches itself off.
 *
 * Saves and loads happen only inside SDL_PollEvent when DraStic's game loop called it
 * (platform_get_input, 0x080a8c30-0x080a96ac), the same point its hotkeys act from; never
 * from its menu (get_gui_input).
 *   load: once, on the game's first frame, if the auto slot has a state
 *   save: when the menu button is pressed (the way out of DraStic), on SIGTERM (power off,
 *         low battery, appd stopping it; then DraStic is asked to quit), and every few minutes
 * Slot 10, which DraStic's own menu never uses. HG_AUTOSAVE=0 turns it all off;
 * HG_AUTOSAVE_MIN sets the period (default 5, 0 = never); HG_MENU_BUTTON is the SDL joystick
 * button that opens DraStic's menu (11, the left stick, as config/drastic.cfg maps it).
 */
#define AUTO_SLOT 10
static void *const DS_SYSTEM = (void *) 0x083f4000;                   /* nds_system */
typedef void (*save_state_index_fn)(void *sys, unsigned idx, void *snap_top, void *snap_bottom);
typedef void (*load_state_index_fn)(void *sys, unsigned idx, void *a, void *b, int c);
static const struct { uintptr_t at; unsigned w[4]; } FINGERPRINT[] = {
	{ 0x08095c10, { 0xe16d41f8, 0xe3024008, 0xe1a05000, 0xe3404816 } }, /* save_state_index */
	{ 0x08095ce4, { 0xe16d41f8, 0xe3024008, 0xe30ac8e8, 0xe1cd60f8 } }, /* load_state_index */
	{ 0x080a8c30, { 0xe16d42f4, 0xe30925b0, 0, 0 } },                   /* platform_get_input */
};
#define GAME_INPUT_FROM 0x080a8c30
#define GAME_INPUT_TO   0x080a96ac

static int auto_on = -1;
static volatile sig_atomic_t got_term;
static Uint32 last_save;
static int loaded;

static void on_term(int sig) { (void) sig; got_term = 1; }

static int auto_enabled(void)
{
	if (auto_on >= 0) return auto_on;
	auto_on = !(getenv("HG_AUTOSAVE") && !atoi(getenv("HG_AUTOSAVE")));
	for (size_t i = 0; auto_on && i < sizeof FINGERPRINT / sizeof FINGERPRINT[0]; i++)
		for (int k = 0; k < 4; k++)
			if (FINGERPRINT[i].w[k] && ((const unsigned *) FINGERPRINT[i].at)[k] != FINGERPRINT[i].w[k]) {
				fprintf(stderr, "hgshim: autosave off: not the DraStic build it was made for (0x%08lx)\n",
					(unsigned long) FINGERPRINT[i].at);
				auto_on = 0;
				break;
			}
	if (auto_on) {
		struct sigaction sa;
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = on_term;
		sigaction(SIGTERM, &sa, NULL);
		fprintf(stderr, "hgshim: autosave on (slot %d)\n", AUTO_SLOT);
	}
	return auto_on;
}

static void auto_save(const char *why)
{
	static unsigned char snap[2][256 * 192 * 2];   /* the menu's thumbnails: left black */
	((save_state_index_fn) 0x08095c10)(DS_SYSTEM, AUTO_SLOT, snap[0], snap[1]);
	last_save = SDL_GetTicks();
	fprintf(stderr, "hgshim: autosave: saved (%s)\n", why);
	fflush(stderr);
	sync();
}

/* The state file of the auto slot: savestates/<rom name>_10.dss (DS_ROM_NAME from the launcher) */
static int auto_state_exists(void)
{
	const char *rom = getenv("DS_ROM_NAME");
	char path[600];
	if (!rom) return 0;
	snprintf(path, sizeof path, "savestates/%s_%d.dss", rom, AUTO_SLOT);
	return access(path, R_OK) == 0;
}

int SDL_PollEvent(SDL_Event *e)
{
	REAL(int, SDL_PollEvent, (SDL_Event *));
	const uintptr_t from = (uintptr_t) __builtin_return_address(0);
	const int in_game = from >= GAME_INPUT_FROM && from < GAME_INPUT_TO;
	int r;

	if (in_game && auto_enabled()) {
		if (!loaded) {
			loaded = 1;
			last_save = SDL_GetTicks();
			if (auto_state_exists()) {
				((load_state_index_fn) 0x08095ce4)(DS_SYSTEM, AUTO_SLOT, 0, 0, 0);
				fprintf(stderr, "hgshim: autosave: resumed from slot %d\n", AUTO_SLOT);
			}
		}
		if (got_term) {
			SDL_Event q;
			got_term = 0;
			auto_save("shutting down");
			memset(&q, 0, sizeof q);
			q.type = SDL_QUIT;
			SDL_PushEvent(&q);
		} else {
			const char *m = getenv("HG_AUTOSAVE_MIN");
			const Uint32 every = (Uint32) (m ? atoi(m) : 5) * 60000u;
			if (every && SDL_GetTicks() - last_save > every) auto_save("every few minutes");
		}
	}

	r = real_SDL_PollEvent(e);

	if (r && in_game && auto_on > 0 && e->type == SDL_JOYBUTTONDOWN) {
		const char *b = getenv("HG_MENU_BUTTON");
		if (e->jbutton.button == (b ? atoi(b) : 11)) auto_save("menu opened");
	}
	return r;
}
