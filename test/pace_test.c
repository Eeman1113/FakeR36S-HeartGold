/* The pacing alone, polled as DraStic's game loop does: once per emulated frame it drains the
 * event queue (polls until one returns nothing).
 *  - quiet frames (2 ms of work) must come at 59.8261 a second;
 * *  - after a slow frame (30 ms), the lost time is caught up over a frame or so, no burst;
 *  - with fast forward held, no waiting. */
#include "../shim/hgshim.c"
static void frame(int events, int work_us)
{
	for (int i = 0; i <= events; i++) { pace_before_poll(); pace_after_poll(i < events); }
	usleep(work_us);
}
int main(void)
{
	long long t0 = mono_us();
	for (int f = 0; f < 120; f++) frame(f % 3, 2000);
	double quiet = (mono_us() - t0) / 1e6;
	frame(0, 30000);
	long long t1 = mono_us();
	for (int f = 0; f < 10; f++) frame(1, 2000);
	double after = (mono_us() - t1) / 1e6;
	ff_held = 1; t0 = mono_us();
	for (int f = 0; f < 120; f++) frame(0, 2000);
	double ff = (mono_us() - t0) / 1e6;
	printf("quiet: 120 frames %.3f s (%.1f fps) | after a slow frame: 10 frames %.3f s | fast forward: 120 frames %.3f s\n",
	       quiet, 120 / quiet, after, ff);
	return !(quiet > 1.95 && quiet < 2.10 && after > 0.12 && after < 0.20 && ff < 0.4);
}
