/* See LICENSE file for copyright and license details.
 *
 * One-shot window placements: "the next window with this class goes to tag 3".
 * pdwm-layout adds one per program it starts (IPC "place"), and applyrules()
 * takes the first one that matches a new window, so the window opens on its
 * tag instead of opening on the current tag and moving afterwards.
 *
 * A placement matches when every matcher it has matches: class and instance
 * exactly (WM_CLASS), title as a substring. Unused placements expire.
 * This file knows nothing about X or pdwm.
 */
#pragma once

#define PLACE_MAX 64
#define PLACE_STRMAX 256
#define PLACE_TTL_DEFAULT 60.0
#define PLACE_TTL_MAX 600.0

typedef struct {
	unsigned int id;
	char class[PLACE_STRMAX]; /* "" matches any */
	char instance[PLACE_STRMAX];
	char title[PLACE_STRMAX];
	unsigned int tags; /* bit mask, never 0 */
	int monitor; /* -1 keeps the monitor applyrules chose */
	int floating; /* -1 keeps, 0 tiled, 1 floating */
	double expires; /* place_now() seconds */
} Place;

/* Monotonic clock in seconds */
double place_now(void);

/* Returns the new placement's id (from 1), or 0 with *err set. */
unsigned int place_add(const char *class, const char *instance, const char *title,
		       unsigned int tags, int monitor, int floating, double ttl, double now,
		       const char **err);

/* Removes the first live placement matching the window and copies it to out.
 * NULL strings count as "". Returns 1 when one matched. */
int place_take(const char *class, const char *instance, const char *title, double now,
	       Place *out);

/* Removes one placement (id > 0) or all (id == 0); returns how many went. */
int place_remove(unsigned int id);

/* Live placements, oldest first: returns the count and points *list at them
 * (valid until the next place_* call). */
int place_list(double now, const Place **list);
