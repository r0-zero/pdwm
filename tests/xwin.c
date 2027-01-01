/* A test window: xwin CLASS [CHILDCLASS]. With CHILDCLASS a child process opens a
 * second window after a line arrives on stdin, like a program started from a terminal.
 * Prints each window id. */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <unistd.h>

static void show(const char *class)
{
	Display *d = XOpenDisplay(NULL);
	XClassHint ch = { (char *)class, (char *)class };
	XEvent e;
	Window w;

	if (!d) _exit(1);
	w = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 200, 100, 0, 0, 0);
	XSetClassHint(d, w, &ch);
	XStoreName(d, w, class);
	XMapWindow(d, w);
	XFlush(d);
	printf("%lu\n", w);
	fflush(stdout);
	for (;;) XNextEvent(d, &e);
}

int main(int argc, char **argv)
{
	char line[8];

	if (argc < 2) return 2;
	if (argc > 2 && fork() == 0) {
		if (!fgets(line, sizeof line, stdin)) _exit(1);
		show(argv[2]);
	}
	show(argv[1]);
}
