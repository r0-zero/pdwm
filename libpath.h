/* See LICENSE file for copyright and license details.
 *
 * pdwm reads its configuration from the user's libdwm-conf.so in ~/.config/phyos/pdwm.
 * That folder used to sit on LD_LIBRARY_PATH for the whole login (/etc/profile.d), so any
 * .so dropped there was loaded by every program. pdwm now puts it on the path for itself
 * only: it starts once with the system library, re-executes itself with the user's folder
 * first, and takes the folder off again before it starts any program.
 * Knows nothing about X, so the tests need only libc. */
#ifndef PDWM_LIBPATH_H
#define PDWM_LIBPATH_H

#include <stddef.h>

/* $XDG_CONFIG_HOME/phyos/pdwm, else $HOME/.config/phyos/pdwm; 0 / -1 */
int libpath_dir(char *out, size_t n);
/* "dir" or "dir:orig"; 0 / -1 when it does not fit */
int libpath_value(char *out, size_t n, const char *dir, const char *orig);
/* 1: the environment is set, re-execute now; 0: carry on (library already right) */
int libpath_prepare(void);
/* after the re-exec (or a failed one): LD_LIBRARY_PATH back to what the login had */
void libpath_restore(void);

#endif
