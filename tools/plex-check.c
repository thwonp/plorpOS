/* SPDX-License-Identifier: MIT */
/* Host check for src/plexparse.c (plorpos-v5ex): Plex's track listings -
 * the sync's pages and Shuffle All's sort=random batch - read into the
 * index's records. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/plexparse.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* /library/sections/1/all?type=10&sort=random&X-Plex-Container-Size=3, its
 * shape as Plex 1.43 sends it (ids made up): keys as strings or numbers. */
static const char RANDOM[] =
	"{\"MediaContainer\":{\"size\":3,\"totalSize\":47442,\"offset\":0,\"Metadata\":["
	/* a track of an album: the album's artist, a FLAC */
	"{\"ratingKey\":\"91001\",\"key\":\"/library/metadata/91001\",\"parentRatingKey\":\"91000\","
	"\"grandparentRatingKey\":\"90000\",\"type\":\"track\",\"title\":\"Brink of Time\","
	"\"grandparentTitle\":\"Chrono\",\"parentTitle\":\"Orchestral\",\"parentYear\":2019,"
	"\"parentThumb\":\"/library/metadata/91000/thumb/1\",\"index\":5,\"parentIndex\":1,"
	"\"duration\":167000,\"updatedAt\":1765000000,"
	"\"Media\":[{\"id\":1,\"Part\":[{\"id\":2,\"key\":\"/library/parts/2/1765000000/file.flac\"}]}]},"
	/* numbers for keys, a guest artist, a tab in the title, disc 2 */
	"{\"ratingKey\":91002,\"parentRatingKey\":91010,\"grandparentRatingKey\":90010,"
	"\"title\":\"Two\\tWords\",\"originalTitle\":\"Main feat. Guest\",\"grandparentTitle\":\"Main\","
	"\"parentTitle\":\"Album\",\"index\":3,\"parentIndex\":2,\"duration\":200000,\"updatedAt\":1765000100,"
	"\"Media\":[{\"Part\":[{\"key\":\"/library/parts/3/1/file.mp3\"}]}]},"
	/* no file part: not a track Muse can play */
	"{\"ratingKey\":\"91003\",\"parentRatingKey\":\"91020\",\"grandparentRatingKey\":\"90020\","
	"\"title\":\"Ghost\",\"Media\":[]}"
	"]}}";

static void random_reply(void)
{
	msrv_set s = { 0 };
	int n = plex_tracks_parse(RANDOM, sizeof RANDOM - 1, &s);

	CHECK(n == 2 && s.n == 2, "2 playable tracks, got %d", n);
	if (s.n < 2) return;
	CHECK(s.r[0].key == 91001 && s.r[0].album == 91000 && s.r[0].artist == 90000, "keys %d %d %d",
	      s.r[0].key, s.r[0].album, s.r[0].artist);
	CHECK(!strcmp(s.r[0].title, "Brink of Time") && !strcmp(s.r[0].album_t, "Orchestral") &&
	      !strcmp(s.r[0].artist_t, "Chrono") && !s.r[0].tartist[0], "names %s / %s / %s / %s",
	      s.r[0].title, s.r[0].album_t, s.r[0].artist_t, s.r[0].tartist);
	CHECK(!strcmp(s.r[0].part, "/library/parts/2/1765000000/file.flac"), "part %s", s.r[0].part);
	CHECK(s.r[0].year == 2019 && s.r[0].idx == 5 && s.r[0].disc == 1 && s.r[0].dur == 167000,
	      "year %d idx %d disc %d dur %d", s.r[0].year, s.r[0].idx, s.r[0].disc, s.r[0].dur);
	CHECK(s.r[1].key == 91002 && s.r[1].disc == 2, "numeric keys: %d disc %d", s.r[1].key, s.r[1].disc);
	CHECK(!strcmp(s.r[1].tartist, "Main feat. Guest"), "own artist %s", s.r[1].tartist);
	CHECK(!strchr(s.r[1].title, '\t'), "tab cleaned: %s", s.r[1].title);
	CHECK(!strcmp(s.r[1].album_t, "Album") && !s.r[1].thumb[0] && s.r[1].year == 0, "no art, no year");
	CHECK(s.since == 1765000100, "newest change %ld", s.since);
	for (int i = 0; i < s.n; i++) msrv_rec_free(&s.r[i]);
	free(s.r);
}

static void odd(void)
{
	static const char EMPTY[] = "{\"MediaContainer\":{\"size\":0}}";
	static const char HTML[] = "<html>401 Unauthorized</html>";
	msrv_set s = { 0 };

	CHECK(plex_tracks_parse(EMPTY, sizeof EMPTY - 1, &s) == 0 && s.n == 0, "an empty section: none");
	CHECK(plex_tracks_parse(HTML, sizeof HTML - 1, &s) == -1, "not a listing: -1");
	free(s.r);
}

/* msrv_rec_free is msrv.c's; the check links no msrv.c. */
void msrv_rec_free(msrv_rec *x)
{
	free(x->title); free(x->tartist); free(x->album_t);
	free(x->artist_t); free(x->thumb); free(x->part);
	memset(x, 0, sizeof *x);
}

int main(void)
{
	random_reply();
	odd();
	if (fails) { printf("plex-check: %d failed\n", fails); return 1; }
	printf("plex-check: ok\n");
	return 0;
}
