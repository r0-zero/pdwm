/* See LICENSE file for copyright and license details.
 *
 * Unit tests for ipc.c: the request parser and the socket loop, driven
 * without an X server. Run with: make test-ipc
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "../ipc.h"

static int failures;

#define CHECK(c)                                                                   \
	do {                                                                       \
		if (!(c)) {                                                        \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
			failures++;                                                \
		}                                                                  \
	} while (0)

static char path[108];

/* echoes cmd back; "sub" subscribes, "event" broadcasts an event */
static void handler(int conn, const IpcMsg *m, IpcBuf *out)
{
	const char *cmd = ipc_getstr(m, "cmd");
	IpcBuf ev = { 0 };
	double n;

	if (!strcmp(cmd, "sub")) {
		ipc_subscribe(conn);
	} else if (!strcmp(cmd, "event")) {
		ipc_buf_raw(&ev, "{\"event\":\"test\"}");
		ipc_broadcast(&ev);
		ipc_buf_free(&ev);
	} else if (!strcmp(cmd, "silent")) {
		return;
	}
	ipc_buf_raw(out, "{\"ok\":true,\"cmd\":");
	ipc_buf_str(out, cmd);
	if (ipc_getnum(m, "n", &n)) ipc_buf_printf(out, ",\"n\":%g", n);
	ipc_buf_raw(out, "}");
}

static void test_parse(void)
{
	static IpcMsg m;
	const char *err;
	double n;

	CHECK(ipc_parse("{}", &m, &err) == 0 && m.n == 0);
	/* inf, nan and numbers past 32 bits never reach an integer cast */
	CHECK(ipc_parse("{\"monitor\":-inf}", &m, &err) == -1);
	CHECK(ipc_parse("{\"monitor\":-nan}", &m, &err) == -1);
	CHECK(ipc_parse("{\"window\":1e999}", &m, &err) == -1);
	CHECK(ipc_parse("{\"window\":4294967296}", &m, &err) == -1);
	CHECK(ipc_parse("{\"window\":4294967295}", &m, &err) == 0);
	CHECK(ipc_parse("{\"timeout\":-1.5}", &m, &err) == 0);
	CHECK(ipc_parse(" { \"cmd\" : \"view\", \"tag\": 3 , \"x\":true,\"y\":null} ", &m,
			&err) == 0);
	CHECK(m.n == 4);
	CHECK(!strcmp(ipc_getstr(&m, "cmd"), "view"));
	CHECK(ipc_getnum(&m, "tag", &n) && n == 3);
	CHECK(ipc_getbool(&m, "x", 0) == 1);
	CHECK(ipc_get(&m, "y")->type == IpcNull);
	CHECK(ipc_getstr(&m, "tag") == NULL);
	CHECK(ipc_getbool(&m, "missing", 7) == 7);

	CHECK(ipc_parse("{\"s\":\"a\\\"b\\\\c\\n\\u00e7\\ud83d\\ude00\"}", &m, &err) == 0);
	CHECK(!strcmp(ipc_getstr(&m, "s"), "a\"b\\c\n\xc3\xa7\xf0\x9f\x98\x80"));
	CHECK(ipc_parse("{\"w\":-1.5e2}", &m, &err) == 0);
	CHECK(ipc_getnum(&m, "w", &n) && n == -150);

	CHECK(ipc_parse("", &m, &err) < 0);
	CHECK(ipc_parse("[1]", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":1} x", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":1,}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\" 1}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":\"unterminated}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":\"\\u0000\"}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":\"\\udc00\"}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":[1,2]}", &m, &err) < 0 && strstr(err, "nested"));
	CHECK(ipc_parse("{\"a\":tru}", &m, &err) < 0);
	CHECK(ipc_parse("{\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\":1}", &m, &err) < 0);
	CHECK(ipc_parse("{\"a\":1,\"b\":1,\"c\":1,\"d\":1,\"e\":1,\"f\":1,\"g\":1,\"h\":1,"
			"\"i\":1,\"j\":1,\"k\":1,\"l\":1,\"m\":1,\"n\":1,\"o\":1,\"p\":1,"
			"\"q\":1}",
			&m, &err) < 0 &&
	      strstr(err, "too many"));
}

static void test_escape(void)
{
	IpcBuf b = { 0 };

	ipc_buf_str(&b, "a\"b\\c\nd\x01");
	CHECK(!strcmp(b.p, "\"a\\\"b\\\\c\\nd\\u0001\""));
	ipc_buf_error(&b, "bad \"x\"");
	CHECK(!strcmp(b.p, "{\"ok\":false,\"error\":\"bad \\\"x\\\"\"}"));
	ipc_buf_free(&b);
}

/* runs the server side until nothing is ready */
static void pump(void)
{
	struct pollfd fds[IPC_MAXCONN + 1];
	int n, i;

	for (i = 0; i < 20; i++) {
		n = ipc_fill(fds, IPC_MAXCONN + 1);
		if (poll(fds, n, 20) <= 0) return;
		ipc_dispatch(fds, n);
	}
}

static int client(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);

	strcpy(a.sun_path, path);
	if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
		close(fd);
		return -1;
	}
	fcntl(fd, F_SETFL, O_NONBLOCK);
	pump(); /* accept */
	return fd;
}

