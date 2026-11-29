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
#include <sys/stat.h>
#include <time.h>

/* ---- the real SDL ---------------------------------------------------------------------
 * The functions this file defines (SDL_RenderCopy and the rest) are what DraStic calls. The
 * layout's own drawing (compose.h) must reach the real ones, so it is compiled with those
 * names pointed at them.
 */
static int (*real_RenderCopy)(SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *);
static int (*real_SetRenderDrawColor)(SDL_Renderer *, Uint8, Uint8, Uint8, Uint8);
static int (*real_RenderSetLogicalSize)(SDL_Renderer *, int, int);
static int (*real_SetTextureBlendMode)(SDL_Texture *, SDL_BlendMode);
static SDL_Texture *(*real_CreateTexture)(SDL_Renderer *, Uint32, int, int, int);
static int (*real_UpdateTexture)(SDL_Texture *, const SDL_Rect *, const void *, int);
static void (*real_RenderPresent)(SDL_Renderer *);
static void real_resolve(void)
{
	if (real_RenderCopy) return;
	real_RenderCopy = dlsym(RTLD_NEXT, "SDL_RenderCopy");
	real_SetRenderDrawColor = dlsym(RTLD_NEXT, "SDL_SetRenderDrawColor");
	real_RenderSetLogicalSize = dlsym(RTLD_NEXT, "SDL_RenderSetLogicalSize");
	real_SetTextureBlendMode = dlsym(RTLD_NEXT, "SDL_SetTextureBlendMode");
	real_CreateTexture = dlsym(RTLD_NEXT, "SDL_CreateTexture");
	real_UpdateTexture = dlsym(RTLD_NEXT, "SDL_UpdateTexture");
	real_RenderPresent = dlsym(RTLD_NEXT, "SDL_RenderPresent");
}
#define SDL_RenderCopy(...) real_RenderCopy(__VA_ARGS__)
#define SDL_SetRenderDrawColor(...) real_SetRenderDrawColor(__VA_ARGS__)
#define SDL_RenderSetLogicalSize(...) real_RenderSetLogicalSize(__VA_ARGS__)
#define SDL_SetTextureBlendMode(...) real_SetTextureBlendMode(__VA_ARGS__)
#define SDL_CreateTexture(...) real_CreateTexture(__VA_ARGS__)
#define SDL_UpdateTexture(...) real_UpdateTexture(__VA_ARGS__)
#include "compose.h"
#undef SDL_RenderCopy
#undef SDL_SetRenderDrawColor
#undef SDL_RenderSetLogicalSize
#undef SDL_SetTextureBlendMode
#undef SDL_CreateTexture
#undef SDL_UpdateTexture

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

/* ---- the layout's state ---------------------------------------------------------------
 * DraStic's two screen textures (the 256x192 ones it creates with no format), their pixels as
 * uploaded, which is top and which bottom this frame (from where DraStic draws them), and its
 * other draws this frame (the touch cursor). HG_LAYOUT=0 leaves DraStic's own stacked layout.
 */
static SDL_Texture *ds_tex[2];
static uint32_t ds_pix[2][DS_W * DS_H];
static int ds_role[2] = { 0, 1 };             /* ds_tex[i] is screen ds_role[i] (0 top, 1 bottom) */
static int ds_drawn;                           /* bit per screen drawn this frame */
static CompSprite ds_sprites[8];
static int ds_nsprites;
static int logical_w, logical_h;
static Comp comp;
static int layout_state = -1;                  /* -1 unknown, 0 off, 1 on */
static SDL_Texture *menu_tex;                  /* DraStic's menu: an 800x480 picture (made for the Pandora) */

static int layout_on(void)
{
	if (layout_state < 0) layout_state = !(getenv("HG_LAYOUT") && !atoi(getenv("HG_LAYOUT")));
	return layout_state;
}
static int ds_index(SDL_Texture *t) { return t == ds_tex[0] ? 0 : t == ds_tex[1] ? 1 : -1; }
/* DraStic's game frames: both screens drawn stacked in a 256x384 logical space. Its menu is
 * drawn at the window's own size, and is left as it is. */
static int game_frame(void) { return logical_w == DS_W && logical_h == 2 * DS_H; }

