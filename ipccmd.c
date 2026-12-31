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
 *   {"cmd":"movetag","tag":T}       optional "window":N (default: focused window),
 *                                   "monitor":M (send the window there first)
 *   {"cmd":"toggletag","tag":T}     optional "window":N
 *   {"cmd":"killclient"}            optional "window":N, "force":true
 *   {"cmd":"spawn","command":"st -e htop"}
 *   {"cmd":"place","class":"firefox","tag":T}   optional "instance", "title",
 *        "monitor":M, "floating":bool, "timeout":seconds (default 60, max 600)
 *        The next new window that matches opens on tag T (see place.h).
 *   {"cmd":"unplace","id":N}        or no "id" to drop every waiting placement
 *   {"cmd":"list_places"}
 *   {"cmd":"subscribe"}
 * Tags are numbered from 1 ("tag") or given as a bit mask ("tags", bit 0 is
 * tag 1). Window ids are X window ids as decimal numbers.
 *
 *   {"cmd":"setlayout","layout":N}  optional "monitor":M (N indexes "layouts"
 *                                   in list_monitors, from 0)
 *   {"cmd":"cyclelayout","step":1}  or -1; optional "monitor":M
 *   {"cmd":"shiftview","step":1}    or -1; optional "monitor":M
 *   {"cmd":"togglebar"}             optional "monitor":M
 *   {"cmd":"layoutmenu"}
 *
 * The focused window (or "window":N, focused first; it must be visible):
 *   {"cmd":"togglefloating"}  {"cmd":"togglefullscreen"}  {"cmd":"zoom"}
 *   {"cmd":"focusstack","step":1}   or -1; optional "monitor":M
 * They answer with the window and its state: "window", "floating", "fullscreen".
 *
 * Events sent to subscribers: focus, manage, unmanage, title, view, monitor.
 * "monitor" carries the same object as list_monitors' entries whenever the
 * selected tags, occupied or urgent tags, layout, showbar, focused window or
 * selected monitor change; external bars (pdwmbar) draw from it.
 */
#include <sys/un.h>

#include "ipc.h"
#include "place.h"

/* A terminal that swallowed a program shows the program's window, but its
 * Client keeps the terminal's pid; report the program that owns the window. */
static pid_t ipc_pid(const Client *c)
{
	return c->swallowing ? c->swallowing->pid : c->pid;
}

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
		       (int)ipc_pid(c));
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
	if (v < 0 || v > 255) {
		ipc_buf_error(out, "no monitor with that number");
		return NULL;
	}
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

/* tags in use and tags with an urgent window, as drawbar sees them */
static void ipc_montags(const Monitor *m, unsigned int *occ, unsigned int *urg)
{
	Client *c;

	*occ = *urg = 0;
	for (c = m->clients; c; c = c->next) {
		*occ |= c->tags == 255 ? 0 : c->tags;
		if (c->isurgent) *urg |= c->tags;
	}
}

/* one monitor as a JSON object, shared by list_monitors and the monitor event */
static void ipc_monobj(IpcBuf *b, const Monitor *m)
{
	unsigned int occ, urg;

	ipc_montags(m, &occ, &urg);
	ipc_buf_printf(b,
		       "{\"num\":%d,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"tags\":%u,"
		       "\"occupied\":%u,\"urgent\":%u,\"selected\":%s,\"showbar\":%s,"
		       "\"focused\":%lu,\"layout\":",
		       m->num, m->mx, m->my, m->mw, m->mh, m->tagset[m->seltags], occ, urg,
		       m == selmon ? "true" : "false", m->showbar ? "true" : "false",
		       m->sel ? (unsigned long)m->sel->win : 0UL);
	ipc_buf_str(b, m->ltsymbol);
	ipc_buf_raw(b, "}");
}

