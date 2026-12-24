/*
 * Test build only (-DSPLASH_STUB): the framebuffer is a plain file, the tty a
 * pty, and the VT ioctls are files in $STUB (kdmode, vtmode). Writes and mode
 * changes are logged to $STUB/log.
 */
#include <limits.h>

static char stub_dev[PATH_MAX], stub_fb[PATH_MAX], stub_run[PATH_MAX];

static const char *stub_path(char *buf, const char *name)
{
	const char *dir = getenv("STUB");

	snprintf(buf, PATH_MAX, "%s/%s", dir ? dir : "/nonexistent", name);
	return buf;
}

#define DEV_DIR		stub_path(stub_dev, ".")
#define FB_PATH		stub_path(stub_fb, "fb")
#define RUN_DIR		stub_path(stub_run, "run")
#define LIMIT_NS	(getenv("STUB_LIMIT_MS") ? \
			 atoll(getenv("STUB_LIMIT_MS")) * 1000000 : TIMEOUT_NS)

static void stub_log(const char *what, long long a, long long b)
{
	char p[PATH_MAX];
	FILE *f = fopen(stub_path(p, "log"), "a");
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	if (f) {
		fprintf(f, "%s %lld %lld %.4f\n", what, a, b,
			ts.tv_sec + ts.tv_nsec / 1e9);
		fclose(f);
	}
}

static int stub_read(const char *name, int *v)
{
	char p[PATH_MAX];
	FILE *f = fopen(stub_path(p, name), "r");
	int ok = f && fscanf(f, "%d", v) == 1;

	if (f)
		fclose(f);
	return ok ? 0 : -1;
}

/* bumping $STUB/hangup makes every earlier tty fd answer EIO, as vhangup does */
static int stub_generation;

static int stub_hung(void)
{
	int now = 0;

	stub_read("hangup", &now);
	if (now == stub_generation)
		return 0;
	errno = EIO;
	return 1;
}

static int hw_open_tty(int dev)
{
	int fd = openat(dev, "tty", O_RDWR | O_NOCTTY | O_CLOEXEC);

	stub_generation = 0;
	stub_read("hangup", &stub_generation);
	if (fd >= 0)
		stub_log("open", 0, 0);
	return fd;
}

static int hw_geometry(int fb, int *w, int *h, int *stride)
{
	int bpp;

	(void)fb;
	if (stub_read("width", w) || stub_read("height", h) ||
	    stub_read("stride", stride) || stub_read("bpp", &bpp) || bpp != 32)
		return -1;
	return 0;
}

static int hw_kd_get(int tty, int *mode)
{
	(void)tty;
	return stub_hung() ? -1 : stub_read("kdmode", mode);
}

static int hw_kd_set(int tty, int mode)
{
	char p[PATH_MAX];
	FILE *f;

	(void)tty;
	if (stub_hung())
		return -1;
	f = fopen(stub_path(p, "kdmode"), "w");
	if (!f)
		return -1;
	fprintf(f, "%d\n", mode);
	fclose(f);
	stub_log("kdset", mode, 0);
	return 0;
}

static int hw_vt_process(int tty, int *process)
{
	(void)tty;
	return stub_hung() ? -1 : stub_read("vtmode", process);
}

static ssize_t hw_write(int fb, const void *p, size_t n, off_t off)
{
	stub_log("write", off, n);
	return pwrite(fb, p, n, off);
}