/* HG_CAPTURE=1 (default): the first few times each kind of screen comes up, both DS screens
 * are written to captures/ (raw XRGB8888), to check the layout against the real game. */
static void capture(const char *what)
{
	static int count;
	static char done[16][24];
	static int ndone;
	char path[256];
	FILE *f;
	int i, again = 0;
	if (getenv("HG_CAPTURE") && !atoi(getenv("HG_CAPTURE"))) return;
	for (i = 0; i < ndone; i++) if (!strcmp(done[i], what)) again++;
	if (again >= 3 || count >= 60) return;
	if (ndone < 16) snprintf(done[ndone++], sizeof done[0], "%s", what);
	mkdir("captures", 0755);
	for (i = 0; i < 2; i++) {
		int k = ds_role[0] == i ? 0 : 1;
		snprintf(path, sizeof path, "captures/%03d_%s_%s.raw", count, what, i ? "bottom" : "top");
		if ((f = fopen(path, "wb"))) { fwrite(ds_pix[k], 4, DS_W * DS_H, f); fclose(f); }
	}
	count++;
}

SDL_Texture *SDL_CreateTexture(SDL_Renderer *rd, Uint32 fmt, int access, int w, int h)
{
	static int n;
	SDL_Texture *t;
	real_resolve();
	/* THE STRIPES. DraStic creates its two screen textures with no format at all
	 * (SDL_PIXELFORMAT_UNKNOWN), so SDL picks the renderer's first one: ABGR8888 on this
	 * GLES2 renderer. But DraStic writes B,G,R,A bytes (XRGB8888 in SDL's naming), which
	 * swaps red and blue, and it never fills the alpha byte: 0xff on every 4th pixel, 0x00
	 * elsewhere. This display uses alpha, so those pixels are see-through and its blue
	 * background shows: the stripes. XRGB8888 (SDL "RGB888") has the right order and no
	 * alpha at all.
	 */
	const int screen = fmt == SDL_PIXELFORMAT_UNKNOWN && w == DS_W && h == DS_H;
	if (fmt == SDL_PIXELFORMAT_UNKNOWN && !(getenv("HG_RAWFMT") && atoi(getenv("HG_RAWFMT"))))
		fmt = SDL_PIXELFORMAT_RGB888;
	t = real_CreateTexture(rd, fmt, access, w, h);
	if (t && w == 800 && h == 480) menu_tex = t;
	if (screen && t) {                        /* the newest two are the screens */
		if (!ds_tex[0]) ds_tex[0] = t;
		else if (!ds_tex[1]) ds_tex[1] = t;
		else { ds_tex[0] = ds_tex[1]; ds_tex[1] = t; }
	}
	LOGN(n, "CreateTexture %p %s access %d %dx%d%s\n", (void *) t, SDL_GetPixelFormatName(fmt), access, w, h, screen ? " (a DS screen)" : "");
	return t;
}

void SDL_DestroyTexture(SDL_Texture *t)
{
	REAL(void, SDL_DestroyTexture, (SDL_Texture *));
	if (t == menu_tex) menu_tex = NULL;
	if (t == ds_tex[0]) { ds_tex[0] = ds_tex[1]; ds_tex[1] = NULL; }
	else if (t == ds_tex[1]) ds_tex[1] = NULL;
	real_SDL_DestroyTexture(t);
}

int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *px, int pitch)
{
	const int i = ds_index(t);
	real_resolve();
	if (i >= 0 && !r && px && pitch >= DS_W * 4) {
		int y;
		for (y = 0; y < DS_H; y++)
			memcpy(ds_pix[i] + y * DS_W, (const char *) px + (size_t) y * pitch, DS_W * 4);
	}
	{
		/* HG_DUMP=n: the raw bytes of the n-th upload of each screen texture */
		static int count[2];
		const char *d = getenv("HG_DUMP");
		if (d && atoi(d) && i >= 0 && ++count[i] == atoi(d)) {
			char path[512];
			FILE *f;
			snprintf(path, sizeof path, "%s/dump%d_p%d.raw", getenv("HG_DUMP_DIR") ? getenv("HG_DUMP_DIR") : ".", i, pitch);
			if ((f = fopen(path, "wb"))) { fwrite(px, 1, (size_t) pitch * DS_H, f); fclose(f); }
		}
	}
	return real_UpdateTexture(t, r, px, pitch);
}

