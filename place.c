/* See LICENSE file for copyright and license details. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "place.h"

static Place places[PLACE_MAX];
static int nplaces;
static unsigned int nextid = 1;

double place_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void expire(double now)
{
	int i, j;

	for (i = j = 0; i < nplaces; i++)
		if (places[i].expires > now) places[j++] = places[i];
	nplaces = j;
}

static int copy(char *dst, const char *src)
{
	if (!src) src = "";
	if (strlen(src) >= PLACE_STRMAX) return -1;
	strcpy(dst, src);
	return 0;
}

unsigned int place_add(const char *class, const char *instance, const char *title,
		       unsigned int tags, int monitor, int floating, double ttl, double now,
		       const char **err)
{
	Place *p;

	expire(now);
	if ((!class || !*class) && (!instance || !*instance) && (!title || !*title)) {
		*err = "a placement needs \"class\", \"instance\" or \"title\"";
		return 0;
	}
	if (!tags) {
		*err = "a placement needs a tag";
		return 0;
	}
	if (nplaces == PLACE_MAX) {
		*err = "too many waiting placements";
		return 0;
	}
	if (ttl <= 0) ttl = PLACE_TTL_DEFAULT;
	if (ttl > PLACE_TTL_MAX) ttl = PLACE_TTL_MAX;
	p = &places[nplaces];
	memset(p, 0, sizeof *p);
	if (copy(p->class, class) || copy(p->instance, instance) || copy(p->title, title)) {
		*err = "matcher too long";
		return 0;
	}
	p->tags = tags;
	p->monitor = monitor < 0 ? -1 : monitor;
	p->floating = floating < 0 ? -1 : !!floating;
	p->expires = now + ttl;
	p->id = nextid++;
	if (!nextid) nextid = 1;
	nplaces++;
	return p->id;
}

static int matches(const Place *p, const char *class, const char *instance, const char *title)
{
	if (*p->class && strcmp(p->class, class ? class : "")) return 0;
	if (*p->instance && strcmp(p->instance, instance ? instance : "")) return 0;
	if (*p->title && !strstr(title ? title : "", p->title)) return 0;
	return 1;
}

int place_take(const char *class, const char *instance, const char *title, double now,
	       Place *out)
{
	int i;

	expire(now);
	for (i = 0; i < nplaces; i++) {
		if (!matches(&places[i], class, instance, title)) continue;
		*out = places[i];
		memmove(&places[i], &places[i + 1], (nplaces - i - 1) * sizeof *places);
		nplaces--;
		return 1;
	}
	return 0;
}

int place_remove(unsigned int id)
{
	int i, n = 0;

	if (!id) {
		n = nplaces;
		nplaces = 0;
		return n;
	}
	for (i = 0; i < nplaces; i++)
		if (places[i].id == id) {
			memmove(&places[i], &places[i + 1], (nplaces - i - 1) * sizeof *places);
			nplaces--;
			return 1;
		}
	return 0;
}

int place_list(double now, const Place **list)
{
	expire(now);
	*list = places;
	return nplaces;
}
