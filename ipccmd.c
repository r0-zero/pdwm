/* See LICENSE file for copyright and license details.
 *
 * IPC commands and events. Included from pdwm.c (like vanitygaps.c) because
 * it works on pdwm's own state: mons, selmon and the static helpers.
 *
 * Requests (one JSON object per line, see ipc.h):
 *   {"cmd":"ping"}
 *   {"cmd":"list_clients"}
 *   {"cmd":"list_monitors"}
 *   {"cmd":"focus","window":N}
 *   {"cmd":"view","tag":T} or {"cmd":"view","tags":MASK}   optional "monitor":M
 *   {"cmd":"toggleview","tag":T}                             optional "monitor":M
 *   {"cmd":"movetag","tag":T}       optional "window":N, default: focused window
 *   {"cmd":"toggletag","tag":T}     optional "window":N
 *   {"cmd":"killclient"}            optional "window":N, "force":true
 *   {"cmd":"spawn","command":"st -e htop"}
 *   {"cmd":"subscribe"}
 * Tags are numbered from 1 ("tag") or given as a bit mask ("tags", bit 0 is
 * tag 1). Window ids are X window ids as decimal numbers.
 *
 * Events sent to subscribers: focus, manage, unmanage, title, view.
 */
#include <sys/un.h>

#include "ipc.h"

static void ipc_client(IpcBuf *b, Client *c)
{
	XClassHint ch = { NULL, NULL };

	XGetClassHint(dpy, c->win, &ch);
	ipc_buf_printf(b, "{\"window\":%lu,\"class\":", (unsigned long)c->win);
	ipc_buf_str(b, ch.res_class);
	ipc_buf_raw(b, ",\"instance\":");
	ipc_buf_str(b, ch.res_name);
	ipc_buf_raw(b, ",\"title\":");
	ipc_buf_str(b, c->name);
	ipc_buf_printf(b,
		       ",\"tags\":%u,\"monitor\":%d,\"floating\":%s,\"focused\":%s,"
		       "\"visible\":%s,\"hidden\":%s,\"fullscreen\":%s,\"sticky\":%s,"
		       "\"urgent\":%s,\"pid\":%d}",
		       c->tags, c->mon->num, c->isfloating ? "true" : "false",
		       c == selmon->sel ? "true" : "false", ISVISIBLE(c) ? "true" : "false",
		       HIDDEN(c) ? "true" : "false", c->isfullscreen ? "true" : "false",
		       c->issticky ? "true" : "false", c->isurgent ? "true" : "false",
		       (int)c->pid);
	if (ch.res_class) XFree(ch.res_class);
	if (ch.res_name) XFree(ch.res_name);
}

/* "window" member, or the focused window when it is missing */
static Client *ipc_target(const IpcMsg *m, IpcBuf *out)
{
	Client *c;
	double w;

	if (!ipc_getnum(m, "window", &w)) {
		if (!selmon->sel) ipc_buf_error(out, "no focused window");
		return selmon->sel;
	}
	if (w < 1 || w > 0xffffffffu || !(c = wintoclient((Window)w))) {
		ipc_buf_error(out, "no managed window with that id");
		return NULL;
	}
	return c;
}

/* "tag" (1-based) or "tags" (bit mask); returns 0 with an error on failure */
static unsigned int ipc_mask(const IpcMsg *m, IpcBuf *out)
{
	double v;
	unsigned int mask = 0;

	if (ipc_getnum(m, "tag", &v)) {
		if (v >= 1 && v <= LENGTH(tags)) mask = 1u << ((unsigned int)v - 1);
	} else if (ipc_getnum(m, "tags", &v)) {
		if (v >= 1 && v <= TAGMASK) mask = (unsigned int)v & TAGMASK;
	} else {
		ipc_buf_error(out, "give \"tag\" (from 1) or \"tags\" (bit mask)");
		return 0;
	}
	if (!mask) ipc_buf_error(out, "tag out of range");
	return mask;
}

/* "monitor" member, or the selected monitor when it is missing */
static Monitor *ipc_monitor(const IpcMsg *m, IpcBuf *out)
{
	Monitor *mon;
	double v;

	if (!ipc_getnum(m, "monitor", &v)) return selmon;
	for (mon = mons; mon; mon = mon->next)
		if (mon->num == (int)v) return mon;
	ipc_buf_error(out, "no monitor with that number");
	return NULL;
}

static void ipc_selectmon(Monitor *m)
{
	if (m == selmon) return;
	unfocus(selmon->sel, 0);
	selmon = m;
}

