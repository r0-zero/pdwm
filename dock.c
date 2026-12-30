/* See LICENSE file for copyright and license details.
 *
 * External bars (docks). Included from pdwm.c, like vanitygaps.c and ipccmd.c,
 * because it works on pdwm's own state.
 *
 * A window with _NET_WM_WINDOW_TYPE_DOCK (pdwmbar, polybar, ...) is not
 * managed. pdwm maps it, keeps it above tiled windows and reserves the space
 * that its _NET_WM_STRUT_PARTIAL (or _NET_WM_STRUT) asks for at the top of
 * each monitor it covers. A dock without struts reserves its own height when
 * it sits at the top edge of a monitor.
 *
 * While a monitor has a dock, pdwm hides its built-in bar there. When the
 * last dock goes away (the bar crashed or was closed), the built-in bar comes
 * back, so the desktop is never left without a bar.
 *
 * togglebar still works: pdwm moves the docks of that monitor out of sight
 * and gives their space back to the windows.
 *
 * A dock may also take the system tray selection (pdwmbar does); pdwm lets
 * the icons go and takes the selection back when the last dock is gone.
 */

#define MAXDOCKS 16

typedef struct {
	Window win;
	int x, y, w, h; /* where the dock asked to be */
	long strut[12]; /* _NET_WM_STRUT_PARTIAL, zero when not set */
	int hasstrut;
	int hidden; /* moved out of sight by togglebar */
} Dock;

enum { DockType, DockStrut, DockStrutPartial, DockLast };

static Dock docks[MAXDOCKS];
static int ndocks;
static Atom dockatom[DockLast];

static void dock_setup(void)
{
	dockatom[DockType] = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
	dockatom[DockStrut] = XInternAtom(dpy, "_NET_WM_STRUT", False);
	dockatom[DockStrutPartial] = XInternAtom(dpy, "_NET_WM_STRUT_PARTIAL", False);
	XChangeProperty(dpy, root, netatom[NetSupported], XA_ATOM, 32, PropModeAppend,
			(unsigned char *)dockatom, DockLast);
}

static Dock *wintodock(Window w)
{
	int i;

	for (i = 0; i < ndocks; i++)
		if (docks[i].win == w) return &docks[i];
	return NULL;
}

/* 1 when w says it is a dock (any of its window types) */
static int isdockwin(Window w)
{
	Atom da, *types = NULL;
	int di, ret = 0;
	unsigned long n, after, i;

	if (XGetWindowProperty(dpy, w, netatom[NetWMWindowType], 0L, 16L, False,
			       XA_ATOM, &da, &di, &n, &after,
			       (unsigned char **)&types) != Success ||
	    !types)
		return 0;
	if (da == XA_ATOM && di == 32)
		for (i = 0; i < n && !ret; i++) ret = types[i] == dockatom[DockType];
	XFree(types);
	return ret;
}

static void dock_readstrut(Dock *d)
{
	Atom da;
	int di;
	unsigned long n, after, i;
	long *p = NULL;

	memset(d->strut, 0, sizeof d->strut);
	d->hasstrut = 0;
	if (XGetWindowProperty(dpy, d->win, dockatom[DockStrutPartial], 0L, 12L, False,
			       XA_CARDINAL, &da, &di, &n, &after,
			       (unsigned char **)&p) == Success &&
	    p && n == 12) {
		for (i = 0; i < 12; i++) d->strut[i] = p[i];
		d->hasstrut = 1;
	}
	if (p) XFree(p);
	if (d->hasstrut) return;
	p = NULL;
	if (XGetWindowProperty(dpy, d->win, dockatom[DockStrut], 0L, 4L, False,
			       XA_CARDINAL, &da, &di, &n, &after,
			       (unsigned char **)&p) == Success &&
	    p && n == 4) {
		/* plain strut: covers the whole width */
		for (i = 0; i < 4; i++) d->strut[i] = p[i];
		d->strut[8] = 0;
		d->strut[9] = sw - 1;
		d->hasstrut = 1;
	}
	if (p) XFree(p);
}

