/* See LICENSE file for copyright and license details.
 *
 * pdwm-msg: send one request to pdwm's IPC socket and print the response.
 *
 *   pdwm-msg list_clients
 *   pdwm-msg focus window=0x1c00003
 *   pdwm-msg view tag=3
 *   pdwm-msg spawn command='st -e htop'
 *   pdwm-msg subscribe            (prints events until pdwm exits)
 *   pdwm-msg -j '{"cmd":"view","tags":5}'
 *
 * key=value pairs become JSON members: integers (decimal or 0x hex) become
 * numbers, true/false/null stay literals, anything else is a string.
 * The socket is $PDWM_SOCKET, else $XDG_RUNTIME_DIR/pdwm.sock; -s overrides.
 * Exits with 0 when pdwm answered "ok":true, 1 otherwise.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "ipc.h"

static void usage(void)
{
	fputs("usage: pdwm-msg [-s socket] command [key=value ...]\n"
	      "       pdwm-msg [-s socket] -j json\n",
	      stderr);
	exit(2);
}

static void addvalue(IpcBuf *b, const char *v)
{
	char *end;
	unsigned long long n;

	if (!strcmp(v, "true") || !strcmp(v, "false") || !strcmp(v, "null")) {
		ipc_buf_raw(b, v);
		return;
	}
	errno = 0;
	n = strtoull(v, &end, 0);
	if (*v && *v != '-' && *v != '+' && !*end && !errno) {
		ipc_buf_printf(b, "%llu", n);
		return;
	}
	ipc_buf_str(b, v);
}

static const char *sockpath(const char *opt)
{
	static char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
	const char *env = getenv("PDWM_SOCKET"), *dir = getenv("XDG_RUNTIME_DIR");

	if (opt) return opt;
	if (env && *env) return env;
	if (dir && *dir)
		snprintf(path, sizeof path, "%s/pdwm.sock", dir);
	else
		snprintf(path, sizeof path, "/tmp/pdwm-%u.sock", (unsigned int)getuid());
	return path;
}

static int writeall(int fd, const char *p, size_t n)
{
	ssize_t w;

	while (n) {
		if ((w = write(fd, p, n)) < 0) {
			if (errno == EINTR) continue;
			return -1;
		}
		p += w;
		n -= w;
	}
	return 0;
}

int main(int argc, char *argv[])
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	const char *opt = NULL, *json = NULL, *path, *eq;
	IpcBuf req = { 0 };
	char buf[4096];
	int i, fd, subscribe = 0, ok = 0, first = 1;
	ssize_t r;

	for (i = 1; i < argc && argv[i][0] == '-'; i++) {
		if (!strcmp(argv[i], "-s") && i + 1 < argc)
			opt = argv[++i];
		else if (!strcmp(argv[i], "-j") && i + 1 < argc)
			json = argv[++i];
		else
			usage();
	}
	if (json) {
		if (i != argc) usage();
		ipc_buf_raw(&req, json);
		subscribe = strstr(json, "\"subscribe\"") != NULL;
	} else {
		if (i == argc) usage();
		subscribe = !strcmp(argv[i], "subscribe");
		ipc_buf_raw(&req, "{\"cmd\":");
		ipc_buf_str(&req, argv[i++]);
		for (; i < argc; i++) {
			if (!(eq = strchr(argv[i], '=')) || eq == argv[i]) usage();
			ipc_buf_raw(&req, ",");
			ipc_buf_printf(&req, "\"%.*s\":", (int)(eq - argv[i]), argv[i]);
			addvalue(&req, eq + 1);
		}
		ipc_buf_raw(&req, "}");
	}
	ipc_buf_raw(&req, "\n");

	path = sockpath(opt);
	if (strlen(path) >= sizeof a.sun_path) {
		fprintf(stderr, "pdwm-msg: socket path too long: %s\n", path);
		return 1;
	}
	strcpy(a.sun_path, path);
	if ((fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0 ||
	    connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
		fprintf(stderr, "pdwm-msg: cannot connect to %s: %s\n", path, strerror(errno));
		return 1;
	}
	if (writeall(fd, req.p, req.len) < 0) {
		fprintf(stderr, "pdwm-msg: write: %s\n", strerror(errno));
		return 1;
	}
	ipc_buf_free(&req);
	if (!subscribe) shutdown(fd, SHUT_WR);
	while ((r = read(fd, buf, sizeof buf)) > 0 || (r < 0 && errno == EINTR)) {
		if (r < 0) continue;
		if (first) {
			ok = !strncmp(buf, "{\"ok\":true", r < 10 ? (size_t)r : 10);
			first = 0;
		}
		fwrite(buf, 1, r, stdout);
		fflush(stdout);
		if (!subscribe && memchr(buf, '\n', r)) break;
	}
	close(fd);
	return ok ? 0 : 1;
}