int SDL_RenderCopy(SDL_Renderer *rd, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst)
{
	real_resolve();
	/* DraStic's menu (left stick) is an 800x480 picture, letterboxed on this 640x480 screen:
	 * drawn to the whole screen instead, whatever logical size DraStic has set. */
	if (t && t == menu_tex && layout_on()) {
		int w = 640, h = 480, r;
		const SDL_Rect full = { 0, 0, 0, 0 };
		SDL_Rect out = full;
		SDL_GetRendererOutputSize(rd, &w, &h);
		out.w = w; out.h = h;
		real_RenderSetLogicalSize(rd, 0, 0);
		SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
		r = real_RenderCopy(rd, t, src, &out);
		real_RenderSetLogicalSize(rd, logical_w, logical_h);
		return r;
	}
	if (layout_on() && game_frame()) {
		const int i = ds_index(t);
		if (i >= 0) {                         /* a screen: noted, drawn by the layout at present */
			const int role = dst && dst->y >= DS_H ? 1 : 0;
			ds_role[i] = role;
			ds_drawn |= 1 << role;
			return 0;
		}
		if (ds_nsprites < 8 && src && dst) {  /* the touch cursor and such */
			ds_sprites[ds_nsprites++] = (CompSprite){ t, *src, *dst };
			return 0;
		}
	}
	return real_RenderCopy(rd, t, src, dst);
}

void SDL_RenderPresent(SDL_Renderer *rd)
{
	real_resolve();
	if (layout_on() && ds_drawn == 3 && ds_tex[0] && ds_tex[1]) {
		if (!comp.ready && comp_init(&comp, rd)) {
			fprintf(stderr, "hgshim: layout off: %s\n", SDL_GetError());
			layout_state = 0;
		} else {
			SDL_Texture *screen[2];
			const uint32_t *pix[2];
			enum Panel before = comp.lay.panel;
			enum Focus shown_before = comp.shown;
			int w = 640, h = 480, i;
			for (i = 0; i < 2; i++) { screen[ds_role[i]] = ds_tex[i]; pix[ds_role[i]] = ds_pix[i]; }
			SDL_GetRendererOutputSize(rd, &w, &h);
			real_RenderSetLogicalSize(rd, 0, 0);
			comp_draw(&comp, screen, pix, ds_sprites, ds_nsprites, SDL_GetTicks(), w, h);
			{
				/* HG_SHOT=<file.bmp>: the composed picture of the HG_SHOT_FRAME-th frame (300) */
				static int frames;
				const char *shot = getenv("HG_SHOT");
				const char *nf = getenv("HG_SHOT_FRAME");
				if (shot && ++frames == (nf ? atoi(nf) : 300)) {
					SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
					if (sf && SDL_RenderReadPixels(rd, NULL, SDL_PIXELFORMAT_ARGB8888, sf->pixels, sf->pitch) == 0)
						SDL_SaveBMP(sf, shot);
					if (sf) SDL_FreeSurface(sf);
				}
			}
			real_RenderSetLogicalSize(rd, logical_w, logical_h);
			if (comp.lay.panel != before && comp.lay.panel != PANEL_NONE)
				capture(comp.lay.panel == PANEL_COMMANDS ? "commands" : comp.lay.panel == PANEL_MOVES ? "moves" : "yesno");
			if (comp.shown != shown_before)
				capture(comp.shown == FOCUS_BOTTOM ? "touch" : "top");
		}
	}
	ds_drawn = 0;
	ds_nsprites = 0;
	real_RenderPresent(rd);
}

/* The borders and clears must be opaque too, or the display's background shows through */
int SDL_SetRenderDrawColor(SDL_Renderer *rd, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
	(void) a;
	real_resolve();
	return real_SetRenderDrawColor(rd, r, g, b, 255);
}

