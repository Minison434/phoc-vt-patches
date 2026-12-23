/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Minison434
 *
 * Test driver for the output-restore retry block of wlroots drm.c.
 *
 * The block between the restore-begin and restore-end markers in drm.c is
 * pasted in via RESTORE_BLOCK (see restore_retry_test.sh). Everything around
 * it is a minimal stub: structs, logger, output and DRM commit. The event
 * loop is real libwayland.
 *
 * Usage: restore_retry_stub <scenario>
 */

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wayland-util.h>

/* ---- stubs for wlroots types and helpers ---- */

enum wlr_log_importance { WLR_SILENT, WLR_ERROR, WLR_INFO, WLR_DEBUG };
enum { DRM_MODE_DISCONNECTED = 0, DRM_MODE_CONNECTED = 1 };

struct wlr_output_state {
	bool allow_reconfiguration;
	bool enabled;
};

struct wlr_output {
	bool enabled;
	bool frame_pending;
};

struct wlr_session {
	bool active;
	struct wl_event_loop *event_loop;
};

struct wlr_drm_backend {
	struct wlr_session *session;
	struct wl_list connectors;

	struct wl_event_source *restore_timer;
	int restore_attempts;
	struct timespec restore_start;
	int last_commit_errno;
};

struct wlr_drm_connector {
	struct wlr_output output;
	struct wlr_drm_backend *backend;
	char name[24];
	int status;
	void *lease;
	bool restore_planes;
	bool restore_pending;
	struct wl_list link;
};

static void
wlr_log(enum wlr_log_importance importance, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	printf("  log[%d]: ", importance);
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
}

