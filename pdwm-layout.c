/* See LICENSE file for copyright and license details.
 *
 * pdwm-layout: save which program is open on which tag, and bring it back.
 *
 *   pdwm-layout save <name>        write the open windows to a profile
 *   pdwm-layout restore <name>     move open windows to their tags and start
 *                                  the missing programs on theirs
 *       -n, --dry-run              only print what restore would do
 *       --no-start                 only move windows that are already open
 *   pdwm-layout list               profiles (* marks the login profile)
 *   pdwm-layout show <name>        print a profile
 *   pdwm-layout delete <name>      remove a profile
 *   pdwm-layout rename <old> <new> give a profile another name
 *   pdwm-layout autostart [<name>|off]   show or set the login profile
 *   pdwm-layout login              restore the login profile (pdwm runs this
 *                                  once when it starts; does nothing when unset)
 *
 * Profiles live in $XDG_CONFIG_HOME/phyos/pdwm/layouts/<name>.layout (default
 * ~/.config), the login profile is "autostart = <name>" in
 * $XDG_CONFIG_HOME/phyos/pdwm/layouts.conf. A profile is plain text:
 *
 *   [view]
 *   monitor = 0
 *   tags = 1
 *
 *   [window]
 *   class = firefox
 *   instance = Navigator
 *   title =                 (optional, a substring of the title the window
 *                            has when it opens; save never writes it)
 *   tags = 2                (tag numbers from 1, comma separated)
 *   monitor = 0
 *   floating = false
 *   command = firefox       (empty: only moved when it is already open)
 *
 * Programs are started through pdwm's IPC ("place" then "spawn"), so a new
 * window opens straight on its tag.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "ipc.h"

#define MAXWIN 256
#define MAXVIEW 16
#define STRMAX 256
#define CMDMAX 4096
#define NAMEMAX 64
#define PLACE_TIMEOUT 60
#define START_WAIT 20.0  /* seconds for a started program's first window */
#define START_SETTLE 2.0 /* seconds without a new window before the rest start */

typedef struct {
	char class[STRMAX], instance[STRMAX], title[STRMAX];
	unsigned int tags;
	int monitor; /* -1: any */
	int floating; /* -1: keep */
	char command[CMDMAX];
} Win;

typedef struct {
	int monitor;
	unsigned int tags;
} View;

typedef struct {
	Win win[MAXWIN];
	int nwin;
	View view[MAXVIEW];
	int nview;
} Profile;

/* a window pdwm reported */
typedef struct {
	unsigned long id;
	char class[STRMAX], instance[STRMAX], title[STRMAX];
	unsigned int tags;
	int monitor, floating, pid, claimed;
	char command[CMDMAX]; /* from /proc, "" when unknown */
} Open;

static const char *argv0 = "pdwm-layout";

static void pidcommand(int pid, char *dst, size_t n);
static int sockfd = -1;
static char inbuf[IPC_OUTMAX + 1];
static size_t inlen;

static void __attribute__((noreturn)) die(const char *fmt, const char *arg)
{
	fprintf(stderr, "%s: ", argv0);
	fprintf(stderr, fmt, arg);
	fputc('\n', stderr);
	exit(1);
}

static void usage(void)
{
	fputs("usage: pdwm-layout save <name>\n"
	      "       pdwm-layout restore [-n|--dry-run] [--no-start] <name>\n"
	      "       pdwm-layout list | show <name> | delete <name>\n"
	      "       pdwm-layout rename <old> <new>\n"
	      "       pdwm-layout autostart [<name>|off]\n"
	      "       pdwm-layout login\n",
	      stderr);
	exit(2);
}

/* ---- paths ---- */

static void confdir(char *buf, size_t n)
{
	const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");

	int r;

	if (x && *x)
		r = snprintf(buf, n, "%s/phyos/pdwm", x);
	else if (h && *h)
		r = snprintf(buf, n, "%s/.config/phyos/pdwm", h);
	else
		die("%s", "neither XDG_CONFIG_HOME nor HOME is set");
	if ((size_t)r >= n) die("%s", "config path too long");
}

static int validname(const char *s)
{
	size_t i, n = strlen(s);

	if (!n || n > NAMEMAX || s[0] == '.') return 0;
	for (i = 0; i < n; i++)
		if (!isalnum((unsigned char)s[i]) && !strchr("._-", s[i])) return 0;
	return 1;
}

static void profilepath(const char *name, char *buf, size_t n)
{
	char dir[PATH_MAX];

	if (!validname(name))
		die("bad profile name \"%s\" (use letters, digits, '.', '_', '-')", name);
	confdir(dir, sizeof dir);
	if ((size_t)snprintf(buf, n, "%s/layouts/%s.layout", dir, name) >= n)
		die("%s", "config path too long");
}