static void ipc_ok(IpcBuf *out)
{
	ipc_buf_raw(out, "{\"ok\":true}");
}

static void ipc_cmd_list_clients(IpcBuf *out)
{
	Monitor *m;
	Client *c;
	int first = 1;

	ipc_buf_raw(out, "{\"ok\":true,\"clients\":[");
	for (m = mons; m; m = m->next)
		for (c = m->clients; c; c = c->next) {
			if (!first) ipc_buf_raw(out, ",");
			ipc_client(out, c);
			first = 0;
		}
	ipc_buf_raw(out, "]}");
}

static void ipc_cmd_list_monitors(IpcBuf *out)
{
	Monitor *m;

	ipc_buf_printf(out, "{\"ok\":true,\"ntags\":%d,\"monitors\":[", (int)LENGTH(tags));
	for (m = mons; m; m = m->next) {
		ipc_buf_printf(out,
			       "{\"num\":%d,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"tags\":%u,"
			       "\"selected\":%s,\"focused\":%lu,\"layout\":",
			       m->num, m->mx, m->my, m->mw, m->mh, m->tagset[m->seltags],
			       m == selmon ? "true" : "false",
			       m->sel ? (unsigned long)m->sel->win : 0UL);
		ipc_buf_str(out, m->ltsymbol);
		ipc_buf_raw(out, m->next ? "}," : "}");
	}
	ipc_buf_raw(out, "]}");
}

static void ipc_cmd_focus(const IpcMsg *msg, IpcBuf *out)
{
	Client *c;
	Arg a;
	double w;

	if (!ipc_getnum(msg, "window", &w)) {
		ipc_buf_error(out, "give \"window\"");
		return;
	}
	if (!(c = ipc_target(msg, out))) return;
	if (HIDDEN(c)) showwin(c);
	ipc_selectmon(c->mon);
	if (!ISVISIBLE(c)) {
		if (c->tags & SPTAGMASK) { /* bring a scratchpad in, like togglescratch */
			selmon->tagset[selmon->seltags] |= c->tags & SPTAGMASK;
			arrange(selmon);
		} else {
			a.ui = c->tags & TAGMASK;
			view(&a);
		}
	}
	focus(c);
	restack(selmon);
	ipc_ok(out);
}

static void ipc_cmd_view(const IpcMsg *msg, IpcBuf *out, int toggle)
{
	unsigned int mask;
	Monitor *m;
	Arg a;

	if (!(m = ipc_monitor(msg, out)) || !(mask = ipc_mask(msg, out))) return;
	ipc_selectmon(m);
	a.ui = mask;
	if (toggle)
		toggleview(&a);
	else
		view(&a);
	ipc_buf_printf(out, "{\"ok\":true,\"monitor\":%d,\"tags\":%u}", selmon->num,
		       selmon->tagset[selmon->seltags]);
}

static void ipc_cmd_tag(const IpcMsg *msg, IpcBuf *out, int toggle)
{
	unsigned int mask, newtags;
	Client *c;

	if (!(c = ipc_target(msg, out)) || !(mask = ipc_mask(msg, out))) return;
	newtags = toggle ? c->tags ^ mask : mask;
	if (!newtags) {
		ipc_buf_error(out, "a window needs at least one tag");
		return;
	}
	c->tags = newtags;
	setclienttagprop(c);
	focus(NULL);
	arrange(c->mon);
	ipc_buf_printf(out, "{\"ok\":true,\"window\":%lu,\"tags\":%u}", (unsigned long)c->win,
		       c->tags);
}

static void ipc_cmd_killclient(const IpcMsg *msg, IpcBuf *out)
{
	Client *c;

	if (!(c = ipc_target(msg, out))) return;
	if (sendevent(c->win, wmatom[WMDelete], NoEventMask, wmatom[WMDelete], CurrentTime, 0,
		      0, 0)) {
		ipc_buf_raw(out, "{\"ok\":true,\"method\":\"delete_window\"}");
		return;
	}
	if (!ipc_getbool(msg, "force", 0)) {
		ipc_buf_error(out, "window does not support WM_DELETE_WINDOW; "
				   "send \"force\":true to kill its X connection");
		return;
	}
	XGrabServer(dpy);
	XSetErrorHandler(xerrordummy);
	XSetCloseDownMode(dpy, DestroyAll);
	freeicon(c);
	XKillClient(dpy, c->win);
	XSync(dpy, False);
	XSetErrorHandler(xerror);
	XUngrabServer(dpy);
	ipc_buf_raw(out, "{\"ok\":true,\"method\":\"kill\"}");
}