/* top space that dock d reserves on monitor m, 0 for none */
static int dock_topon(const Dock *d, const Monitor *m)
{
	int top;

	if (d->hasstrut) {
		top = (int)d->strut[2];
		if (top <= 0) return 0;
		/* top_start_x .. top_end_x must touch the monitor */
		if (d->strut[9] < m->mx || d->strut[8] >= m->mx + m->mw) return 0;
		top -= m->my;
		return top > 0 ? MIN(top, m->mh / 2) : 0;
	}
	/* no strut: a dock at the top edge of the monitor reserves its height */
	if (d->x + d->w <= m->mx || d->x >= m->mx + m->mw) return 0;
	if (d->y < m->my || d->y > m->my + bh) return 0;
	top = d->y + d->h - m->my;
	return top > 0 ? MIN(top, m->mh / 2) : 0;
}

/* 1 when a dock covers m, even while togglebar hides it */
static int dock_onmon(const Dock *d, const Monitor *m)
{
	return d->x < m->mx + m->mw && d->x + d->w > m->mx && d->y >= m->my &&
	       d->y < m->my + m->mh;
}

static int monhasdock(const Monitor *m)
{
	int i;

	for (i = 0; i < ndocks; i++)
		if (dock_onmon(&docks[i], m)) return 1;
	return 0;
}

/* reserved top height on m (0 when togglebar hid the bar) */
static int monextbar(const Monitor *m)
{
	int i, top = 0;

	if (!m->showbar) return 0;
	for (i = 0; i < ndocks; i++) top = MAX(top, dock_topon(&docks[i], m));
	return top;
}

/* show or hide the docks of each monitor to follow its showbar */
static void dock_showhide(void)
{
	Monitor *m;
	int i, hide;

	for (i = 0; i < ndocks; i++) {
		hide = 0;
		for (m = mons; m; m = m->next)
			if (dock_onmon(&docks[i], m) && !m->showbar) hide = 1;
		if (hide == docks[i].hidden) continue;
		docks[i].hidden = hide;
		XMoveWindow(dpy, docks[i].win, docks[i].x,
			    hide ? -(docks[i].h + 64) : docks[i].y);
		if (!hide) XRaiseWindow(dpy, docks[i].win);
	}
}

/* a dock came, went, moved or changed its strut: lay everything out again */
static void dock_update(void)
{
	Monitor *m;

	for (m = mons; m; m = m->next) updatebarpos(m);
	arrange(NULL);
	drawbars();
}

static void dock_add(Window w, XWindowAttributes *wa)
{
	Dock *d;

	if ((d = wintodock(w))) {
		XMapRaised(dpy, w);
		return;
	}
	if (ndocks >= MAXDOCKS) {
		XMapRaised(dpy, w);
		return;
	}
	d = &docks[ndocks++];
	memset(d, 0, sizeof *d);
	d->win = w;
	d->x = wa->x;
	d->y = wa->y;
	d->w = wa->width;
	d->h = wa->height;
	dock_readstrut(d);
	XSelectInput(dpy, w, PropertyChangeMask | StructureNotifyMask);
	XMapRaised(dpy, w);
	dock_update();
}

static void dock_remove(Window w)
{
	Dock *d;

	if (!(d = wintodock(w))) return;
	*d = docks[--ndocks];
	dock_update();
	/* the last external bar is gone: the built-in bar's tray takes the
	 * icons back */
	if (!ndocks && !systray_owned) systray_acquire();
}

/* ConfigureNotify on a dock: remember where it wants to be */
static void dock_configured(Dock *d, XConfigureEvent *ev)
{
	if (d->hidden) return; /* our own move out of sight */
	if (d->x == ev->x && d->y == ev->y && d->w == ev->width && d->h == ev->height)
		return;
	d->x = ev->x;
	d->y = ev->y;
	d->w = ev->width;
	d->h = ev->height;
	dock_update();
}