int SDL_SetTextureBlendMode(SDL_Texture *t, SDL_BlendMode m)
{
	real_resolve();
	return real_SetTextureBlendMode(t, m);
}

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, Uint32 flags)
{
	REAL(SDL_Renderer *, SDL_CreateRenderer, (SDL_Window *, int, Uint32));
	static int n;
	SDL_Renderer *r = real_SDL_CreateRenderer(w, index, flags | SDL_RENDERER_TARGETTEXTURE);
	SDL_RendererInfo info;
	if (!r) r = real_SDL_CreateRenderer(w, index, flags);
	if (r && SDL_GetRendererInfo(r, &info) == 0)
		LOGN(n, "CreateRenderer %s flags 0x%x (render targets: %s)\n", info.name, info.flags,
		     info.flags & SDL_RENDERER_TARGETTEXTURE ? "yes" : "no");
	return r;
}

int SDL_RenderSetLogicalSize(SDL_Renderer *rd, int w, int h)
{
	real_resolve();
	logical_w = w;
	logical_h = h;
	return real_RenderSetLogicalSize(rd, w, h);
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

/* ---- speed ----------------------------------------------------------------------------
 * DraStic leaves pacing to the display: on the Raspberry Pi it was built for, presenting a frame
 * waits for vsync. Here it does not, so the game ran as fast as the CPU allowed (188% in the
 * intro, many times that in quiet scenes). So frames are paced here, at the DS's 59.8261 Hz.
 * DraStic's game loop drains the event queue once per emulated frame (platform_get_input polls
 * until SDL_PollEvent returns 0), drawn or skipped: a new frame begins with the first poll after
 * an empty one, and waits for its slot. No timing guesses, so a frame done in 1 ms is paced as
 * well as a slow one; a slow frame is not made up for with a burst. Holding the fast-forward
 * button (R2, HG_FF_BUTTON) skips the wait. HG_PACE=0 turns pacing off.
 */
static int ff_held;
static int pace_drained = 1;
static long long mono_us(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long) ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
static void pace_new_frame(void)
{
	static long long slot;
	static int on = -1;
	const long long frame = 16715;              /* 1 / 59.8261 Hz, in microseconds */
	long long now = mono_us();
	if (on < 0) on = !(getenv("HG_PACE") && !atoi(getenv("HG_PACE")));
	if (!on) return;
	if (!slot || ff_held || now > slot + 4 * frame) { slot = now; return; }   /* start, fast forward, far behind */
	slot += frame;
	if (now < slot) usleep((useconds_t) (slot - now));
}
/* Around each poll from the game loop: before it (did a frame start?) and after (empty?). */
static void pace_before_poll(void) { if (pace_drained) { pace_drained = 0; pace_new_frame(); } }
static void pace_after_poll(int got) { if (!got) pace_drained = 1; }

int SDL_PollEvent(SDL_Event *e)
{
	REAL(int, SDL_PollEvent, (SDL_Event *));
	const uintptr_t from = (uintptr_t) __builtin_return_address(0);
	const int in_game = from >= GAME_INPUT_FROM && from < GAME_INPUT_TO;
	int r;

	if (in_game) pace_before_poll();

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
	if (in_game) pace_after_poll(r);
	if (r && (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP)) {
		const char *ff = getenv("HG_FF_BUTTON");
		if (e->jbutton.button == (ff ? atoi(ff) : 7)) ff_held = e->type == SDL_JOYBUTTONDOWN;
	}

	/* L2 (HG_PEEK_BUTTON): the other screen, until the layout changes screen by itself. Taken
	 * from DraStic, which never sees it. Every other press: the layout watches which screen
	 * answers it. */
	while (r && layout_on() && (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP)) {
		const char *pb = getenv("HG_PEEK_BUTTON");
		if (e->jbutton.button != (pb ? atoi(pb) : 6)) {
			if (e->type == SDL_JOYBUTTONDOWN) {
				const char *mb = getenv("HG_X_BUTTON");      /* the DS's X: HeartGold's menu */
				lay_press(&comp.lay, SDL_GetTicks(), e->jbutton.button == (mb ? atoi(mb) : 2));
			}
			break;
		}
		if (e->type == SDL_JOYBUTTONDOWN) lay_manual(&comp.lay);
		r = real_SDL_PollEvent(e);
	}

	if (r && in_game && auto_on > 0 && e->type == SDL_JOYBUTTONDOWN) {
		const char *b = getenv("HG_MENU_BUTTON");
		if (e->jbutton.button == (b ? atoi(b) : 11)) auto_save("menu opened");
	}
	return r;
}
