/* See LICENSE file for copyright and license details. */
#define _GNU_SOURCE /* accept4, struct ucred */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "ipc.h"

typedef struct {
	int fd;
	int subscribed;
	char in[IPC_LINEMAX];
	size_t inlen;
	IpcBuf out;
} IpcConn;

static int listenfd = -1;
static char sockpath[sizeof(((struct sockaddr_un *)0)->sun_path)];
static IpcConn conns[IPC_MAXCONN];
static int nconn;
static IpcHandler handler;

/* ---- output buffers ---- */

static void buf_add(IpcBuf *b, const char *s, size_t n)
{
	char *p;
	size_t cap;

	if (b->len + n + 1 > b->cap) {
		cap = b->cap ? b->cap : 256;
		while (cap < b->len + n + 1) cap *= 2;
		if (!(p = realloc(b->p, cap))) return;
		b->p = p;
		b->cap = cap;
	}
	memcpy(b->p + b->len, s, n);
	b->len += n;
	b->p[b->len] = '\0';
}

void ipc_buf_free(IpcBuf *b)
{
	free(b->p);
	b->p = NULL;
	b->len = b->cap = 0;
}

void ipc_buf_clear(IpcBuf *b)
{
	b->len = 0;
	if (b->p) b->p[0] = '\0';
}

void ipc_buf_raw(IpcBuf *b, const char *s)
{
	buf_add(b, s, strlen(s));
}

