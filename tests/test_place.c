/* See LICENSE file for copyright and license details.
 *
 * Unit tests for place.c, the one-shot window placements behind IPC "place".
 * Run with: make test-place
 */
#include <stdio.h>
#include <string.h>

#include "../place.h"

static int failures;

#define CHECK(c)                                                                   \
	do {                                                                       \
		if (!(c)) {                                                        \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
			failures++;                                                \
		}                                                                  \
	} while (0)

static void test_match(void)
{
	const char *err = NULL;
	const Place *list;
	Place p;
	unsigned int a, b, c;

	place_remove(0);
	CHECK(place_add(NULL, "", NULL, 1, -1, -1, 0, 100, &err) == 0 && strstr(err, "needs"));
	CHECK(place_add("firefox", NULL, NULL, 0, -1, -1, 0, 100, &err) == 0 && strstr(err, "tag"));

	a = place_add("firefox", NULL, NULL, 1 << 1, -1, -1, 0, 100, &err);
	b = place_add("St", "st-256color", NULL, 1 << 2, 1, 1, 0, 100, &err);
	c = place_add(NULL, NULL, "htop", 1 << 3, -1, 0, 0, 100, &err);
	CHECK(a && b == a + 1 && c == b + 1);
	CHECK(place_list(100, &list) == 3 && list[0].id == a);

	/* class is exact, not a substring: "St" must not take "Steam" */
	CHECK(!place_take("Steam", "st-256color", "", 101, &p));
	CHECK(!place_take("St", "other", "", 101, &p));
	CHECK(place_take("St", "st-256color", "~", 101, &p) && p.id == b && p.tags == 1 << 2 &&
	      p.monitor == 1 && p.floating == 1);
	CHECK(!place_take("St", "st-256color", "~", 101, &p)); /* one shot */

	/* title is a substring; NULL strings count as "" */
	CHECK(!place_take(NULL, NULL, NULL, 101, &p) || p.id != c);
	CHECK(place_list(101, &list) == 2);
	CHECK(place_take("Alacritty", "x", "htop - load", 101, &p) && p.id == c && p.floating == 0);
	CHECK(place_take("firefox", "Navigator", "Mozilla Firefox", 101, &p) && p.id == a &&
	      p.monitor == -1 && p.floating == -1);
	CHECK(place_list(101, &list) == 0);
}

static void test_order_and_expiry(void)
{
	const char *err = NULL;
	const Place *list;
	Place p;
	unsigned int a, b;
	int i;

	place_remove(0);
	/* two windows of one class: placements go in the order they were added */
	a = place_add("St", NULL, NULL, 1 << 1, -1, -1, 0, 0, &err);
	b = place_add("St", NULL, NULL, 1 << 4, -1, -1, 0, 0, &err);
	CHECK(place_take("St", "st", "a", 1, &p) && p.id == a && p.tags == 1 << 1);
	CHECK(place_take("St", "st", "b", 1, &p) && p.id == b && p.tags == 1 << 4);

	/* default ttl 60 s, capped at 600 s */
	a = place_add("x", NULL, NULL, 1, -1, -1, 0, 0, &err);
	b = place_add("y", NULL, NULL, 1, -1, -1, 5000, 0, &err);
	CHECK(place_list(59, &list) == 2);
	CHECK(place_list(61, &list) == 1 && list[0].id == b);
	CHECK(!place_take("x", "", "", 61, &p));
	CHECK(place_list(601, &list) == 0);

	/* remove one, remove all */
	a = place_add("x", NULL, NULL, 1, -1, -1, 0, 0, &err);
	b = place_add("y", NULL, NULL, 1, -1, -1, 0, 0, &err);
	CHECK(place_remove(a) == 1 && place_remove(a) == 0);
	CHECK(place_list(1, &list) == 1 && list[0].id == b);
	place_add("z", NULL, NULL, 1, -1, -1, 0, 0, &err);
	CHECK(place_remove(0) == 2);

	/* full table */
	for (i = 0; i < PLACE_MAX; i++) CHECK(place_add("f", NULL, NULL, 1, -1, -1, 0, 0, &err));
	CHECK(!place_add("f", NULL, NULL, 1, -1, -1, 0, 0, &err) && strstr(err, "too many"));
	place_remove(0);

	/* too long matcher */
	{
		char big[PLACE_STRMAX + 1];
		memset(big, 'a', sizeof big - 1);
		big[sizeof big - 1] = '\0';
		CHECK(!place_add(big, NULL, NULL, 1, -1, -1, 0, 0, &err) && strstr(err, "long"));
	}
	CHECK(place_now() > 0);
}

int main(void)
{
	test_match();
	test_order_and_expiry();
	printf("test_place: %s\n", failures ? "FAIL" : "ok");
	return failures ? 1 : 0;
}
