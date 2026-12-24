/* Host unit tests: frame timing, loop seam, drawing bounds, CPU per frame. */
#define main splash_main
#include "p3s-splash.c"
#undef main

static int failed;

#define CHECK(cond, ...) do { if (!(cond)) { failed++; \
	printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static void timing(void)
{
	int64_t start = 123456789, now = start, prev = start;
	int i;

	for (i = 1; i <= 900; i++) {
		int64_t t = next_frame(start, now);

		CHECK(t > now, "frame %d not in the future", i);
		CHECK(llabs(t - start - i * NSEC / FPS) <= 1, "frame %d at %lld", i,
		      (long long)(t - start));
		CHECK(t - prev >= NSEC / FPS - 1, "frames too close");
		prev = now = t;
	}
	/* a frame that took 250 ms: the late ones are skipped, the grid stays */
	now = next_frame(start, start + 10 * NSEC / FPS + 250000000);
	CHECK(llabs(now - start - 18 * NSEC / FPS) <= 1, "skip landed at %lld",
	      (long long)(now - start));
}

/* largest and mean absolute pixel difference between two bands */
static int diff(const struct scene *s, const uint8_t *a, const uint8_t *b, double *mean)
{
	size_t i, n = (size_t)s->rows * s->stride;
	int max = 0;
	double sum = 0;

	for (i = 0; i < n; i += 4) {
		int d = abs(a[i] - b[i]);

		sum += d;
		if (d > max)
			max = d;
	}
	if (mean)
		*mean = sum / (n / 4);
	return max;
}

static void pictures(enum style style, const char *name, double from, double period)
{
	struct scene s;
	uint8_t *a, *b, *guard;
	size_t n, pad;
	int i, x, y, frames, worst = 0, seam = 0;
	struct timespec c0, c1;
	double cpu;

	CHECK(!scene_init(&s, style, 1440, 3200, 5760), "%s init", name);
	n = (size_t)s.rows * s.stride;
	pad = 8 * s.stride;
	guard = malloc(n + 2 * pad);
	memset(guard, 0x5a, n + 2 * pad);
	a = guard + pad;
	b = calloc(1, n);
	memset(a, 0, n);

	/* seam: one period later is the same picture */
	for (i = 0; i < 40; i++) {
		double t = from + period * i / 40;

		render(&s, a, t);
		render(&s, b, t + period);
		CHECK(diff(&s, a, b, NULL) <= 1, "%s not periodic at %.3f", name, t);
	}
	/* no jumps: compare neighbouring frames over intro and two loops */
	frames = (int)((from + 2 * period) * FPS) + 2;
	render(&s, b, 0);
	for (x = 0; x < (int)(n / 4); x++)
		CHECK(!((uint32_t *)b)[x], "%s first frame is not black", name);
	for (i = 1; i < frames; i++) {
		double mean;

		render(&s, a, (double)i / FPS);
		diff(&s, a, b, &mean);
		/* mean change over the band; the fade-in and the pen are the fastest */
		if ((double)i / FPS > from && mean > seam)
			seam = (int)ceil(mean);
		if (mean > worst)
			worst = (int)ceil(mean);
		memcpy(b, a, n);
	}
	CHECK(worst <= 8, "%s: mean step %d levels", name, worst);
	CHECK(seam <= 5, "%s: mean step in the loop %d levels", name, seam);

	/* nothing outside the band, nothing outside the mark and line columns */
	for (i = 0; i < (int)pad; i++)
		CHECK(guard[i] == 0x5a && guard[pad + n + i] == 0x5a,
		      "%s wrote outside the band", name);
	for (y = 0; y < s.rows; y++)
		for (x = 0; x < s.width; x++)
			if (x < s.bx - 4 || x >= s.bx + s.bw + 4)
				CHECK(!row_at(&s, a, s.top + y)[x],
				      "%s pixel at %d,%d", name, x, s.top + y);
	/* antialiasing: partial coverage exists on the edges */
	for (i = 0, x = 0; i < s.bw * s.bh; i++)
		x += s.fill[i] > 20 && s.fill[i] < 235;
	CHECK(x > 500, "%s: only %d edge pixels", name, x);

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
	for (i = 0; i < 300; i++)
		render(&s, a, (double)i / FPS);
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
	cpu = (c1.tv_sec - c0.tv_sec) * 1e3 + (c1.tv_nsec - c0.tv_nsec) / 1e6;
	printf("%s: %.2f ms CPU per frame (1440x3200), band %d rows = %.1f MB, max mean step %d\n",
	       name, cpu / 300, s.rows, n / 1e6, worst);

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
	CHECK(!scene_init(&s, style, 1440, 3200, 5760), "%s init", name);
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
	printf("%s: %.1f ms CPU to build the masks\n", name,
	       (c1.tv_sec - c0.tv_sec) * 1e3 + (c1.tv_nsec - c0.tv_nsec) / 1e6);
}

int main(void)
{
	struct scene s;

	timing();
	CHECK(grey(0, 0, 0) == 0 && grey(0, 1, 7) == 0, "black is not black");
	CHECK(grey(255 * 256, 0, 0) == 0xffffff && grey(255 * 256, 1, 7) == 0xffffff,
	      "white is not white");
	pictures(STYLE_SWEEP, "sweep", SWEEP_FIRST, SWEEP_PERIOD);
	pictures(STYLE_DRAW, "draw", DRAW_FILLED, BREATH_PERIOD);
	CHECK(scene_init(&s, STYLE_SWEEP, 32, 32, 128), "tiny screen accepted");
	CHECK(scene_init(&s, STYLE_SWEEP, 1440, 3200, 100), "bad stride accepted");
	CHECK(!scene_init(&s, STYLE_SWEEP, 3200, 1440, 12800), "landscape refused");
	printf("unit: %s\n", failed ? "FAILED" : "ok");
	return failed != 0;
}
