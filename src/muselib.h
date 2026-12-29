/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_MUSELIB_H
#define TORTOS_MUSELIB_H

#include <stdbool.h>
#include <stddef.h>

#include "library.h"

/* What is in /mnt/SDCARD/Music and /mnt/SDCARD/Audiobooks, as Muse's screen
 * browses it: artists, their albums, and each album's tracks. A book is an
 * album that came from Audiobooks - an author, the book, its files - and is
 * read by the same two shapes; what differs is what the launcher does with it.
 *
 * READ FROM THE FOLDERS, NOT THE TAGS. The launcher does not link FFmpeg - the
 * daemon does, and asking it about every file on the card would be a request
 * per track on the way into a screen. Folder and file names are what the card
 * is organized by anyway, and they are what the person who filled it chose.
 * The one exception is the order an album plays in, which reads track numbers,
 * only when that album is opened or played (ml_play_order).
 *
 * Two shapes are understood:
 *
 *   Music/<artist>/<album>/<tracks>    the ordinary one
 *   Music/<name>/<tracks>              a folder of tracks with no artist above
 *                                      it - a podcast, a compilation - which is
 *                                      its own artist with one album
 *
 * The scan sorts tracks by file name, which puts "01 ..." before "02 ..."; the
 * number is then taken off the name that is shown. Pure: directory and file
 * reads and nothing else, so tools/muselib-check.c can hand it a folder and
 * look. */

typedef struct { char name[128]; char path[LIB_PATH]; } ml_track;
/* `singles`: Music/Singles, the songs the launcher moved there from the top of
 * Music/, where they were in no folder and so on no shelf (Eric's call,
 * 2026-10-05). An ordinary album in every way but one: it is no record, so
 * Album Art leaves it alone, and its cover is the one the launcher puts at
 * Music/.media/Singles.png. */
typedef struct { char name[128]; int first, n; bool book, singles; } ml_album;  /* tracks[first..] */
#define ML_SINGLES "Singles"
/* Music/Plex, Music/Jellyfin: albums downloaded from a music server,
 * <artist>/<album> under it (plorpos-1lw, plorpos-vgr.13). */
#define ML_PLEX     "Plex"
#define ML_JELLYFIN "Jellyfin"
typedef struct { char name[128]; int first, n; bool book; } ml_artist; /* albums[first..] */

typedef struct {
	ml_artist *artists; int nartists;
	ml_album  *albums;  int nalbums;
	ml_track  *tracks;  int ntracks;
} ml_lib;

/* Scan `root`. False only when the folder is not there; an empty folder is an
 * empty library and true. `path` in each track is relative to `root`. */
bool ml_scan(const char *root, ml_lib *out);

/* Both of a card's folders into one library: <card>/Music, then
 * <card>/Audiobooks, whose albums and artists are marked `book`. One library
 * rather than two, so that "which album is this track in" has one answer
 * whichever kind is playing. Paths are relative to the card - "Music/..." and
 * "Audiobooks/..." - and so is everything built from them. False only when
 * neither folder is there. */
bool ml_scan_card(const char *card, ml_lib *out);

/* How many albums of one kind: books, or music. */
int ml_count(const ml_lib *l, bool books);
void ml_free(ml_lib *lib);

/* Whether a file name is audio Muse plays, by extension. */
bool ml_is_audio(const char *name);

/* The disc and track number in a file's tags: ID3v2 (TRCK, TPOS), MP4 (trkn,
 * disk), Vorbis comments in FLAC and Ogg, WAV's. False with no track number;
 * no disc number is disc 1. */
bool ml_track_number(const char *path, int *disc, int *track);

/* The order album `al` plays in: out[k] is the offset from its first track of
 * the k-th to be heard, for each of its n. By disc and track when every file
 * has a track number and no two the same; otherwise, and for Singles, by
 * name, as scanned. Reads the files' tags, so ask when the album is opened, not for
 * the shelf. */
void ml_play_order(const char *root, const ml_lib *l, int al, int *out);

/* The name a track is shown by: no extension, and no leading track number -
 * "03 High And Dry.mp3" is "High And Dry". */
void ml_track_name(const char *file, char *out, int n);