void ipc_buf_printf(IpcBuf *b, const char *fmt, ...)
{
	char tmp[512];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(tmp, sizeof tmp, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	buf_add(b, tmp, (size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

void ipc_buf_str(IpcBuf *b, const char *s)
{
	const unsigned char *p = (const unsigned char *)(s ? s : "");
	char esc[8];

	buf_add(b, "\"", 1);
	for (; *p; p++) {
		switch (*p) {
		case '"': buf_add(b, "\\\"", 2); break;
		case '\\': buf_add(b, "\\\\", 2); break;
		case '\n': buf_add(b, "\\n", 2); break;
		case '\r': buf_add(b, "\\r", 2); break;
		case '\t': buf_add(b, "\\t", 2); break;
		default:
			if (*p < 0x20) {
				snprintf(esc, sizeof esc, "\\u%04x", *p);
				buf_add(b, esc, 6);
			} else {
				buf_add(b, (const char *)p, 1);
			}
		}
	}
	buf_add(b, "\"", 1);
}

void ipc_buf_error(IpcBuf *b, const char *msg)
{
	ipc_buf_clear(b);
	ipc_buf_raw(b, "{\"ok\":false,\"error\":");
	ipc_buf_str(b, msg);
	ipc_buf_raw(b, "}");
}

/* ---- request parser: one flat JSON object ---- */

static const char *skipws(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
	return p;
}

static int hexval(const char *p, unsigned int *out)
{
	unsigned int v = 0;
	int i;

	for (i = 0; i < 4; i++) {
		v <<= 4;
		if (p[i] >= '0' && p[i] <= '9')
			v |= p[i] - '0';
		else if (p[i] >= 'a' && p[i] <= 'f')
			v |= p[i] - 'a' + 10;
		else if (p[i] >= 'A' && p[i] <= 'F')
			v |= p[i] - 'A' + 10;
		else
			return -1;
	}
	*out = v;
	return 0;
}

static size_t utf8put(char *d, unsigned int cp)
{
	if (cp < 0x80) {
		d[0] = cp;
		return 1;
	} else if (cp < 0x800) {
		d[0] = 0xc0 | (cp >> 6);
		d[1] = 0x80 | (cp & 0x3f);
		return 2;
	} else if (cp < 0x10000) {
		d[0] = 0xe0 | (cp >> 12);
		d[1] = 0x80 | ((cp >> 6) & 0x3f);
		d[2] = 0x80 | (cp & 0x3f);
		return 3;
	}
	d[0] = 0xf0 | (cp >> 18);
	d[1] = 0x80 | ((cp >> 12) & 0x3f);
	d[2] = 0x80 | ((cp >> 6) & 0x3f);
	d[3] = 0x80 | (cp & 0x3f);
	return 4;
}

/* Decodes the string starting after the opening quote into d (at most dmax
 * bytes including the NUL). Returns the position after the closing quote. */
static const char *parsestr(const char *p, char *d, size_t dmax, size_t *used)
{
	unsigned int cp, lo;
	size_t n = 0;

	for (;;) {
		if (n + 5 > dmax) return NULL;
		if (*p == '"') break;
		if ((unsigned char)*p < 0x20) return NULL;
		if (*p != '\\') {
			d[n++] = *p++;
			continue;
		}
		p++;
		switch (*p) {
		case '"': d[n++] = '"'; break;
		case '\\': d[n++] = '\\'; break;
		case '/': d[n++] = '/'; break;
		case 'b': d[n++] = '\b'; break;
		case 'f': d[n++] = '\f'; break;
		case 'n': d[n++] = '\n'; break;
		case 'r': d[n++] = '\r'; break;
		case 't': d[n++] = '\t'; break;
		case 'u':
			if (hexval(p + 1, &cp) < 0) return NULL;
			p += 4;
			if (cp >= 0xd800 && cp < 0xdc00) {
				if (p[1] != '\\' || p[2] != 'u' || hexval(p + 3, &lo) < 0 ||
				    lo < 0xdc00 || lo >= 0xe000)
					return NULL;
				cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
				p += 6;
			} else if (cp >= 0xdc00 && cp < 0xe000) {
				return NULL;
			}
			if (cp == 0) return NULL; /* would truncate the string */
			n += utf8put(d + n, cp);
			break;
		default: return NULL;
		}
		p++;
	}
	d[n++] = '\0';
	*used = n;
	return p + 1;
}

int ipc_parse(const char *line, IpcMsg *m, const char **err)
{
	const char *p = skipws(line);
	char key[IPC_KEYMAX + 8], *end;
	size_t used, off = 0;
	IpcField *f;

	m->n = 0;
	*err = "invalid JSON";
	if (*p++ != '{') return -1;
	p = skipws(p);
	if (*p == '}') goto done;
	for (;;) {
		if (*p++ != '"') return -1;
		if (!(p = parsestr(p, key, sizeof key, &used))) return -1;
		if (used > IPC_KEYMAX) {
			*err = "member name too long";
			return -1;
		}
		p = skipws(p);
		if (*p++ != ':') return -1;
		p = skipws(p);
		if (m->n == IPC_MAXFIELDS) {
			*err = "too many members";
			return -1;
		}
		f = &m->f[m->n++];
		memcpy(f->key, key, used);
		f->str = NULL;
		f->num = 0;
		if (*p == '"') {
			p = parsestr(p + 1, m->strings + off, sizeof m->strings - off, &used);
			if (!p) return -1;
			f->type = IpcStr;
			f->str = m->strings + off;
			off += used;
		} else if (!strncmp(p, "true", 4)) {
			f->type = IpcBool;
			f->num = 1;
			p += 4;
		} else if (!strncmp(p, "false", 5)) {
			f->type = IpcBool;
			p += 5;
		} else if (!strncmp(p, "null", 4)) {
			f->type = IpcNull;
			p += 4;
		} else if (*p == '-' || (*p >= '0' && *p <= '9')) {
			f->type = IpcNum;
			f->num = strtod(p, &end);
			if (end == p) return -1;
			/* JSON has no inf or nan (strtod reads "-inf"), and no id or index here
			 * needs more than 32 bits: a bigger number can't be cast to int safely */
			if (!isfinite(f->num) || f->num > 4294967295.0 || f->num < -4294967295.0) {
				*err = "number out of range";
				return -1;
			}
			p = end;
		} else if (*p == '[' || *p == '{') {
			*err = "nested arrays and objects are not supported";
			return -1;
		} else {
			return -1;
		}
		p = skipws(p);
		if (*p == ',') {
			p = skipws(p + 1);
			continue;
		}
		if (*p != '}') return -1;
		break;
	}
done:
	if (*skipws(p + 1) != '\0') return -1;
	*err = NULL;
	return 0;
}

const IpcField *ipc_get(const IpcMsg *m, const char *key)
{
	int i;

	for (i = 0; i < m->n; i++)
		if (!strcmp(m->f[i].key, key)) return &m->f[i];
	return NULL;
}

const char *ipc_getstr(const IpcMsg *m, const char *key)
{
	const IpcField *f = ipc_get(m, key);
	return f && f->type == IpcStr ? f->str : NULL;
}

int ipc_getnum(const IpcMsg *m, const char *key, double *out)
{
	const IpcField *f = ipc_get(m, key);

	if (!f || f->type != IpcNum) return 0;
	*out = f->num;
	return 1;
}

int ipc_getbool(const IpcMsg *m, const char *key, int def)
{
	const IpcField *f = ipc_get(m, key);
	return f && f->type == IpcBool ? (int)f->num : def;
}

/* ---- connections ---- */

static IpcConn *conn_byfd(int fd)
{
	int i;

	for (i = 0; i < nconn; i++)
		if (conns[i].fd == fd) return &conns[i];
	return NULL;
}

static void conn_close(IpcConn *c)
{
	close(c->fd);
	ipc_buf_free(&c->out);
	*c = conns[--nconn];
	memset(&conns[nconn], 0, sizeof conns[nconn]);
}

/* Returns -1 when the connection had to be closed. */
static int conn_flush(IpcConn *c)
{
	ssize_t w;

	while (c->out.len) {
		w = send(c->fd, c->out.p, c->out.len, MSG_NOSIGNAL | MSG_DONTWAIT);
		if (w < 0) {
			if (errno == EINTR) continue;
			if (errno == EAGAIN || errno == EWOULDBLOCK) break;
			conn_close(c);
			return -1;
		}
		memmove(c->out.p, c->out.p + w, c->out.len - w);
		c->out.len -= w;
	}
	if (c->out.len > IPC_OUTMAX) { /* a client that never reads */
		conn_close(c);
		return -1;
	}
	return 0;
}

static void conn_queue(IpcConn *c, const IpcBuf *line)
{
	buf_add(&c->out, line->p ? line->p : "", line->len);
	buf_add(&c->out, "\n", 1);
}

static void conn_request(IpcConn *c, const char *line)
{
	static IpcMsg m;
	IpcBuf out = { 0 };
	const char *err;
	int fd = c->fd;

	if (ipc_parse(line, &m, &err) < 0)
		ipc_buf_error(&out, err);
	else if (!ipc_getstr(&m, "cmd"))
		ipc_buf_error(&out, "missing string member \"cmd\"");
	else
		handler(fd, &m, &out);
	if (!out.len) ipc_buf_error(&out, "no response");
	/* events sent by the handler may have closed connections */
	if ((c = conn_byfd(fd))) conn_queue(c, &out);
	ipc_buf_free(&out);
}

static void conn_read(IpcConn *c)
{
	char *nl;
	size_t off = 0, next;
	ssize_t r;
	int fd = c->fd;
	IpcBuf err = { 0 };

	r = recv(fd, c->in + c->inlen, sizeof c->in - c->inlen - 1, MSG_DONTWAIT);
	if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
		conn_close(c);
		return;
	}
	if (r < 0) return;
	c->inlen += r;
	c->in[c->inlen] = '\0';
	/* conns[] may be reordered by the handler, so keep offsets, not pointers */
	while ((nl = memchr(c->in + off, '\n', c->inlen - off))) {
		*nl = '\0';
		next = nl - c->in + 1;
		if (c->in[off]) conn_request(c, c->in + off);
		if (!(c = conn_byfd(fd))) return;
		off = next;
	}
	c->inlen -= off;
	memmove(c->in, c->in + off, c->inlen);
	if (c->inlen == sizeof c->in - 1) {
		ipc_buf_error(&err, "request line too long");
		conn_queue(c, &err);
		ipc_buf_free(&err);
		if (conn_flush(c) == 0) conn_close(c);
		return;
	}
	conn_flush(c);
}

static void conn_accept(void)
{
	struct ucred cred;
	socklen_t len = sizeof cred;
	int fd;

	while ((fd = accept4(listenfd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK)) >= 0) {
		if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0 ||
		    cred.uid != getuid() || nconn == IPC_MAXCONN) {
			close(fd);
			continue;
		}
		memset(&conns[nconn], 0, sizeof conns[nconn]);
		conns[nconn++].fd = fd;
	}
}

/* ---- public ---- */

int ipc_init(const char *path, IpcHandler h)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	mode_t old;
	int fd, saved;

	if (strlen(path) >= sizeof a.sun_path) {
		errno = ENAMETOOLONG;
		return -1;
	}
	strcpy(a.sun_path, path);
	/* a live listener means another pdwm (on another display) owns the path */
	if ((fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) return -1;
	if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) {
		close(fd);
		errno = EADDRINUSE;
		return -1;
	}
	close(fd);
	unlink(path);
	if ((fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0)
		return -1;
	old = umask(077);
	if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 8) < 0) {
		saved = errno;
		umask(old);
		close(fd);
		errno = saved;
		return -1;
	}
	umask(old);
	chmod(path, 0600);
	listenfd = fd;
	handler = h;
	strcpy(sockpath, path);
	return 0;
}

