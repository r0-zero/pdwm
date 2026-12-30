/* See LICENSE file for copyright and license details. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libpath.h"

#define ENV_DONE "PDWM_LIBPATH_DONE"
#define ENV_ORIG "PDWM_LIBPATH_ORIG"

int
libpath_dir(char *out, size_t n)
{
	const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	int r;

	if (xdg && *xdg)
		r = snprintf(out, n, "%s/phyos/pdwm", xdg);
	else if (home && *home)
		r = snprintf(out, n, "%s/.config/phyos/pdwm", home);
	else
		return -1;
	return r < 0 || (size_t)r >= n ? -1 : 0;
}

int
libpath_value(char *out, size_t n, const char *dir, const char *orig)
{
	int r;

	if (orig && *orig)
		r = snprintf(out, n, "%s:%s", dir, orig);
	else
		r = snprintf(out, n, "%s", dir);
	return r < 0 || (size_t)r >= n ? -1 : 0;
}

/* orig starts with dir as its own first entry */
static const char *
after_first(const char *orig, const char *dir)
{
	size_t n = strlen(dir);

	if (!orig || strncmp(orig, dir, n))
		return NULL;
	if (orig[n] == '\0')
		return "";
	if (orig[n] == ':')
		return orig + n + 1;
	return NULL;
}

void
libpath_restore(void)
{
	const char *orig = getenv(ENV_ORIG);

	if (orig && *orig)
		setenv("LD_LIBRARY_PATH", orig, 1);
	else
		unsetenv("LD_LIBRARY_PATH");
	unsetenv(ENV_ORIG);
	unsetenv(ENV_DONE);
}

int
libpath_prepare(void)
{
	char dir[4096], lib[4200], val[8192];
	const char *orig = getenv("LD_LIBRARY_PATH"), *rest;

	if (getenv(ENV_DONE)) {
		libpath_restore();
		return 0;
	}
	if (libpath_dir(dir, sizeof dir) < 0)
		return 0;
	snprintf(lib, sizeof lib, "%s/libdwm-conf.so", dir);
	if (access(lib, R_OK))
		return 0; /* no user config: the system library is the right one */
	if ((rest = after_first(orig, dir))) {
		/* an old login profile already put the folder first: keep the library it
		 * loaded, but don't hand the folder on to the programs pdwm starts */
		if (*rest)
			setenv("LD_LIBRARY_PATH", rest, 1);
		else
			unsetenv("LD_LIBRARY_PATH");
		return 0;
	}
	if (libpath_value(val, sizeof val, dir, orig) < 0)
		return 0;
	setenv(ENV_ORIG, orig ? orig : "", 1);
	setenv(ENV_DONE, "1", 1);
	setenv("LD_LIBRARY_PATH", val, 1);
	return 1;
}
