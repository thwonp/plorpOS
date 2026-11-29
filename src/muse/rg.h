/* SPDX-License-Identifier: MIT */
/* ReplayGain (plorpos-rhfw): the level a file's tags ask for, as one
 * multiplier on the decoded samples. Tags only - nothing is measured here.
 *
 * REPLAYGAIN_TRACK/ALBUM_GAIN ("-6.20 dB") and _PEAK (0.0-1.0+) as ID3 TXXX,
 * Vorbis/FLAC comments, APE and MP4 freeform atoms all reach FFmpeg's metadata
 * under those names. Opus files carry R128_TRACK/ALBUM_GAIN instead: Q7.8 dB
 * relative to -23 LUFS, so +5 dB puts them on ReplayGain's -18 LUFS (89 dB)
 * reference (the Opus header's own output gain FFmpeg has already applied).
 * The peak caps the gain so the loudest sample stays at full scale. */
#ifndef MUSE_RG_H
#define MUSE_RG_H

#include <stdint.h>

enum { RG_OFF, RG_TRACK, RG_ALBUM };
#define RG_UNITY 65536                    /* Q16: 1.0 */

/* A tag's value, "" when the file has none (dec_tag's contract). */
typedef const char *(*rg_tag_fn)(void *ctx, const char *key);

/* The multiplier for `mode` (Track falls back to the album's gain and Album
 * to the track's), RG_UNITY when off or untagged. *db is what it comes to in
 * dB, or NAN when nothing was found. */
int rg_gain(rg_tag_fn tag, void *ctx, int mode, double *db);

/* Samples times q (Q16), saturated. */
void rg_apply(int16_t *s, int n, int q);

/* "track" / "album" -> RG_TRACK / RG_ALBUM; anything else RG_OFF. */
int rg_mode(const char *name);

#endif