void ipc_cleanup(void)
{
	while (nconn) conn_close(&conns[0]);
	if (listenfd < 0) return;
	close(listenfd);
	listenfd = -1;
	unlink(sockpath);
	sockpath[0] = '\0';
}

const char *ipc_path(void)
{
	return listenfd < 0 ? NULL : sockpath;
}

int ipc_fill(struct pollfd *fds, int max)
{
	int i, n = 0;

	if (listenfd < 0 || max < 1) return 0;
	fds[n].fd = listenfd;
	fds[n].events = POLLIN;
	fds[n++].revents = 0;
	for (i = 0; i < nconn && n < max; i++) {
		fds[n].fd = conns[i].fd;
		fds[n].events = POLLIN | (conns[i].out.len ? POLLOUT : 0);
		fds[n++].revents = 0;
	}
	return n;
}

void ipc_dispatch(const struct pollfd *fds, int n)
{
	IpcConn *c;
	int i;

	for (i = 0; i < n; i++) {
		if (!fds[i].revents) continue;
		if (fds[i].fd == listenfd) {
			conn_accept();
			continue;
		}
		if (!(c = conn_byfd(fds[i].fd))) continue;
		if (fds[i].revents & POLLOUT && conn_flush(c) < 0) continue;
		if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) conn_read(c);
	}
}

void ipc_subscribe(int conn)
{
	IpcConn *c = conn_byfd(conn);
	if (c) c->subscribed = 1;
}

int ipc_has_subscribers(void)
{
	int i;

	for (i = 0; i < nconn; i++)
		if (conns[i].subscribed) return 1;
	return 0;
}

void ipc_broadcast(const IpcBuf *line)
{
	int i;

	for (i = nconn - 1; i >= 0; i--) {
		if (!conns[i].subscribed) continue;
		conn_queue(&conns[i], line);
		conn_flush(&conns[i]);
	}
}