/* Names made plain, to rename to (Tidy names, on the transfer page): words
 * joined by dots or underscores get spaces. A file keeps its track number and
 * its extension: "01..American.Music.mp3" is "01 American Music.mp3". An
 * `album`'s folder also loses its `artist` in front (NULL for none), a release
 * year and what follows it, and words like FLAC and 320kbps; an artist's only
 * gets its spaces. False when there is nothing to change. */
bool ml_tidy_file(const char *name, char *out, size_t n);
bool ml_tidy_folder(const char *name, bool album, const char *artist, char *out, size_t n);

/* What names the SONG at card-relative `rel` ("Music/<artist>/<album>/<file>",
 * or "Music/Plex/..." for a download) in the play counts: artist/album/title,
 * lower case, no track number. False for anything else. */
bool ml_song_key(const char *rel, char *out, size_t n);

/* The audio files in one folder, in the scan's order, for ml_list_free. */
int  ml_list_files(const char *dir, char ***out);
void ml_list_free(char **v, int n);

/* The album `track` - a path relative to the root - is in, or -1. By folder,
 * not by name: two artists can each have a "Greatest Hits", and the folder is
 * the one thing that tells them apart. */
int ml_album_of(const ml_lib *l, const char *track);

/* Where album `al`'s cover is kept, without its extension: in a .media folder
 * beside the album's own, named after it - the way box art sits in
 * Roms/<system>/.media. Music/Radiohead/The Bends keeps its cover in
 * Music/Radiohead/.media/The Bends.jpg, and a folder of tracks straight under
 * the root keeps its in Music/.media. The scan skips dot folders, so a .media
 * is never taken for an album. "" for an album with no tracks. */
void ml_cover_base(const char *root, const ml_lib *l, int al, char *out, size_t n);

/* A folder that has gone takes its cover with it (plorpos-5tm.14): the one
 * ml_cover_base keeps beside it, <parent>/.media/<name>.jpg|png, and the
 * .media once that empties it. Then the parent goes if that left it empty,
 * and its cover, on up - but never `stop` (Audiobooks, Music/<server>) or above.
 * Nothing else is removed: those two names and empty folders only. */
void ml_prune_up(const char *dir, const char *stop);

/* A picture kept in album `al`'s own folder: cover or folder, .jpg or .png,
 * in any case, and failing those the folder's only picture - a book is often
 * a folder of files and one image named after the book. For an album whose
 * files carry no picture of their own. */
bool ml_folder_image(const char *root, const ml_lib *l, int al, char *out, size_t n);

/* The orders Muse's shelf can be in, which its menu's Sort By steps through.
 *
 * By artist is the folder's own order, the scan's: artists alphabetically,
 * then each one's albums. By album is the same albums by their own titles, the
 * artist breaking a tie - two artists can each have a "Greatest Hits". Case
 * does not count and leading articles do, in both, as on a games shelf.
 *
 * By year is newest first, by the year each album's tags give it. The scan
 * knows no years - the tags are read by the daemon, not here - so the caller
 * hands them in; an album with none, or none known yet, goes after every
 * dated one, and albums of one year stay in artist order (plorpos-xav).
 * Nothing orders by listening: Muse keeps no record of what was played. */
typedef enum { ML_BY_ARTIST, ML_BY_ALBUM, ML_BY_YEAR, ML_ORDERS } ml_order;

/* What the setting stores, and what the menu row shows - which for books is
 * Author and Title, the same two orders under the names a book goes by. */
const char *ml_order_name(ml_order o);
const char *ml_order_label(ml_order o, bool books);
/* The order a stored name is. By artist for one it does not know. */
ml_order ml_order_index(const char *name);

/* The shelf of one kind in order `by`: out[k] is the album card k is, for
 * every album that is a book or is not, as `books` says. `years` is each
 * album's year, 0 or less for none, for the year order; NULL is none known.
 * Returns how many. Out of memory it is the scan's order, which is a shelf and
 * not a wrong one. */
int ml_shelf_order(const ml_lib *l, ml_order by, bool books, const int *years, int *out);

/* Muse+ UI Settings > Ignore Leading Articles (plorpos-uplc): when set, the
 * name lists sort and letter-jump as if "The ", "A " or "An " were not there
 * ("The Strokes" under S). The shown name never changes. Off by default. */
extern bool ml_ignore_articles;
/* The part of a name its order goes by: past a leading article when set. */
const char *ml_sort_name(const char *s);
/* strcasecmp on ml_sort_name of both. */
int ml_namecmp(const char *a, const char *b);

#endif
