/* See LICENSE file for copyright and license details.
 *
 * pdwm IPC: a unix socket that speaks newline-delimited JSON.
 *
 * Every request is one flat JSON object on one line, with a string member "cmd"
 * and optional string, number, boolean or null members. Every request gets
 * exactly one response line: {"ok":true,...} or {"ok":false,"error":"..."}.
 * A connection that sent "subscribe" also receives event lines
 * ({"event":"...",...}) until it disconnects.
 *
 * This file knows nothing about X or pdwm: the window manager registers a
 * handler that turns a parsed request into a response.
 */
#pragma once

#include <poll.h>
#include <stddef.h>

#define IPC_MAXCONN 16
#define IPC_LINEMAX 8192
#define IPC_MAXFIELDS 16
#define IPC_KEYMAX 32
#define IPC_OUTMAX (256 * 1024)

typedef enum { IpcNull, IpcBool, IpcNum, IpcStr } IpcType;

typedef struct {
	char key[IPC_KEYMAX];
	IpcType type;
	double num; /* IpcNum, IpcBool (0 or 1) */
	const char *str; /* IpcStr: decoded, NUL terminated */
} IpcField;

typedef struct {
	IpcField f[IPC_MAXFIELDS];
	int n;
	char strings[IPC_LINEMAX]; /* backing store for decoded strings */
} IpcMsg;

typedef struct {
	char *p;
	size_t len, cap;
} IpcBuf;

/* Fills out with one JSON object (no newline). conn identifies the client. */
typedef void (*IpcHandler)(int conn, const IpcMsg *m, IpcBuf *out);

/* Socket lifecycle. ipc_init returns 0, or -1 with errno set (EADDRINUSE when
 * another live pdwm already listens on path). */
int ipc_init(const char *path, IpcHandler handler);
void ipc_cleanup(void);
const char *ipc_path(void);

/* Event loop glue: ipc_fill writes the listener and connection fds into fds
 * (at most max entries) and returns how many it wrote; ipc_dispatch handles
 * the revents that poll() set on those entries. */
int ipc_fill(struct pollfd *fds, int max);
void ipc_dispatch(const struct pollfd *fds, int n);

/* Events */
void ipc_subscribe(int conn);
int ipc_has_subscribers(void);
void ipc_broadcast(const IpcBuf *line);

/* Request parsing and member access */
int ipc_parse(const char *line, IpcMsg *m, const char **err);
const IpcField *ipc_get(const IpcMsg *m, const char *key);
const char *ipc_getstr(const IpcMsg *m, const char *key);
int ipc_getnum(const IpcMsg *m, const char *key, double *out);
int ipc_getbool(const IpcMsg *m, const char *key, int def);

/* JSON output */
void ipc_buf_free(IpcBuf *b);
void ipc_buf_clear(IpcBuf *b);
void ipc_buf_raw(IpcBuf *b, const char *s);
void ipc_buf_printf(IpcBuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ipc_buf_str(IpcBuf *b, const char *s); /* quoted and escaped */
void ipc_buf_error(IpcBuf *b, const char *msg); /* whole {"ok":false,...} object */
