/* SPDX-License-Identifier: MIT */
#ifndef VIDEO_SESSION_H
#define VIDEO_SESSION_H

/* What passes between the launcher and the player (plorpos-b94k): two small
 * files, one written by each side, in tmpfs, 0600. key=value lines, a value to
 * the end of its line; unknown keys are ignored.
 *
 * The launcher writes the session before the run and passes its path as the
 * player's only argument. The address is a secret: the player reads the file,
 * unlinks it, and never logs or prints it.
 *
 *   url=  proxy=  title=  subtitle=  (second line: "S2 E5 - Name")
 *   start_ms=  (seek to it, on the item's own timeline)  dur_ms=  (0 unknown)
 *   converted=0|1       one audio track, subtitles in the picture; no sub=
 *   atrack=  strack=    "<0|1 this one is on> <language, - unknown> <name>", a line
 *                       for each track the server can convert with instead
 *   paused=0|1          to be shown paused
 *   notice=             a few words to show over the first picture
 *   has_next=0|1        the menu offers Next Episode
 *   next=               with second: the episode after, "S2 E6 - Name". At the end it
 *                       is offered for 10 s (state ended); untouched it is left
 *                       with next=1, touched or stopped, frozen or silenced without
 *   sub=  sub_on=0|1    a subtitle file to load beside it, and to show at once
 *   sink=               ALSA device, "" the default
 *   ca=                 certificate bundle
 *   alang=  slang=      preferred languages, "" none; slang "off": no subtitles
 *   turn=0|1|2          an upright panel: the picture turned left, right (vp_turn)
 *   abswap=0|1          Swap A and B in Menus (../abswap.h)
 *   second=0|1          on the RG DS's secondary beside the shelf or a game: a
 *                       window sway places, no pad, touch alone (vp_finger)
 *   hw=0|1              the A133P's video engine may decode it (../vidhw.h); what
 *                       it does not take is decoded in software
 *   status=             where the player writes its own file
 *
 * The player's status file, replaced whole by rename once a second and at
 * every change:
 *
 *   state=loading|playing|paused|ended|failed
 *   at_ms=  len_ms=
 *   why=                failed: one short sentence, no address in it
 *   next=0|1            left through Next Episode, or for the one offered
 *   alang=  slang=  turn=   as last chosen, to be kept
 *   aud=  sub=          the atrack and strack chosen, from 1; 0 as it was
 *   swap=0|1            left for those: the launcher plays on with them, from at_ms
 *   idle_ms=            paused, and no button for this long
 *   touches=            second: fingers put down so far
 *   edges=  edge=top|bottom|right   second: swipes in from an edge, which are the
 *                       launcher's, so far; and the last one's
 *   fast=0|1            wants the CPU at its full clock: more than 720 lines at 50 or
 *                       60 fps in the video engine
 *   gone=0|1            failed: `url` is of no more use, as a conversion's after
 *                       a sleep. The launcher asks for a new one, from at_ms
 *   paused=0|1          failed: it was paused, not asked to play
 *
 * plorp (Android) also has soft=0|1 in the session: not in MediaCodec, which hung
 * in it. VP_X_HUNG is that there.
 *
 * Exit status: 0 left or ended, 1 failed (state says which), or one of these:
 * the video engine did not answer any more, and mpv with it. at_ms is up to a
 * second old. The launcher keeps the video from the engine, as after a crash. */
enum {
	VP_X_HUNG = 3,       /* to be gone on with in software */
	VP_X_HUNG_LEFT = 4,  /* B was pressed, or it was told to end, meanwhile */
};

#endif