static void ipc_cmd_list_monitors(IpcBuf *out)
{
	Monitor *m;
	unsigned int i;

	ipc_buf_printf(out, "{\"ok\":true,\"ntags\":%d,\"tagnames\":[", (int)LENGTH(tags));
	for (i = 0; i < LENGTH(tags) - 1; i++) {
		if (i) ipc_buf_raw(out, ",");
		ipc_buf_str(out, tags[i]);
	}
	ipc_buf_raw(out, "],\"layouts\":[");
	for (i = 0; i < LENGTH(layouts) && layouts[i].symbol; i++) {
		if (i) ipc_buf_raw(out, ",");
		ipc_buf_str(out, layouts[i].symbol);
	}
	ipc_buf_raw(out, "],\"monitors\":[");
	for (m = mons; m; m = m->next) {
		ipc_monobj(out, m);
		if (m->next) ipc_buf_raw(out, ",");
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

	Monitor *m = NULL;
	double v;

	if (!(c = ipc_target(msg, out)) || !(mask = ipc_mask(msg, out))) return;
	if (!toggle && ipc_getnum(msg, "monitor", &v) && !(m = ipc_monitor(msg, out))) return;
	newtags = toggle ? c->tags ^ mask : mask;
	if (!newtags) {
		ipc_buf_error(out, "a window needs at least one tag");
		return;
	}
	if (m && m != c->mon) sendmon(c, m);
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

static void ipc_cmd_place(const IpcMsg *msg, IpcBuf *out)
{
	const char *err = NULL;
	unsigned int mask, id;
	int monitor = -1, floating = -1;
	double v, ttl = 0;
	const IpcField *f;

	if (!(mask = ipc_mask(msg, out))) return;
	if (ipc_getnum(msg, "monitor", &v)) {
		if (!ipc_monitor(msg, out)) return;
		monitor = (int)v;
	}
	if ((f = ipc_get(msg, "floating")) && f->type == IpcBool) floating = (int)f->num;
	if (ipc_getnum(msg, "timeout", &v)) ttl = v;
	id = place_add(ipc_getstr(msg, "class"), ipc_getstr(msg, "instance"),
		       ipc_getstr(msg, "title"), mask, monitor, floating, ttl, place_now(), &err);
	if (!id) {
		ipc_buf_error(out, err);
		return;
	}
	ipc_buf_printf(out, "{\"ok\":true,\"id\":%u}", id);
}

static void ipc_cmd_unplace(const IpcMsg *msg, IpcBuf *out)
{
	double v;
	unsigned int id = 0;

	if (ipc_getnum(msg, "id", &v)) {
		if (v < 1 || v > 0xffffffffu) {
			ipc_buf_error(out, "bad \"id\"");
			return;
		}
		id = (unsigned int)v;
	}
	ipc_buf_printf(out, "{\"ok\":true,\"removed\":%d}", place_remove(id));
}

static void ipc_cmd_list_places(IpcBuf *out)
{
	const Place *p;
	double now = place_now();
	int i, n = place_list(now, &p);

	ipc_buf_raw(out, "{\"ok\":true,\"places\":[");
	for (i = 0; i < n; i++) {
		ipc_buf_printf(out, "%s{\"id\":%u,\"class\":", i ? "," : "", p[i].id);
		ipc_buf_str(out, p[i].class);
		ipc_buf_raw(out, ",\"instance\":");
		ipc_buf_str(out, p[i].instance);
		ipc_buf_raw(out, ",\"title\":");
		ipc_buf_str(out, p[i].title);
		ipc_buf_printf(out, ",\"tags\":%u,\"monitor\":%d,\"floating\":%d,\"expires_in\":%d}",
			       p[i].tags, p[i].monitor, p[i].floating,
			       (int)(p[i].expires - now + 0.5));
	}
	ipc_buf_raw(out, "]}");
}

/* {"cmd":"setlayout","layout":N} (0-based index into list_monitors' layouts) */
static void ipc_cmd_setlayout(const IpcMsg *msg, IpcBuf *out)
{
	Monitor *m;
	double v;
	unsigned int n = 0;
	Arg a;

	while (n < LENGTH(layouts) && layouts[n].symbol) n++;
	if (!ipc_getnum(msg, "layout", &v) || v < 0 || v >= n) {
		ipc_buf_error(out, "give \"layout\" (index into the layouts list)");
		return;
	}
	if (!(m = ipc_monitor(msg, out))) return;
	ipc_selectmon(m);
	a.v = &layouts[(unsigned int)v];
	setlayout(&a);
	ipc_buf_raw(out, "{\"ok\":true,\"layout\":");
	ipc_buf_str(out, selmon->ltsymbol);
	ipc_buf_raw(out, "}");
}

/* {"cmd":"cyclelayout","step":1|-1} and {"cmd":"shiftview","step":1|-1} */
static void ipc_cmd_step(const IpcMsg *msg, IpcBuf *out, void (*fn)(const Arg *))
{
	Monitor *m;
	double v = 1;
	Arg a;

	ipc_getnum(msg, "step", &v);
	if (!(m = ipc_monitor(msg, out))) return;
	ipc_selectmon(m);
	a.i = v < 0 ? -1 : 1;
	fn(&a);
	ipc_buf_printf(out, "{\"ok\":true,\"tags\":%u,\"layout\":", selmon->tagset[selmon->seltags]);
	ipc_buf_str(out, selmon->ltsymbol);
	ipc_buf_raw(out, "}");
}

static void ipc_winstate(IpcBuf *out, Client *c)
{
	if (!c) {
		ipc_buf_raw(out, "{\"ok\":true,\"window\":null}");
		return;
	}
	ipc_buf_printf(out, "{\"ok\":true,\"window\":%lu,\"floating\":%s,\"fullscreen\":%s}",
		       (unsigned long)c->win, c->isfloating ? "true" : "false",
		       c->isfullscreen ? "true" : "false");
}

/* togglefloating, togglefullscreen, zoom: on the focused window or "window" */
static void ipc_cmd_window(const IpcMsg *msg, IpcBuf *out, void (*fn)(const Arg *))
{
	Client *c;
	Arg a = { 0 };

	if (!(c = ipc_target(msg, out))) return;
	if (c != selmon->sel) {
		if (!ISVISIBLE(c) || HIDDEN(c)) {
			ipc_buf_error(out, "window is not visible");
			return;
		}
		ipc_selectmon(c->mon);
		focus(c);
	}
	fn(&a);
	ipc_winstate(out, c);
}

static void ipc_cmd_focusstack(const IpcMsg *msg, IpcBuf *out)
{
	Monitor *m;
	double v = 1;
	Arg a;

	ipc_getnum(msg, "step", &v);
	if (!(m = ipc_monitor(msg, out))) return;
	ipc_selectmon(m);
	a.i = v < 0 ? -1 : 1;
	focusstack(&a);
	ipc_winstate(out, selmon->sel);
}

static void ipc_cmd_togglebar(const IpcMsg *msg, IpcBuf *out)
{
	Monitor *m;

	if (!(m = ipc_monitor(msg, out))) return;
	ipc_selectmon(m);
	togglebar(NULL);
	ipc_buf_printf(out, "{\"ok\":true,\"showbar\":%s}", selmon->showbar ? "true" : "false");
}

static void ipc_cmd_layoutmenu(IpcBuf *out)
{
	layoutmenu(NULL);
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
	else if (!strcmp(cmd, "place"))
		ipc_cmd_place(msg, out);
	else if (!strcmp(cmd, "unplace"))
		ipc_cmd_unplace(msg, out);
	else if (!strcmp(cmd, "list_places"))
		ipc_cmd_list_places(out);
	else if (!strcmp(cmd, "setlayout"))
		ipc_cmd_setlayout(msg, out);
	else if (!strcmp(cmd, "cyclelayout"))
		ipc_cmd_step(msg, out, cyclelayout);
	else if (!strcmp(cmd, "shiftview"))
		ipc_cmd_step(msg, out, shiftview);
	else if (!strcmp(cmd, "togglebar"))
		ipc_cmd_togglebar(msg, out);
	else if (!strcmp(cmd, "layoutmenu"))
		ipc_cmd_layoutmenu(out);
	else if (!strcmp(cmd, "togglefloating"))
		ipc_cmd_window(msg, out, togglefloating);
	else if (!strcmp(cmd, "togglefullscreen"))
		ipc_cmd_window(msg, out, togglefullscr);
	else if (!strcmp(cmd, "zoom"))
		ipc_cmd_window(msg, out, zoom);
	else if (!strcmp(cmd, "focusstack"))
		ipc_cmd_focusstack(msg, out);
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

/* "monitor" event: tags, occupied, urgent, layout, showbar or selection of
 * monitor m changed. Called from drawbar, which runs after every such change;
 * the cache keeps quiet repeats off the socket. */
#define IPC_MONCACHE 16
static void ipc_ev_monitor(Monitor *m)
{
	static char last[IPC_MONCACHE][160];
	IpcBuf b = { 0 };
	char key[160];
	unsigned int occ, urg;

	if (m->num < 0 || m->num >= IPC_MONCACHE) return;
	ipc_montags(m, &occ, &urg);
	snprintf(key, sizeof key, "%u %u %u %d %d %lu %s", m->tagset[m->seltags], occ, urg,
		 m == selmon, m->showbar, m->sel ? (unsigned long)m->sel->win : 0UL,
		 m->ltsymbol);
	if (!strcmp(key, last[m->num])) return;
	strcpy(last[m->num], key);
	if (!ipc_has_subscribers()) return;
	ipc_buf_raw(&b, "{\"event\":\"monitor\",\"monitor\":");
	ipc_monobj(&b, m);
	ipc_buf_raw(&b, "}");
	ipc_broadcast(&b);
	ipc_buf_free(&b);
}
