/* capture_probe.c — request text + PNG capture from the active face.
 *
 * Used as squiz's logic child: FACADE_BROKER_URI is exported. Registers
 * a blueprint, waits for the surface to paint, then fires both capture
 * requests and writes the replies under test/pewter/tmp/.
 */
#define _DEFAULT_SOURCE
#define FACADE_LOG_FILE
#include <facade/bind.h>
#include <facade/log.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int g_got_text;
static int g_got_png;
static uint32_t g_sid;
static char *g_text;
static uint32_t g_text_len;
static uint8_t *g_png;
static uint32_t g_png_len;

static char *read_file(const char *path, size_t *out_len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len < 0) {
		fclose(f);
		return NULL;
	}
	char *buf = malloc((size_t)len + 1);
	if (!buf) {
		fclose(f);
		return NULL;
	}
	size_t n = fread(buf, 1, (size_t)len, f);
	buf[n] = '\0';
	fclose(f);
	if (out_len)
		*out_len = n;
	return buf;
}

static void on_surface_ready(facade_bind_t *b, uint16_t surface_id,
                             uint8_t reason, void *ud)
{
	(void)b;
	(void)reason;
	(void)ud;
	g_sid = surface_id;
	log_info("probe: surface %u ready", surface_id);
}

static void on_capture_text(facade_bind_t *b, uint16_t surface_id,
                            const char *text, uint32_t text_len, void *ud)
{
	(void)b;
	(void)ud;
	log_info("probe: capture_text sid=%u len=%u", surface_id, text_len);
	if (text && text_len) {
		g_text = malloc(text_len + 1);
		if (g_text) {
			memcpy(g_text, text, text_len);
			g_text[text_len] = '\0';
			g_text_len = text_len;
		}
	}
	g_got_text = 1;
}

static void on_capture(facade_bind_t *b, uint16_t surface_id,
                       const uint8_t *png, uint32_t png_len, void *ud)
{
	(void)b;
	(void)ud;
	log_info("probe: capture_image sid=%u len=%u", surface_id, png_len);
	if (png && png_len) {
		g_png = malloc(png_len);
		if (g_png) {
			memcpy(g_png, png, png_len);
			g_png_len = png_len;
		}
	}
	g_got_png = 1;
}

static int write_file(const char *path, const void *data, size_t len)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	if (len)
		fwrite(data, 1, len, f);
	fclose(f);
	return 0;
}

int main(int argc, char **argv)
{
	const char *bp_path = NULL;
	const char *out_dir = "tmp";
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--blueprint") == 0 && i + 1 < argc)
			bp_path = argv[++i];
		else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			out_dir = argv[++i];
	}

	const char *uri = getenv("FACADE_BROKER_URI");
	if (!uri) {
		fprintf(stderr, "probe: FACADE_BROKER_URI not set\n");
		return 1;
	}

	char log_path[256];
	snprintf(log_path, sizeof log_path, "%s/capture_probe.log", out_dir);
	log_init(log_path);

	facade_bind_t *b = facade_bind_connect(uri);
	if (!b) {
		log_error("probe: connect %s failed", uri);
		return 1;
	}
	facade_bind_on_surface_ready(b, on_surface_ready, NULL);
	facade_bind_on_capture_text(b, on_capture_text, NULL);
	facade_bind_on_capture(b, on_capture, NULL);

	if (facade_bind_hello(b, "capture-probe", 0) != 0) {
		log_error("probe: HELLO failed");
		facade_bind_disconnect(b);
		return 1;
	}

	size_t bp_len = 0;
	char *bp = bp_path ? read_file(bp_path, &bp_len) : NULL;
	if (!bp) {
		log_error("probe: cannot read blueprint %s", bp_path ? bp_path : "(none)");
		facade_bind_disconnect(b);
		return 1;
	}
	if (facade_bind_register(b, bp) != 0) {
		log_error("probe: REGISTER failed");
		free(bp);
		facade_bind_disconnect(b);
		return 1;
	}
	free(bp);

	/* Wait for the surface, then a beat for the first paint. */
	for (int i = 0; i < 100 && !g_sid; i++)
		facade_bind_poll(b, 50);
	if (!g_sid) {
		log_error("probe: no surface");
		facade_bind_disconnect(b);
		return 1;
	}
	for (int i = 0; i < 10; i++)
		facade_bind_poll(b, 50);

	facade_bind_capture_text(b, g_sid);
	facade_bind_capture_surface(b, g_sid);
	for (int i = 0; i < 100 && !(g_got_text && g_got_png); i++)
		facade_bind_poll(b, 50);

	char path[512];
	snprintf(path, sizeof path, "%s/capture.txt", out_dir);
	if (g_text)
		write_file(path, g_text, g_text_len);
	snprintf(path, sizeof path, "%s/capture.png", out_dir);
	if (g_png)
		write_file(path, g_png, g_png_len);

	log_info("probe: done text=%u png=%u", g_text_len, g_png_len);
	int ok = (g_got_text && g_text_len > 0 && g_got_png && g_png_len > 0);

	/* squiz does not propagate the logic exit code — status file is the gate. */
	snprintf(path, sizeof path, "%s/status", out_dir);
	{
		FILE *sf = fopen(path, "w");
		if (sf) {
			fprintf(sf, "%d\n", ok ? 0 : 1);
			fclose(sf);
		}
	}

	free(g_text);
	free(g_png);
	facade_bind_disconnect(b);
	log_close();
	return ok ? 0 : 2;
}