static void mkdirs(const char *path)
{
	char tmp[PATH_MAX], *p;

	snprintf(tmp, sizeof tmp, "%s", path);
	for (p = tmp + 1; *p; p++)
		if (*p == '/') {
			*p = '\0';
			if (mkdir(tmp, 0755) < 0 && errno != EEXIST) die("cannot create %s", tmp);
			*p = '/';
		}
	if (mkdir(tmp, 0755) < 0 && errno != EEXIST) die("cannot create %s", tmp);
}

/* ---- pdwm IPC ---- */

static const char *sockpath(void)
{
	static char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
	const char *env = getenv("PDWM_SOCKET"), *dir = getenv("XDG_RUNTIME_DIR");

	if (env && *env) return env;
	if (dir && *dir)
		snprintf(path, sizeof path, "%s/pdwm.sock", dir);
	else
		snprintf(path, sizeof path, "/tmp/pdwm-%u.sock", (unsigned int)getuid());
	return path;
}

static int dial(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	const char *path = sockpath();
	int fd;

	if (strlen(path) >= sizeof a.sun_path) return -1;
	strcpy(a.sun_path, path);
	if ((fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) return -1;
	if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static void connect_pdwm(int wait_seconds)
{
	struct timespec ts = { 0, 200 * 1000 * 1000 };
	int tries = wait_seconds * 5;

	while ((sockfd = dial()) < 0 && tries-- > 0) nanosleep(&ts, NULL);
	if (sockfd < 0) die("cannot reach pdwm at %s; is pdwm running?", sockpath());
}

/* Sends one request line, returns the response line (valid until the next
 * call), or exits when pdwm is gone. */
static const char *request(const IpcBuf *req)
{
	static char line[IPC_OUTMAX + 1];
	size_t off = 0;
	ssize_t r;
	char *nl;

	while (off < req->len) {
		if ((r = write(sockfd, req->p + off, req->len - off)) < 0) {
			if (errno == EINTR) continue;
			die("%s", "lost the connection to pdwm");
		}
		off += r;
	}
	if (write(sockfd, "\n", 1) != 1) die("%s", "lost the connection to pdwm");
	for (;;) {
		if ((nl = memchr(inbuf, '\n', inlen))) {
			size_t n = nl - inbuf;
			memcpy(line, inbuf, n);
			line[n] = '\0';
			memmove(inbuf, nl + 1, inlen - n - 1);
			inlen -= n + 1;
			return line;
		}
		if (inlen == IPC_OUTMAX) die("%s", "answer from pdwm too long");
		if ((r = read(sockfd, inbuf + inlen, IPC_OUTMAX - inlen)) < 0) {
			if (errno == EINTR) continue;
			die("%s", "lost the connection to pdwm");
		}
		if (!r) die("%s", "pdwm closed the connection");
		inlen += r;
	}
}

static int is_ok(const char *line)
{
	return !strncmp(line, "{\"ok\":true", 10);
}

/* Prints pdwm's error for a failed request; returns 0 for ok. */
static int check(const char *line, const char *what)
{
	IpcMsg m;
	const char *err, *e;

	if (is_ok(line)) return 0;
	e = ipc_parse(line, &m, &err) == 0 ? ipc_getstr(&m, "error") : NULL;
	fprintf(stderr, "%s: %s: %s\n", argv0, what, e ? e : line);
	return -1;
}

/* Calls fn on every object of the array "key":[...] in a response. The
 * objects pdwm sends there are flat, so ipc_parse reads each of them. */
static void each_object(const char *json, const char *key, void (*fn)(const IpcMsg *, void *),
			void *arg)
{
	static IpcMsg m;
	char pat[64], obj[IPC_LINEMAX];
	const char *p, *start = NULL, *err;
	int depth = 0, instr = 0;

	snprintf(pat, sizeof pat, "\"%s\":[", key);
	if (!(p = strstr(json, pat))) return;
	for (p += strlen(pat); *p; p++) {
		if (instr) {
			if (*p == '\\' && p[1])
				p++;
			else if (*p == '"')
				instr = 0;
			continue;
		}
		if (*p == '"')
			instr = 1;
		else if (*p == '{' && depth++ == 0)
			start = p;
		else if (*p == '}' && --depth == 0 && start) {
			size_t n = p - start + 1;
			if (n < sizeof obj) {
				memcpy(obj, start, n);
				obj[n] = '\0';
				if (ipc_parse(obj, &m, &err) == 0) fn(&m, arg);
			}
			start = NULL;
		} else if (*p == ']' && depth == 0)
			break;
	}
}

static void getstr(const IpcMsg *m, const char *key, char *dst)
{
	const char *s = ipc_getstr(m, key);

	snprintf(dst, STRMAX, "%s", s ? s : "");
}

static int getint(const IpcMsg *m, const char *key, int def)
{
	double v;

	return ipc_getnum(m, key, &v) ? (int)v : def;
}

typedef struct {
	Open *open;
	int n;
} OpenList;

static void add_open(const IpcMsg *m, void *arg)
{
	OpenList *l = arg;
	Open *o;
	double v;

	if (l->n == MAXWIN) return;
	o = &l->open[l->n];
	memset(o, 0, sizeof *o);
	if (!ipc_getnum(m, "window", &v)) return;
	o->id = (unsigned long)v;
	getstr(m, "class", o->class);
	getstr(m, "instance", o->instance);
	getstr(m, "title", o->title);
	o->tags = (unsigned int)getint(m, "tags", 0);
	o->monitor = getint(m, "monitor", 0);
	o->floating = ipc_getbool(m, "floating", 0);
	o->pid = getint(m, "pid", 0);
	l->n++;
	pidcommand(o->pid, o->command, sizeof o->command);
}

typedef struct {
	View *view;
	int n;
} ViewList;

static void add_view(const IpcMsg *m, void *arg)
{
	ViewList *l = arg;

	if (l->n == MAXVIEW) return;
	l->view[l->n].monitor = getint(m, "num", 0);
	l->view[l->n].tags = (unsigned int)getint(m, "tags", 0);
	l->n++;
}

/* a number member at the top of a response that ipc_parse cannot read whole */
static int topnum(const char *line, const char *key, int def)
{
	char pat[64];
	const char *p;

	snprintf(pat, sizeof pat, "\"%s\":", key);
	return (p = strstr(line, pat)) ? atoi(p + strlen(pat)) : def;
}

static void simple(const char *cmd, const char **line)
{
	IpcBuf b = { 0 };

	ipc_buf_raw(&b, "{\"cmd\":");
	ipc_buf_str(&b, cmd);
	ipc_buf_raw(&b, "}");
	*line = request(&b);
	ipc_buf_free(&b);
	if (check(*line, cmd)) exit(1);
}

/* windows pdwm manages; *ntags from list_monitors */
static int read_open(Open *open, View *views, int *nviews, int *ntags)
{
	OpenList ol = { open, 0 };
	ViewList vl = { views, 0 };
	const char *line;

	simple("list_monitors", &line);
	*ntags = topnum(line, "ntags", 9);
	each_object(line, "monitors", add_view, &vl);
	*nviews = vl.n;
	simple("list_clients", &line);
	each_object(line, "clients", add_open, &ol);
	return ol.n;
}

/* ---- tags as text: "1,3" <-> bit mask ---- */

static void tagstr(unsigned int mask, char *buf, size_t n)
{
	size_t len = 0;
	int i;

	buf[0] = '\0';
	for (i = 0; i < 32; i++)
		if (mask & (1u << i))
			len += snprintf(buf + len, len < n ? n - len : 0, "%s%d", len ? "," : "", i + 1);
}

/* 0 on a bad list */
static unsigned int parsetags(const char *s)
{
	unsigned int mask = 0;
	char *end;
	long v;

	for (;;) {
		while (isspace((unsigned char)*s)) s++;
		v = strtol(s, &end, 10);
		if (end == s || v < 1 || v > 31) return 0;
		mask |= 1u << (v - 1);
		s = end;
		while (isspace((unsigned char)*s)) s++;
		if (!*s) return mask;
		if (*s++ != ',') return 0;
	}
}

/* ---- the command that started a window ---- */

static void shellquote(const char *arg, char *dst, size_t n)
{
	const char *p;
	size_t len = strlen(dst);
	int plain = *arg != '\0';

	for (p = arg; *p && plain; p++)
		if (!isalnum((unsigned char)*p) && !strchr("_@%+=:,./-", *p)) plain = 0;
	if (plain) {
		snprintf(dst + len, n - len, "%s", arg);
		return;
	}
	if (len + 1 < n) dst[len++] = '\'';
	for (p = arg; *p && len + 5 < n; p++) {
		if (*p == '\'') {
			memcpy(dst + len, "'\\''", 4);
			len += 4;
		} else {
			dst[len++] = *p;
		}
	}
	if (len + 1 < n) dst[len++] = '\'';
	dst[len] = '\0';
}

/* Chromium and Electron programs (Claude Desktop) rewrite their process title:
 * /proc/<pid>/cmdline then holds the whole command line as one string with
 * spaces, padded with empty strings. Quoted as one word that is no program,
 * so split it on spaces when the string is not a file but its first word is. */
static int joinedtitle(const char *arg)
{
	char first[PATH_MAX];
	size_t len;

	if (!strchr(arg, ' ') || access(arg, F_OK) == 0) return 0;
	len = strcspn(arg, " ");
	if (len == 0 || len >= sizeof first) return 0;
	memcpy(first, arg, len);
	first[len] = '\0';
	return strchr(first, '/') ? access(first, X_OK) == 0 : 0;
}

/* /proc/<pid>/cmdline as a shell command; "" when unknown */
static void pidcommand(int pid, char *dst, size_t n)
{
	char path[64], raw[CMDMAX], *arg;
	ssize_t r;
	size_t i, end;
	int fd;

	dst[0] = '\0';
	if (pid <= 0) return;
	snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
	if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return;
	r = read(fd, raw, sizeof raw - 1);
	close(fd);
	if (r <= 0 || r == (ssize_t)sizeof raw - 1) return; /* empty or too long */
	raw[r] = '\0';
	for (end = (size_t)r; end > 0 && raw[end - 1] == '\0'; end--) /* title padding */
		;
	if (end == 0) return;
	if (!memchr(raw, '\0', end) && joinedtitle(raw)) {
		for (arg = strtok(raw, " "); arg; arg = strtok(NULL, " ")) {
			if (dst[0]) snprintf(dst + strlen(dst), n - strlen(dst), " ");
			shellquote(arg, dst, n);
		}
		return;
	}
	for (i = 0; i < end; i += strlen(raw + i) + 1) {
		if (dst[0]) snprintf(dst + strlen(dst), n - strlen(dst), " ");
		shellquote(raw + i, dst, n);
	}
}

/* ---- profile files ---- */

static void putline(FILE *f, const char *key, const char *val)
{
	fprintf(f, "%s = %s\n", key, val);
}

static int write_profile(const char *path, const char *name, const Profile *p)
{
	char tmp[PATH_MAX + 8], tags[128];
	FILE *f;
	int i;

	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if (!(f = fopen(tmp, "w"))) return -1;
	fprintf(f, "# pdwm layout profile \"%s\", written by pdwm-layout save.\n"
		   "# Edit freely: tags are numbers from 1 (\"2,3\" for two tags); an empty\n"
		   "# command means the window is only moved when it is already open.\n",
		name);
	for (i = 0; i < p->nview; i++) {
		tagstr(p->view[i].tags, tags, sizeof tags);
		fprintf(f, "\n[view]\nmonitor = %d\n", p->view[i].monitor);
		putline(f, "tags", tags);
	}
	for (i = 0; i < p->nwin; i++) {
		const Win *w = &p->win[i];
		tagstr(w->tags, tags, sizeof tags);
		fputs("\n[window]\n", f);
		putline(f, "class", w->class);
		putline(f, "instance", w->instance);
		if (*w->title) putline(f, "title", w->title);
		putline(f, "tags", tags);
		if (w->monitor >= 0) fprintf(f, "monitor = %d\n", w->monitor);
		if (w->floating >= 0) putline(f, "floating", w->floating ? "true" : "false");
		putline(f, "command", w->command);
	}
	if (fclose(f) != 0 || rename(tmp, path) < 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

static char *trim(char *s)
{
	char *e;

	while (isspace((unsigned char)*s)) s++;
	e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
	return s;
}

static int parsebool(const char *v)
{
	if (!strcmp(v, "true") || !strcmp(v, "yes") || !strcmp(v, "1")) return 1;
	if (!strcmp(v, "false") || !strcmp(v, "no") || !strcmp(v, "0")) return 0;
	return -1;
}

/* 0, or -1 with a message printed */
static int read_profile(const char *path, Profile *p)
{
	char line[CMDMAX + STRMAX], *k, *v, *eq;
	enum { None, InView, InWin } sec = None;
	FILE *f;
	int lineno = 0, bad = 0;

	memset(p, 0, sizeof *p);
	if (!(f = fopen(path, "r"))) {
		fprintf(stderr, "%s: cannot read %s: %s\n", argv0, path, strerror(errno));
		return -1;
	}
	while (fgets(line, sizeof line, f)) {
		lineno++;
		k = trim(line);
		if (!*k || *k == '#') continue;
		if (!strcmp(k, "[view]") || !strcmp(k, "[window]")) {
			if (!strcmp(k, "[view]")) {
				if (p->nview == MAXVIEW) { bad = 1; break; }
				sec = InView;
				p->view[p->nview].monitor = 0;
				p->nview++;
			} else {
				if (p->nwin == MAXWIN) { bad = 1; break; }
				sec = InWin;
				p->win[p->nwin].monitor = -1;
				p->win[p->nwin].floating = -1;
				p->nwin++;
			}
			continue;
		}
		if (sec == None || !(eq = strchr(k, '='))) { bad = 1; break; }
		*eq = '\0';
		k = trim(k);
		v = trim(eq + 1);
		if (sec == InView) {
			View *w = &p->view[p->nview - 1];
			if (!strcmp(k, "monitor"))
				w->monitor = atoi(v);
			else if (!strcmp(k, "tags")) {
				if (!(w->tags = parsetags(v))) { bad = 1; break; }
			} else { bad = 1; break; }
		} else {
			Win *w = &p->win[p->nwin - 1];
			if (!strcmp(k, "class"))
				snprintf(w->class, STRMAX, "%s", v);
			else if (!strcmp(k, "instance"))
				snprintf(w->instance, STRMAX, "%s", v);
			else if (!strcmp(k, "title"))
				snprintf(w->title, STRMAX, "%s", v);
			else if (!strcmp(k, "tags")) {
				if (!(w->tags = parsetags(v))) { bad = 1; break; }
			} else if (!strcmp(k, "monitor"))
				w->monitor = *v ? atoi(v) : -1;
			else if (!strcmp(k, "floating")) {
				if ((w->floating = parsebool(v)) < 0) { bad = 1; break; }
			} else if (!strcmp(k, "command"))
				snprintf(w->command, CMDMAX, "%s", v);
			else { bad = 1; break; }
		}
	}
	fclose(f);
	if (bad) {
		fprintf(stderr, "%s: %s:%d: cannot read this line\n", argv0, path, lineno);
		return -1;
	}
	for (int i = 0; i < p->nview; i++)
		if (!p->view[i].tags) {
			fprintf(stderr, "%s: %s: a [view] has no tags\n", argv0, path);
			return -1;
		}
	for (int i = 0; i < p->nwin; i++) {
		Win *w = &p->win[i];
		if (!w->tags || (!*w->class && !*w->instance && !*w->title)) {
			fprintf(stderr, "%s: %s: window %d needs tags and a class, instance or title\n",
				argv0, path, i + 1);
			return -1;
		}
	}
	return 0;
}

/* ---- commands ---- */

static int cmd_save(const char *name)
{
	static Open open[MAXWIN];
	static Profile p;
	char path[PATH_MAX], dir[PATH_MAX];
	unsigned int tagmask;
	int i, j, n, ntags, skipped = 0;

	profilepath(name, path, sizeof path);
	connect_pdwm(0);
	memset(&p, 0, sizeof p);
	n = read_open(open, p.view, &p.nview, &ntags);
	tagmask = ntags >= 32 ? ~0u : (1u << ntags) - 1;
	for (i = j = 0; i < p.nview; i++) /* a shown scratchpad is not a tag */
		if ((p.view[i].tags &= tagmask)) p.view[j++] = p.view[i];
	p.nview = j;
	for (i = 0; i < n; i++) {
		Win *w;
		if (!(open[i].tags & tagmask) || (open[i].tags & ~tagmask)) {
			skipped++; /* scratchpads and windows without a tag */
			continue;
		}
		w = &p.win[p.nwin++];
		snprintf(w->class, STRMAX, "%s", open[i].class);
		snprintf(w->instance, STRMAX, "%s", open[i].instance);
		w->tags = open[i].tags;
		w->monitor = open[i].monitor;
		w->floating = open[i].floating;
		/* every window gets its program's command: restore starts the
		 * program once and again only for windows it did not open itself */
		snprintf(w->command, CMDMAX, "%s", open[i].command);
	}
	snprintf(dir, sizeof dir, "%s", path);
	*strrchr(dir, '/') = '\0';
	mkdirs(dir);
	if (write_profile(path, name, &p) < 0) die("cannot write %s", path);
	printf("saved %d window%s to %s", p.nwin, p.nwin == 1 ? "" : "s", path);
	if (skipped) printf(" (%d scratchpad or untagged skipped)", skipped);
	putchar('\n');
	return 0;
}

static int matches(const Win *w, const Open *o)
{
	if (o->claimed) return 0;
	if (*w->class && strcmp(w->class, o->class)) return 0;
	if (*w->instance && strcmp(w->instance, o->instance)) return 0;
	if (*w->title && !strstr(o->title, w->title)) return 0;
	return 1;
}

static const char *label(const Win *w)
{
	return *w->class ? w->class : *w->instance ? w->instance : w->title;
}

static void addmatchers(IpcBuf *b, const Win *w)
{
	if (*w->class) { ipc_buf_raw(b, ",\"class\":"); ipc_buf_str(b, w->class); }
	if (*w->instance) { ipc_buf_raw(b, ",\"instance\":"); ipc_buf_str(b, w->instance); }
	if (*w->title) { ipc_buf_raw(b, ",\"title\":"); ipc_buf_str(b, w->title); }
}

static int monitor_exists(const View *mons, int nmons, int m)
{
	for (int i = 0; i < nmons; i++)
		if (mons[i].monitor == m) return 1;
	return 0;
}

static double now_seconds(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void sleep_ms(long ms)
{
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

	nanosleep(&ts, NULL);
}

typedef struct {
	unsigned int id[MAXWIN];
	int n;
} PlaceIds;

static void add_place(const IpcMsg *m, void *arg)
{
	PlaceIds *l = arg;
	double v;

	if (l->n < MAXWIN && ipc_getnum(m, "id", &v)) l->id[l->n++] = (unsigned int)v;
}

/* placements pdwm still holds: a window has not taken them yet */
static void waiting_places(PlaceIds *l)
{
	const char *line;

	l->n = 0;
	simple("list_places", &line);
	each_object(line, "places", add_place, l);
}

static int is_waiting(const PlaceIds *l, unsigned int id)
{
	for (int i = 0; i < l->n; i++)
		if (l->id[i] == id) return 1;
	return 0;
}

static void spawn_command(IpcBuf *b, const char *command, int *failed)
{
	ipc_buf_clear(b);
	ipc_buf_raw(b, "{\"cmd\":\"spawn\",\"command\":");
	ipc_buf_str(b, command);
	ipc_buf_raw(b, "}");
	if (check(request(b), "spawn")) (*failed)++;
}

static int cmd_restore(const char *name, int dry, int nostart, int wait_seconds)
{
	static Open open[MAXWIN];
	static Profile p;
	View mons[MAXVIEW];
	char path[PATH_MAX], tags[128];
	IpcBuf b = { 0 };
	int i, j, n, nmons, ntags, monitor, moved = 0, started = 0, missing = 0, failed = 0;
	unsigned int tagmask;
	int start[MAXWIN], idx[MAXWIN], lead[MAXWIN];
	unsigned int placeid[MAXWIN];
	const char *line;

	profilepath(name, path, sizeof path);
	if (read_profile(path, &p) < 0) return 1;
	/* older profiles saved only the first window of a program with a
	 * command: the others take it from a window of the same class */
	for (i = 0; i < p.nwin; i++) {
		if (*p.win[i].command) continue;
		for (j = 0; j < p.nwin; j++)
			if (*p.win[j].command && !strcmp(p.win[j].class, p.win[i].class) &&
			    !strcmp(p.win[j].instance, p.win[i].instance)) {
				memcpy(p.win[i].command, p.win[j].command, CMDMAX);
				break;
			}
	}
	connect_pdwm(wait_seconds);
	n = read_open(open, mons, &nmons, &ntags);
	tagmask = ntags >= 32 ? ~0u : (1u << ntags) - 1;

	/* Which open window belongs to which entry: one started by the same
	 * command first (two terminals running different programs), then any
	 * window of the same class. */
	for (i = 0; i < p.nwin; i++) {
		idx[i] = -1;
		if (!*p.win[i].command) continue;
		for (j = 0; j < n; j++)
			if (matches(&p.win[i], &open[j]) && !strcmp(open[j].command, p.win[i].command)) {
				open[j].claimed = 1;
				idx[i] = j;
				break;
			}
	}
	for (i = 0; i < p.nwin; i++) {
		if (idx[i] >= 0) continue;
		for (j = 0; j < n; j++)
			if (matches(&p.win[i], &open[j])) {
				open[j].claimed = 1;
				idx[i] = j;
				break;
			}
	}

	/* windows that are open already: move them */
	for (i = 0; i < p.nwin; i++) {
		Win *w = &p.win[i];
		start[i] = 0;
		tagstr(w->tags, tags, sizeof tags);
		if (w->tags & ~tagmask) {
			printf("skip %s: tag %s does not exist\n", label(w), tags);
			failed++;
			continue;
		}
		monitor = w->monitor >= 0 && monitor_exists(mons, nmons, w->monitor) ? w->monitor : -1;
		if ((j = idx[i]) >= 0) {
			if (open[j].tags == w->tags && (monitor < 0 || open[j].monitor == monitor))
				continue;
			printf("move %s (0x%lx) to tag %s\n", label(w), open[j].id, tags);
			moved++;
			if (dry) continue;
			ipc_buf_clear(&b);
			ipc_buf_printf(&b, "{\"cmd\":\"movetag\",\"window\":%lu,\"tags\":%u", open[j].id,
				       w->tags);
			if (monitor >= 0) ipc_buf_printf(&b, ",\"monitor\":%d", monitor);
			ipc_buf_raw(&b, "}");
			if (check(request(&b), "movetag")) failed++;
		} else if (!*w->command || nostart) {
			if (!*w->command) printf("skip %s: not open and no command\n", label(w));
			missing++;
		} else {
			start[i] = 1;
		}
	}

	/* the rest: first every placement, then start the programs */
	for (i = 0; i < p.nwin; i++) {
		Win *w = &p.win[i];
		if (!start[i] || dry) continue;
		monitor = w->monitor >= 0 && monitor_exists(mons, nmons, w->monitor) ? w->monitor : -1;
		ipc_buf_clear(&b);
		ipc_buf_printf(&b, "{\"cmd\":\"place\",\"tags\":%u", w->tags);
		addmatchers(&b, w);
		if (monitor >= 0) ipc_buf_printf(&b, ",\"monitor\":%d", monitor);
		if (w->floating >= 0) ipc_buf_raw(&b, w->floating ? ",\"floating\":true" : ",\"floating\":false");
		ipc_buf_printf(&b, ",\"timeout\":%d}", PLACE_TIMEOUT);
		line = request(&b);
		if (check(line, "place")) {
			start[i] = 0;
			failed++;
		} else {
			placeid[i] = (unsigned int)topnum(line, "id", 0);
		}
	}
	/* Windows with the same command share one start: the program runs once,
	 * and once its windows have come up (a browser may bring back several
	 * itself) it is started again for each window still missing. */
	for (i = 0; i < p.nwin; i++) {
		lead[i] = -1;
		if (!start[i]) continue;
		for (j = 0; j < i; j++)
			if (start[j] && lead[j] == j && !strcmp(p.win[j].command, p.win[i].command)) break;
		lead[i] = j < i ? j : i;
	}
	for (i = 0; i < p.nwin; i++) {
		Win *w = &p.win[i];
		if (!start[i]) continue;
		tagstr(w->tags, tags, sizeof tags);
		if (lead[i] != i) {
			printf("start %s on tag %s unless %s opens it itself\n", label(w), tags,
			       label(&p.win[lead[i]]));
			continue;
		}
		printf("start %s on tag %s: %s\n", label(w), tags, w->command);
		started++;
		if (!dry) spawn_command(&b, w->command, &failed);
	}
	if (!dry) {
		int more = 0, opened[MAXWIN], left[MAXWIN];
		double t0 = now_seconds(), changed[MAXWIN];
		PlaceIds pl;

		for (i = 0; i < p.nwin; i++) {
			opened[i] = 0;
			left[i] = 0;
			changed[i] = t0;
			if (start[i] && lead[i] != i) more = 1;
		}
		for (i = 0; i < p.nwin; i++) /* windows of each lead still missing */
			if (start[i] && lead[i] != i) left[lead[i]]++;
		while (more) {
			double t;
			sleep_ms(200);
			waiting_places(&pl);
			t = now_seconds();
			more = 0;
			for (i = 0; i < p.nwin; i++) {
				int k, waiting = 0;
				if (!start[i] || lead[i] != i || !left[i]) continue;
				if (!opened[i] && !is_waiting(&pl, placeid[i])) {
					opened[i] = 1;
					changed[i] = t;
				}
				for (k = 0; k < p.nwin; k++)
					if (start[k] && lead[k] == i && k != i && is_waiting(&pl, placeid[k]))
						waiting++;
				if (waiting != left[i]) {
					left[i] = waiting;
					changed[i] = t;
				}
				if (!left[i]) continue;
				if (!opened[i]) {
					if (t - t0 < START_WAIT) {
						more = 1;
						continue;
					}
					printf("%s opened no window, its other windows are not started\n",
					       label(&p.win[i]));
					failed++;
					left[i] = 0;
					continue;
				}
				if (t - changed[i] < START_SETTLE) {
					more = 1;
					continue;
				}
				for (k = 0; k < p.nwin; k++) {
					if (!start[k] || lead[k] != i || k == i || !is_waiting(&pl, placeid[k]))
						continue;
					spawn_command(&b, p.win[k].command, &failed);
					started++;
					sleep_ms(300);
				}
				left[i] = 0;
			}
		}
	}

	/* what each monitor shows */
	for (i = 0; i < p.nview; i++) {
		View *v = &p.view[i];
		if (!monitor_exists(mons, nmons, v->monitor) || !(v->tags & tagmask)) continue;
		for (j = 0; j < nmons && mons[j].monitor != v->monitor; j++)
			;
		if (mons[j].tags == (v->tags & tagmask)) continue;
		tagstr(v->tags & tagmask, tags, sizeof tags);
		printf("view tag %s on monitor %d\n", tags, v->monitor);
		if (dry) continue;
		ipc_buf_clear(&b);
		ipc_buf_printf(&b, "{\"cmd\":\"view\",\"tags\":%u,\"monitor\":%d}", v->tags & tagmask,
			       v->monitor);
		if (check(request(&b), "view")) failed++;
	}
	ipc_buf_free(&b);
	printf("%s%s: %d moved, %d started, %d not open%s\n", dry ? "dry run, " : "", name, moved,
	       started, missing, failed ? ", some steps failed" : "");
	return failed ? 1 : 0;
}

static void layoutsconf(char *buf, size_t n)
{
	char dir[PATH_MAX];

	confdir(dir, sizeof dir);
	if ((size_t)snprintf(buf, n, "%s/layouts.conf", dir) >= n)
		die("%s", "config path too long");
}

/* the login profile name, or "" */
static void read_autostart(char *name, size_t n)
{
	char path[PATH_MAX], line[512], *k, *eq;
	FILE *f;

	name[0] = '\0';
	layoutsconf(path, sizeof path);
	if (!(f = fopen(path, "r"))) return;
	while (fgets(line, sizeof line, f)) {
		k = trim(line);
		if (*k == '#' || !(eq = strchr(k, '='))) continue;
		*eq = '\0';
		if (!strcmp(trim(k), "autostart")) snprintf(name, n, "%s", trim(eq + 1));
	}
	fclose(f);
}

static int cmd_autostart(const char *name)
{
	char path[PATH_MAX], cur[NAMEMAX + 2], prof[PATH_MAX], dir[PATH_MAX];
	FILE *f;

	if (!name) {
		read_autostart(cur, sizeof cur);
		puts(*cur ? cur : "off");
		return 0;
	}
	if (strcmp(name, "off")) {
		profilepath(name, prof, sizeof prof);
		if (access(prof, R_OK) < 0) die("no profile \"%s\"; save it first", name);
	}
	layoutsconf(path, sizeof path);
	confdir(dir, sizeof dir);
	mkdirs(dir);
	if (!(f = fopen(path, "w"))) die("cannot write %s", path);
	fputs("# pdwm-layout: the profile pdwm restores when it starts (off: none)\n", f);
	fprintf(f, "autostart = %s\n", strcmp(name, "off") ? name : "");
	if (fclose(f) != 0) die("cannot write %s", path);
	if (strcmp(name, "off"))
		printf("pdwm restores \"%s\" when it starts\n", name);
	else
		puts("no layout is restored when pdwm starts");
	return 0;
}

static int cmd_login(void)
{
	char name[NAMEMAX + 2];

	read_autostart(name, sizeof name);
	if (!*name) return 0;
	return cmd_restore(name, 0, 0, 10);
}

static int byname(const struct dirent **a, const struct dirent **b)
{
	return strcmp((*a)->d_name, (*b)->d_name);
}

static int cmd_list(void)
{
	char dir[PATH_MAX], cur[NAMEMAX + 2];
	struct dirent **e;
	size_t len;
	int i, n, shown = 0;

	read_autostart(cur, sizeof cur);
	confdir(dir, sizeof dir - 16);
	strcat(dir, "/layouts");
	if ((n = scandir(dir, &e, NULL, byname)) < 0) n = 0;
	for (i = 0; i < n; i++) {
		len = strlen(e[i]->d_name);
		if (len > 7 && !strcmp(e[i]->d_name + len - 7, ".layout")) {
			e[i]->d_name[len - 7] = '\0';
			if (validname(e[i]->d_name)) {
				printf("%s %s\n", strcmp(e[i]->d_name, cur) ? " " : "*", e[i]->d_name);
				shown++;
			}
		}
		free(e[i]);
	}
	if (n) free(e);
	if (!shown) puts("no profiles yet: pdwm-layout save <name>");
	return 0;
}

static int cmd_show(const char *name)
{
	char path[PATH_MAX], buf[4096];
	size_t r;
	FILE *f;

	profilepath(name, path, sizeof path);
	if (!(f = fopen(path, "r"))) die("no profile \"%s\"", name);
	while ((r = fread(buf, 1, sizeof buf, f)) > 0) fwrite(buf, 1, r, stdout);
	fclose(f);
	return 0;
}

static int cmd_delete(const char *name)
{
	char path[PATH_MAX], cur[NAMEMAX + 2];

	profilepath(name, path, sizeof path);
	if (unlink(path) < 0) die("no profile \"%s\"", name);
	read_autostart(cur, sizeof cur);
	if (!strcmp(cur, name)) cmd_autostart("off");
	printf("deleted %s\n", name);
	return 0;
}

static int cmd_rename(const char *from, const char *to)
{
	char src[PATH_MAX], dst[PATH_MAX], cur[NAMEMAX + 2];

	profilepath(from, src, sizeof src);
	profilepath(to, dst, sizeof dst);
	if (access(src, F_OK) < 0) die("no profile \"%s\"", from);
	if (!strcmp(from, to)) return 0;
	/* link fails when the new name is taken: an existing profile is never
	 * overwritten */
	if (link(src, dst) < 0) {
		if (errno == EEXIST) die("a profile \"%s\" exists already", to);
		die("cannot rename to \"%s\"", to);
	}
	if (unlink(src) < 0) {
		unlink(dst);
		die("cannot rename \"%s\"", from);
	}
	read_autostart(cur, sizeof cur);
	if (!strcmp(cur, from)) cmd_autostart(to);
	printf("renamed %s to %s\n", from, to);
	return 0;
}

int main(int argc, char *argv[])
{
	int i, dry = 0, nostart = 0;
	const char *name = NULL;

	if (argc < 2) usage();
	if (!strcmp(argv[1], "restore") || !strcmp(argv[1], "load")) {
		for (i = 2; i < argc; i++) {
			if (!strcmp(argv[i], "-n") || !strcmp(argv[i], "--dry-run"))
				dry = 1;
			else if (!strcmp(argv[i], "--no-start"))
				nostart = 1;
			else if (argv[i][0] == '-' || name)
				usage();
			else
				name = argv[i];
		}
		if (!name) usage();
		return cmd_restore(name, dry, nostart, 0);
	}
	if (argc == 3 && !strcmp(argv[1], "save")) return cmd_save(argv[2]);
	if (argc == 2 && !strcmp(argv[1], "list")) return cmd_list();
	if (argc == 3 && !strcmp(argv[1], "show")) return cmd_show(argv[2]);
	if (argc == 3 && !strcmp(argv[1], "delete")) return cmd_delete(argv[2]);
	if (argc == 4 && !strcmp(argv[1], "rename")) return cmd_rename(argv[2], argv[3]);
	if ((argc == 2 || argc == 3) && !strcmp(argv[1], "autostart"))
		return cmd_autostart(argc == 3 ? argv[2] : NULL);
	if (argc == 2 && !strcmp(argv[1], "login")) return cmd_login();
	usage();
	return 2;
}