static void ipc_cmd_spawn(const IpcMsg *msg, IpcBuf *out)
{
	const char *cmd = ipc_getstr(msg, "command");
	const char *argv[] = { "/bin/sh", "-c", cmd, NULL };
	Arg a = { .v = argv };

	if (!cmd || !*cmd) {
		ipc_buf_error(out, "give \"command\"");
		return;
	}
	spawn(&a);
	ipc_ok(out);
}

static void ipc_handle(int conn, const IpcMsg *msg, IpcBuf *out)
{
	const char *cmd = ipc_getstr(msg, "cmd");

	if (!strcmp(cmd, "ping"))
		ipc_buf_raw(out, "{\"ok\":true,\"version\":\"pdwm-" VERSION "\",\"ipc\":1}");
	else if (!strcmp(cmd, "list_clients"))
		ipc_cmd_list_clients(out);
	else if (!strcmp(cmd, "list_monitors"))
		ipc_cmd_list_monitors(out);
	else if (!strcmp(cmd, "focus"))
		ipc_cmd_focus(msg, out);
	else if (!strcmp(cmd, "view"))
		ipc_cmd_view(msg, out, 0);
	else if (!strcmp(cmd, "toggleview"))
		ipc_cmd_view(msg, out, 1);
	else if (!strcmp(cmd, "movetag"))
		ipc_cmd_tag(msg, out, 0);
	else if (!strcmp(cmd, "toggletag"))
		ipc_cmd_tag(msg, out, 1);
	else if (!strcmp(cmd, "killclient"))
		ipc_cmd_killclient(msg, out);
	else if (!strcmp(cmd, "spawn"))
		ipc_cmd_spawn(msg, out);
	else if (!strcmp(cmd, "subscribe")) {
		ipc_subscribe(conn);
		ipc_ok(out);
	} else
		ipc_buf_error(out, "unknown command");
	XFlush(dpy);
}

/* $PDWM_SOCKET, else $XDG_RUNTIME_DIR/pdwm.sock. Exported as PDWM_SOCKET so
 * that programs started by pdwm find it. */
static void ipc_setup(void)
{
	char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
	const char *env = getenv("PDWM_SOCKET"), *dir = getenv("XDG_RUNTIME_DIR");

	if (env && *env)
		snprintf(path, sizeof path, "%s", env);
	else if (dir && *dir)
		snprintf(path, sizeof path, "%s/pdwm.sock", dir);
	else
		snprintf(path, sizeof path, "/tmp/pdwm-%u.sock", (unsigned int)getuid());
	if (ipc_init(path, ipc_handle) < 0) {
		fprintf(stderr, "pdwm: ipc disabled, %s: %s\n", path, strerror(errno));
		return;
	}
	setenv("PDWM_SOCKET", path, 1);
}

/* ---- events ---- */

static void ipc_ev_focus(Client *c)
{
	static Window last;
	IpcBuf b = { 0 };
	Window w = c ? c->win : None;

	if (w == last) return;
	last = w;
	if (!ipc_has_subscribers()) return;
	if (c) {
		ipc_buf_raw(&b, "{\"event\":\"focus\",\"client\":");
		ipc_client(&b, c);
		ipc_buf_raw(&b, "}");
	} else {
		ipc_buf_raw(&b, "{\"event\":\"focus\",\"client\":null}");
	}
	ipc_broadcast(&b);
	ipc_buf_free(&b);
}

static void ipc_ev_client(const char *event, Client *c)
{
	IpcBuf b = { 0 };

	if (!ipc_has_subscribers()) return;
	ipc_buf_printf(&b, "{\"event\":\"%s\",\"client\":", event);
	ipc_client(&b, c);
	ipc_buf_raw(&b, "}");
	ipc_broadcast(&b);
	ipc_buf_free(&b);
}

static void ipc_ev_unmanage(Client *c)
{
	IpcBuf b = { 0 };

	if (!ipc_has_subscribers()) return;
	ipc_buf_printf(&b, "{\"event\":\"unmanage\",\"window\":%lu}", (unsigned long)c->win);
	ipc_broadcast(&b);
	ipc_buf_free(&b);
}

static void ipc_ev_view(Monitor *m)
{
	IpcBuf b = { 0 };

	if (!ipc_has_subscribers()) return;
	ipc_buf_printf(&b, "{\"event\":\"view\",\"monitor\":%d,\"tags\":%u}", m->num,
		       m->tagset[m->seltags]);
	ipc_broadcast(&b);
	ipc_buf_free(&b);
}
