/* See LICENSE file for copyright and license details.
 *
 * A stand-in for pdwm's IPC socket, for tests/test_layout.sh. It serves
 * list_monitors and list_clients from a file (line 1 and line 2: whole
 * response objects; line 3, when there, answers list_places), answers every other request with ok, and appends each
 * request to a log as "cmd key=value ...". A "place" whose class is "fail"
 * gets an error, like a full placement table would.
 *
 *   fake-pdwm <socket> <responses-file> <log-file>
 */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ipc.h"

static char monitors[IPC_OUTMAX], clients[IPC_OUTMAX], places[IPC_OUTMAX];
static FILE *logf;
static volatile sig_atomic_t running = 1;
static unsigned int nextid = 1;

static void onterm(int sig)
{
	running = 0;
}

static void logmsg(const IpcMsg *m)
{
	int i;

	fputs(ipc_getstr(m, "cmd"), logf);
	for (i = 0; i < m->n; i++) {
		const IpcField *f = &m->f[i];
		if (!strcmp(f->key, "cmd")) continue;
		fprintf(logf, " %s=", f->key);
		if (f->type == IpcStr)
			fputs(f->str, logf);
		else if (f->type == IpcBool)
			fputs(f->num ? "true" : "false", logf);
		else if (f->type == IpcNum)
			fprintf(logf, "%g", f->num);
		else
			fputs("null", logf);
	}
	fputc('\n', logf);
	fflush(logf);
}

static void handle(int conn, const IpcMsg *m, IpcBuf *out)
{
	const char *cmd = ipc_getstr(m, "cmd"), *class;

	if (!strcmp(cmd, "list_monitors")) {
		ipc_buf_raw(out, monitors);
		return;
	}
	if (!strcmp(cmd, "list_clients")) {
		ipc_buf_raw(out, clients);
		return;
	}
	if (!strcmp(cmd, "list_places")) {
		ipc_buf_raw(out, *places ? places : "{\"ok\":true,\"places\":[]}");
		return;
	}
	logmsg(m);
	if (!strcmp(cmd, "place")) {
		class = ipc_getstr(m, "class");
		if (class && !strcmp(class, "fail"))
			ipc_buf_error(out, "too many waiting placements");
		else
			ipc_buf_printf(out, "{\"ok\":true,\"id\":%u}", nextid++);
		return;
	}
	ipc_buf_raw(out, "{\"ok\":true}");
}

static void readline(FILE *f, char *buf, size_t n)
{
	if (!fgets(buf, n, f)) buf[0] = '\0';
	buf[strcspn(buf, "\n")] = '\0';
}

int main(int argc, char *argv[])
{
	struct pollfd fds[IPC_MAXCONN + 1];
	struct sigaction sa = { .sa_handler = onterm };
	FILE *f;
	int n;

	if (argc != 4) return 2;
	if (!(f = fopen(argv[2], "r"))) return 1;
	readline(f, monitors, sizeof monitors);
	readline(f, clients, sizeof clients);
	readline(f, places, sizeof places);
	fclose(f);
	if (!(logf = fopen(argv[3], "a"))) return 1;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	if (ipc_init(argv[1], handle) < 0) {
		perror("fake-pdwm");
		return 1;
	}
	while (running) {
		n = ipc_fill(fds, IPC_MAXCONN + 1);
		if (poll(fds, n, -1) < 0) {
			if (errno == EINTR) continue;
			break;
		}
		ipc_dispatch(fds, n);
	}
	ipc_cleanup();
	return 0;
}