static void say(int fd, const char *s)
{
	CHECK(write(fd, s, strlen(s)) == (ssize_t)strlen(s));
	pump();
}

static char *hear(int fd)
{
	static char buf[16384];
	ssize_t r = read(fd, buf, sizeof buf - 1);

	buf[r > 0 ? r : 0] = '\0';
	return buf;
}

static void test_socket(void)
{
	struct stat st;
	char *big;
	int a, b;

	snprintf(path, sizeof path, "/tmp/pdwm-test-%d.sock", (int)getpid());
	CHECK(ipc_init(path, handler) == 0);
	CHECK(!strcmp(ipc_path(), path));
	CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600);

	/* a second pdwm must not steal a live socket */
	CHECK(ipc_init(path, handler) < 0 && errno == EADDRINUSE);

	a = client();
	CHECK(a >= 0);
	say(a, "{\"cmd\":\"one\"}\n{\"cmd\":\"two\",\"n\":5}\n");
	CHECK(!strcmp(hear(a), "{\"ok\":true,\"cmd\":\"one\"}\n"
			       "{\"ok\":true,\"cmd\":\"two\",\"n\":5}\n"));

	/* a request split over two writes */
	say(a, "{\"cmd\":");
	CHECK(!strcmp(hear(a), ""));
	say(a, "\"three\"}\n");
	CHECK(!strcmp(hear(a), "{\"ok\":true,\"cmd\":\"three\"}\n"));

	say(a, "nope\n{\"x\":1}\n{\"cmd\":\"silent\"}\n");
	CHECK(!strcmp(hear(a), "{\"ok\":false,\"error\":\"invalid JSON\"}\n"
			       "{\"ok\":false,\"error\":\"missing string member \\\"cmd\\\"\"}\n"
			       "{\"ok\":false,\"error\":\"no response\"}\n"));

	/* events only reach subscribers */
	b = client();
	CHECK(!ipc_has_subscribers());
	say(b, "{\"cmd\":\"sub\"}\n");
	CHECK(!strcmp(hear(b), "{\"ok\":true,\"cmd\":\"sub\"}\n"));
	CHECK(ipc_has_subscribers());
	say(a, "{\"cmd\":\"event\"}\n");
	CHECK(!strcmp(hear(a), "{\"ok\":true,\"cmd\":\"event\"}\n"));
	CHECK(!strcmp(hear(b), "{\"event\":\"test\"}\n"));

	/* a subscriber that hangs up is dropped */
	close(b);
	pump();
	CHECK(!ipc_has_subscribers());

	/* an endless line is refused and the connection closed */
	big = malloc(IPC_LINEMAX + 10);
	memset(big, 'x', IPC_LINEMAX + 9);
	big[IPC_LINEMAX + 9] = '\0';
	CHECK(write(a, big, IPC_LINEMAX + 9) > 0);
	pump();
	CHECK(strstr(hear(a), "too long") != NULL);
	pump();
	{
		ssize_t r = read(a, big, 10);
		CHECK(r == 0 || (r < 0 && errno == ECONNRESET));
		if (!(r == 0 || (r < 0 && errno == ECONNRESET)))
			fprintf(stderr, "  read=%zd errno=%s\n", r, strerror(errno));
	}
	free(big);
	close(a);

	ipc_cleanup();
	CHECK(ipc_path() == NULL);
	CHECK(access(path, F_OK) < 0);

	/* a stale socket file left by a crashed pdwm is replaced */
	CHECK(ipc_init(path, handler) == 0);
	ipc_cleanup();
	b = socket(AF_UNIX, SOCK_STREAM, 0);
	{
		struct sockaddr_un sa = { .sun_family = AF_UNIX };
		strcpy(sa.sun_path, path);
		CHECK(bind(b, (struct sockaddr *)&sa, sizeof sa) == 0);
	}
	close(b); /* file stays, nobody listens */
	CHECK(access(path, F_OK) == 0);
	CHECK(ipc_init(path, handler) == 0);
	a = client();
	CHECK(a >= 0);
	say(a, "{\"cmd\":\"ok\"}\n");
	CHECK(!strcmp(hear(a), "{\"ok\":true,\"cmd\":\"ok\"}\n"));
	close(a);
	ipc_cleanup();
}

static void test_too_many(void)
{
	int fds[IPC_MAXCONN + 1], i, extra;
	char c;

	snprintf(path, sizeof path, "/tmp/pdwm-test-%d.sock", (int)getpid());
	CHECK(ipc_init(path, handler) == 0);
	for (i = 0; i < IPC_MAXCONN; i++) CHECK((fds[i] = client()) >= 0);
	extra = client();
	pump();
	CHECK(extra < 0 || read(extra, &c, 1) == 0);
	say(fds[0], "{\"cmd\":\"still\"}\n");
	CHECK(!strcmp(hear(fds[0]), "{\"ok\":true,\"cmd\":\"still\"}\n"));
	for (i = 0; i < IPC_MAXCONN; i++) close(fds[i]);
	if (extra >= 0) close(extra);
	ipc_cleanup();
}

int main(void)
{
	test_parse();
	test_escape();
	test_socket();
	test_too_many();
	printf("test_ipc: %s\n", failures ? "FAIL" : "ok");
	return failures ? 1 : 0;
}
