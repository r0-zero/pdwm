/* See LICENSE file for copyright and license details.
 *
 * Unit tests for libpath.c: the user's libdwm-conf.so folder goes on LD_LIBRARY_PATH for
 * pdwm's own re-exec only, never for the programs it starts.
 * Run with: make test-libpath
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../libpath.h"

static int failures;

#define CHECK(c)                                                                   \
	do {                                                                       \
		if (!(c)) {                                                        \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
			failures++;                                                \
		}                                                                  \
	} while (0)

static int same(const char *a, const char *b)
{
	return a && b && !strcmp(a, b);
}

static void test_value(void)
{
	char v[64];

	CHECK(libpath_value(v, sizeof v, "/h/.config/phyos/pdwm", NULL) == 0 &&
	      same(v, "/h/.config/phyos/pdwm"));
	CHECK(libpath_value(v, sizeof v, "/d", "/opt/lib") == 0 && same(v, "/d:/opt/lib"));
	CHECK(libpath_value(v, 4, "/dir", NULL) == -1);
}

static void test_dir(void)
{
	char d[256];

	setenv("HOME", "/home/u", 1);
	unsetenv("XDG_CONFIG_HOME");
	CHECK(libpath_dir(d, sizeof d) == 0 && same(d, "/home/u/.config/phyos/pdwm"));
	setenv("XDG_CONFIG_HOME", "/cfg", 1);
	CHECK(libpath_dir(d, sizeof d) == 0 && same(d, "/cfg/phyos/pdwm"));
}

static void test_cycle(void)
{
	char tmpl[] = "/tmp/pdwm-libpath-XXXXXX", dir[512], lib[600], want[700];
	FILE *f;

	CHECK(mkdtemp(tmpl) != NULL);
	setenv("XDG_CONFIG_HOME", tmpl, 1);
	snprintf(dir, sizeof dir, "%s/phyos", tmpl);
	mkdir(dir, 0700);
	snprintf(dir, sizeof dir, "%s/phyos/pdwm", tmpl);
	mkdir(dir, 0700);

	/* no user library: nothing to do, the system one is right */
	unsetenv("LD_LIBRARY_PATH");
	CHECK(libpath_prepare() == 0);
	CHECK(getenv("LD_LIBRARY_PATH") == NULL);

	snprintf(lib, sizeof lib, "%s/libdwm-conf.so", dir);
	f = fopen(lib, "w");
	CHECK(f != NULL);
	if (f)
		fclose(f);

	/* first start: re-exec with the folder first, the login's value kept aside */
	setenv("LD_LIBRARY_PATH", "/opt/lib", 1);
	CHECK(libpath_prepare() == 1);
	snprintf(want, sizeof want, "%s:/opt/lib", dir);
	CHECK(same(getenv("LD_LIBRARY_PATH"), want));
	/* after the re-exec: back to the login's value for every program pdwm starts */
	CHECK(libpath_prepare() == 0);
	CHECK(same(getenv("LD_LIBRARY_PATH"), "/opt/lib"));
	CHECK(getenv("PDWM_LIBPATH_DONE") == NULL && getenv("PDWM_LIBPATH_ORIG") == NULL);

	/* nothing set before: nothing set after */
	unsetenv("LD_LIBRARY_PATH");
	CHECK(libpath_prepare() == 1);
	CHECK(same(getenv("LD_LIBRARY_PATH"), dir));
	CHECK(libpath_prepare() == 0);
	CHECK(getenv("LD_LIBRARY_PATH") == NULL);

	/* the old /etc/profile.d line is still there: no re-exec, but programs don't get it */
	setenv("LD_LIBRARY_PATH", dir, 1);
	CHECK(libpath_prepare() == 0);
	CHECK(getenv("LD_LIBRARY_PATH") == NULL);
	snprintf(want, sizeof want, "%s:/opt/lib", dir);
	setenv("LD_LIBRARY_PATH", want, 1);
	CHECK(libpath_prepare() == 0);
	CHECK(same(getenv("LD_LIBRARY_PATH"), "/opt/lib"));
	/* a folder that only starts with the same letters is a different folder */
	snprintf(want, sizeof want, "%s2:/opt/lib", dir);
	setenv("LD_LIBRARY_PATH", want, 1);
	CHECK(libpath_prepare() == 1);
	libpath_restore();
	CHECK(same(getenv("LD_LIBRARY_PATH"), want));

	unlink(lib);
	rmdir(dir);
	snprintf(dir, sizeof dir, "%s/phyos", tmpl);
	rmdir(dir);
	rmdir(tmpl);
}

int main(void)
{
	test_value();
	test_dir();
	test_cycle();
	printf("test_libpath: %s\n", failures ? "FAIL" : "ok");
	return failures ? 1 : 0;
}