#define wlr_drm_conn_log(conn, verb, fmt, ...) \
	wlr_log(verb, "connector %s: " fmt, (conn)->name, ##__VA_ARGS__)

static void
wlr_output_state_init(struct wlr_output_state *state) {
	memset(state, 0, sizeof(*state));
}

static void
wlr_output_state_set_enabled(struct wlr_output_state *state, bool enabled) {
	state->enabled = enabled;
}

static void
wlr_output_state_finish(struct wlr_output_state *state) {
	(void)state;
}

/* Counters and scripted DRM failures */
static int g_fail_left;
static int g_fail_errno;
static int g_commit_calls;
static int g_destroy_calls;
static int g_scan_calls;
static double g_destroy_ms;
static struct wlr_drm_connector *g_conn;

static double
mono_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static double
start_ms(const struct wlr_drm_backend *drm) {
	return drm->restore_start.tv_sec * 1000.0 + drm->restore_start.tv_nsec / 1e6;
}

static void
wlr_output_destroy(struct wlr_output *output) {
	(void)output;
	g_destroy_calls++;
	g_destroy_ms = mono_ms() - start_ms(g_conn->backend);
	g_conn->status = DRM_MODE_DISCONNECTED;
}

static void
scan_drm_connectors(struct wlr_drm_backend *drm, void *event) {
	(void)drm;
	(void)event;
	g_scan_calls++;
}

static bool
drm_connector_commit_state(struct wlr_drm_connector *conn,
		const struct wlr_output_state *state, bool test_only) {
	(void)state;
	(void)test_only;
	g_commit_calls++;
	if (g_fail_left > 0) {
		g_fail_left--;
		conn->backend->last_commit_errno = g_fail_errno;
		return false;
	}
	conn->backend->last_commit_errno = 0;
	return true;
}

/* ---- the code under test ---- */

/* declared in backend/drm/drm.h in the real build */
void cancel_drm_restore(struct wlr_drm_backend *drm);

#include RESTORE_BLOCK

/* ---- harness ---- */

static int g_checks;
static int g_bad;

#define CHECK(cond, msg) \
	do { \
		g_checks++; \
		if (!(cond)) { \
			g_bad++; \
			printf("  FAIL line %d: %s (%s)\n", __LINE__, msg, #cond); \
		} \
	} while (0)

static struct wlr_drm_backend g_drm;
static struct wlr_drm_connector g_c;
static struct wlr_session g_sess;
static struct wl_event_loop *g_loop;

static void
setup(bool enabled, int fail, int err) {
	memset(&g_drm, 0, sizeof(g_drm));
	memset(&g_c, 0, sizeof(g_c));
	memset(&g_sess, 0, sizeof(g_sess));

	g_loop = wl_event_loop_create();
	g_sess.active = true;
	g_sess.event_loop = g_loop;
	g_drm.session = &g_sess;
	wl_list_init(&g_drm.connectors);

	g_c.backend = &g_drm;
	g_c.status = DRM_MODE_CONNECTED;
	g_c.lease = NULL;
	g_c.output.enabled = enabled;
	snprintf(g_c.name, sizeof(g_c.name), "DP-1");
	wl_list_insert(&g_drm.connectors, &g_c.link);
	g_conn = &g_c;

	g_fail_left = fail;
	g_fail_errno = err;
	g_commit_calls = 0;
	g_destroy_calls = 0;
	g_scan_calls = 0;
	g_destroy_ms = -1;
}

static void
teardown(void) {
	wl_event_loop_destroy(g_loop);
	g_loop = NULL;
}

/* Dispatch the loop until the retry timer is gone or the limit is hit */
static void
run_until_idle(double limit_ms) {
	double t0 = mono_ms();
	while (g_drm.restore_timer != NULL && mono_ms() - t0 < limit_ms) {
		wl_event_loop_dispatch(g_loop, 5);
	}
}

static void
dispatch_for(double ms) {
	double t0 = mono_ms();
	while (mono_ms() - t0 < ms) {
		wl_event_loop_dispatch(g_loop, 5);
	}
}

static void
sc_success_first(void) {
	setup(true, 0, EACCES);
	restore_drm_connectors(&g_drm);
	CHECK(g_drm.restore_attempts == 1, "one attempt");
	CHECK(g_drm.restore_timer == NULL, "no timer");
	CHECK(g_commit_calls == 1, "one commit");
	CHECK(g_destroy_calls == 0, "output kept");
	CHECK(g_c.output.frame_pending == true, "frame_pending = enabled");
	CHECK(!g_c.restore_pending, "not pending");
	teardown();
}

static void
sc_retry_eacces_5(void) {
	setup(true, 5, EACCES);
	restore_drm_connectors(&g_drm);
	run_until_idle(5000);
	CHECK(g_drm.restore_attempts == 6, "success on 6th attempt");
	CHECK(g_commit_calls == 6, "six commits");
	CHECK(g_drm.restore_timer == NULL, "timer removed after success");
	CHECK(g_destroy_calls == 0, "output not destroyed");
	CHECK(g_c.status == DRM_MODE_CONNECTED, "still connected");
	CHECK(g_c.output.frame_pending == true, "frame_pending = enabled");
	CHECK(!g_c.restore_pending, "not pending");
	teardown();
}

static void
sc_retry_eperm_2(void) {
	setup(true, 2, EPERM);
	restore_drm_connectors(&g_drm);
	run_until_idle(5000);
	CHECK(g_drm.restore_attempts == 3, "success on 3rd attempt");
	CHECK(g_destroy_calls == 0, "output not destroyed");
	CHECK(g_drm.restore_timer == NULL, "timer removed after success");
	teardown();
}

static void
sc_always_eacces(void) {
	setup(true, 1000000, EACCES);
	restore_drm_connectors(&g_drm);
	run_until_idle(10000);
	CHECK(g_destroy_calls == 1, "output destroyed after timeout");
	CHECK(g_destroy_ms >= 3000, "not destroyed before 3000 ms");
	CHECK(g_destroy_ms < 3500, "destroyed close to 3000 ms");
	CHECK(g_drm.restore_attempts >= 2, "retried at least once");
	CHECK(g_scan_calls == 1, "rescan after destroy");
	CHECK(g_drm.restore_timer == NULL, "timer removed");
	CHECK(!g_c.restore_pending, "not pending");
	printf("  attempts=%d destroyed at %.0f ms\n", g_drm.restore_attempts, g_destroy_ms);
	teardown();
}

static void
sc_einval(void) {
	setup(true, 1000, EINVAL);
	restore_drm_connectors(&g_drm);
	CHECK(g_drm.restore_attempts == 1, "no retry on EINVAL");
	CHECK(g_destroy_calls == 1, "output destroyed at once");
	CHECK(g_scan_calls == 1, "rescan after destroy");
	CHECK(g_drm.restore_timer == NULL, "no timer");
	CHECK(!g_c.restore_pending, "not pending");
	teardown();
}

static void
sc_pause_cancel(void) {
	setup(true, 1000000, EACCES);
	restore_drm_connectors(&g_drm);
	CHECK(g_drm.restore_timer != NULL, "timer armed after EACCES");
	CHECK(g_c.restore_pending, "pending after EACCES");

	/* what handle_session_active() does on pause */
	cancel_drm_restore(&g_drm);
	CHECK(g_drm.restore_timer == NULL, "timer removed on pause");
	CHECK(!g_c.restore_pending, "pending cleared on pause");

	dispatch_for(200);
	CHECK(g_drm.restore_attempts == 1, "no attempts after pause");
	CHECK(g_commit_calls == 1, "no commits after pause");
	CHECK(g_destroy_calls == 0, "output kept on pause");
	CHECK(g_c.output.frame_pending == true, "frame_pending kept on pause");
	teardown();
}

static void
sc_inactive_callback(void) {
	setup(true, 1000000, EACCES);
	restore_drm_connectors(&g_drm);
	CHECK(g_drm.restore_timer != NULL, "timer armed after EACCES");

	g_sess.active = false;
	run_until_idle(500);
	CHECK(g_drm.restore_timer == NULL, "callback cancels when inactive");
	CHECK(g_drm.restore_attempts == 1, "no attempt when inactive");
	CHECK(g_commit_calls == 1, "no commit when inactive");
	CHECK(g_destroy_calls == 0, "output kept when inactive");
	CHECK(!g_c.restore_pending, "not pending when inactive");
	teardown();
}

static void
sc_disabled_output(void) {
	setup(false, 2, EACCES);
	restore_drm_connectors(&g_drm);
	run_until_idle(5000);
	CHECK(g_drm.restore_attempts == 3, "success on 3rd attempt");
	CHECK(g_c.output.frame_pending == false, "disabled output: frame_pending = false");
	CHECK(g_destroy_calls == 0, "output not destroyed");
	CHECK(g_drm.restore_timer == NULL, "timer removed");
	teardown();
}

struct scenario {
	const char *name;
	void (*fn)(void);
};

static const struct scenario scenarios[] = {
	{ "success_first", sc_success_first },
	{ "retry_eacces_5", sc_retry_eacces_5 },
	{ "retry_eperm_2", sc_retry_eperm_2 },
	{ "always_eacces", sc_always_eacces },
	{ "einval", sc_einval },
	{ "pause_cancel", sc_pause_cancel },
	{ "inactive_callback", sc_inactive_callback },
	{ "disabled_output", sc_disabled_output },
};

int
main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "usage: %s <scenario>\n", argv[0]);
		return 2;
	}
	for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); i++) {
		if (strcmp(scenarios[i].name, argv[1]) == 0) {
			int before = g_bad;
			scenarios[i].fn();
			if (g_bad == before) {
				printf("ok %s\n", argv[1]);
				return 0;
			}
			printf("FAIL %s\n", argv[1]);
			return 1;
		}
	}
	fprintf(stderr, "unknown scenario %s\n", argv[1]);
	return 2;
}
