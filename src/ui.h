/* SPDX-License-Identifier: MIT */
#ifndef TORTOS_UI_H
#define TORTOS_UI_H

#include <SDL.h>
#include <SDL_ttf.h>
#include <stdbool.h>
#include "vscroll.h"

/* The look: near-black, one accent per system, and nothing on screen that is
 * not either a card, the name of what is under the cursor, or a rail saying
 * where you are in the list. */

#define UI_BG_R 7
#define UI_BG_G 8
#define UI_BG_B 12

/* Four steps, brightest first. A list is read at all of them at once, so the
 * gaps have to be wide enough to rank the rows and narrow enough that the
 * quietest step is still text rather than texture. SOFT is where an ordinary
 * unselected row sits: selection is said by the highlight behind it, not by
 * dimming everything else down to it. */
#define UI_TEXT      ((SDL_Color){ 237, 237, 242, 255 })
#define UI_TEXT_SOFT ((SDL_Color){ 198, 201, 214, 255 })
#define UI_TEXT_DIM  ((SDL_Color){ 148, 153, 172, 255 })

/* plorpOS purple: 0x8A5CD6 (plorpos-8m1.2; TortOS's cyan, 0x3DD6FF, before
 * it). The one accent - menu chrome, volume OSD, earned achievements; it is
 * tools/markdef.py's PURPLE. The names stay UI_CYAN_* so every user of the
 * accent moved with this one edit. The per-system accents come from
 * systems.cfg and are a separate thing. */
#define UI_CYAN_R 138
#define UI_CYAN_G 92
#define UI_CYAN_B 214

/* An earned achievement, in the cheevos list and on its detail card.
 *
 * The TortOS cyan rather than the system accent, which is what this used to
 * be. The accent only ever reached the SELECTED row's points, so every other
 * earned row was separated from an unearned one by a single brightness step
 * and the list could not be scanned at all. Worse on the dark accents - Game
 * Boy 7E9B47, Master System C12216, NES C4443A - against a near-black panel.
 * Cyan is the one hue none of the eleven accents occupies, so an earned row
 * reads the same on every system. */
#define UI_EARNED     ((SDL_Color){ UI_CYAN_R, UI_CYAN_G, UI_CYAN_B, 255 })
#define UI_EARNED_RGB 0x8A5CD6u

/* One thickness for every horizontal indicator: the settings line across the
 * top and the position rail across the bottom are the same bar in two places,
 * so they are the same weight. */
#define UI_BAR_H 6

/* The settings line is tinted by which setting it is. Brightness is the color
 * of light, volume is the launcher's own cyan -- fixed per function rather
 * than taken from the system accent, which would make one control change
 * color as you scrolled past it. */
#define UI_OSD_BRIGHT ((SDL_Color){ 255, 206, 128, 255 })
#define UI_OSD_VOLUME ((SDL_Color){ UI_CYAN_R, UI_CYAN_G, UI_CYAN_B, 255 })

bool ui_init(SDL_Renderer *r, const char *font_path);
void ui_quit(void);
/* A face (UI Settings > Header Font / Body Font, plorpos-8m1.3 and
 * plorpos-3yv.60): the file and its width correction, for the headings (head)
 * or every other role. Kept across ui_init, so a screen that tears the UI down
 * and brings it back keeps it; when the fonts are open, they are reopened at
 * once and the text drawn from the old face dropped. NULL path: ui_init's own
 * (head.ttf, or the font it was given), from the next ui_init. size: UI
 * Settings > Fonts' Header or Body Size, 1.0 = 100% (plorpos-bn9.6). */
void ui_set_face(bool head, const char *path, float scale, float size);

/* The type scale. One base size, a multiplier per role, and a global user
 * scale over the top -- so retuning a role is one number here instead of a
 * size hunted down at every call site, and the whole scale can move together,
 * which on a panel this dense is usually what is wanted.
 *
 * UI_F_CARD is drawn into the 512px-wide generated card rather than onto the
 * screen, so it is sized for the card and not for the panel. */
typedef enum {
	UI_F_TITLE,   /* the name of the thing under the cursor */
	UI_F_MENU,    /* menu rows */
	UI_F_LABEL,   /* headings, slot names */
	UI_F_META,    /* counts, timestamps -- the quiet line */
	UI_F_CARD,
	UI_F_BADGE,   /* the battery's number, small enough for the corner */
	UI_F_LIST,    /* a game shelf's rows on the Gamelist Layout lists */
	UI_F_COLTITLE,/* the title over a portrait column's card: bold at the menu
	               * size (plorpos-auv.14); portrait screens only, else UI_F_TITLE */
	UI_F_COUNT
} ui_font_role;

/* The font for a role. One size: the Text Size setting is gone, and src/ui.c
 * says why. */
TTF_Font *ui_font(ui_font_role role);
/* Baseline-to-baseline distance for a role, the unit menu rows are laid out in. */
int ui_font_line(ui_font_role role);

/* The height of a line's box, which is not its line skip: menu_draw sizes a
 * one-line note by this, and a screen that wants to know whether its rows fit
 * has to ask the same question the same way. */
int ui_font_height(ui_font_role role);

/* A font's own metrics, in layout units like everything else here. Fonts
 * are opened at the panel's pixel size (see plat_scale), so SDL_ttf's answers
 * are in pixels; these are what to ask instead. Descent is negative, as
 * SDL_ttf's is. Cap is the height of 'H' above the baseline - the top of the
 * ink - or the ascent if the font has no 'H'. */
int ui_font_box(TTF_Font *f);
int ui_font_ascent(TTF_Font *f);
int ui_font_descent(TTF_Font *f);
int ui_font_cap(TTF_Font *f);

/* Draw text with its top-left at (x,y). anchor: -1 left, 0 center, 1 right,
 * applied to x. Returns the drawn width. Rendering is cached per (font,
 * string), so redrawing the same title every frame costs one blit. */
int ui_text(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int y,
            int anchor, SDL_Color col);

/* The same color at a fraction of its opacity, for text that fades in or out.
 * Clamped, so a caller doing its own easing cannot overshoot into a wrapped
 * alpha byte. */
static inline SDL_Color ui_fade(SDL_Color c, float k)
{
	if (k < 0.0f) k = 0.0f;
	if (k > 1.0f) k = 1.0f;
	c.a = (Uint8)(c.a * k + 0.5f);
	return c;
}
int ui_text_width(TTF_Font *f, const char *s);

/* ui_text with every digit the same width, the way tabular figures are: for a
 * number that changes while it is on screen, so a clock ticking from 1:19 to
 * 1:20 does not shift what is beside it. Josefin Sans has proportional digits
 * and no tnum feature to turn on - measured 2026-09-28, a 1 is 329 units wide
 * and a 0 is 623 - so each digit is drawn centered in a cell as wide as the
 * widest one, and everything else in the string as it always is. */
int ui_text_tabular(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int y,
                    int anchor, SDL_Color col);
int ui_text_tabular_width(TTF_Font *f, const char *s);

/* When the next frame is needed: the earliest moment something already on
 * screen will look different with nobody touching anything - a card mid-move,
 * the tint still easing, a long title about to scroll, the volume line about
 * to go. UI_REDRAW_NEVER means nothing drawn in the last frame changes by
 * itself.
 *
 * Gathered WHILE drawing, because the things that move are the things that
 * know they are moving. A loop resets it before it draws (ui_redraw_reset),
 * every drawing path that animates pulls it earlier (ui_redraw_at), and the
 * loop then only draws again once it has come due (ui_redraw_due) or there
 * was input. ui_pingpong and ui_scrollthrough report for themselves, so
 * every marquee and every scrolling panel is covered without its caller
 * having to remember.
 *
 * It lives here rather than in one screen because every screen needs it
 * (plorpos-7ny.39): only the shelf used it, and every other loop drew and
 * presented every pass while idle - a menu over a paused game cost as much
 * CPU as the game itself. Times are plat_now_ms. */
#define UI_REDRAW_NEVER 0xFFFFFFFFu
void ui_redraw_at(unsigned ms);
void ui_redraw_now(void);
void ui_redraw_reset(void);
bool ui_redraw_due(unsigned now);

/* One screen loop's place in that rule. Zeroed, its first pass draws. */
typedef struct { unsigned last_pass, last_draw, shown; } ui_pace;

/* How long a loop sleeps on a pass it does not draw. See main.c's
 * IDLE_POLL_MS for why it polls rather than waits. */
#define UI_IDLE_POLL_MS 16

/* Whether a screen loop draws this pass: when `touched` (input, or anything
 * else the caller knows changed), on its first pass or the first after
 * something else had the screen, when ui_redraw_at has come due, when
 * `shown` - a fingerprint of what the screen would draw, 0 if it has none -
 * differs from the last frame's, and once a second regardless. On true the
 * schedule is reset, BEFORE anything is drawn, because what animates re-arms
 * it while drawing. On false the caller sleeps UI_IDLE_POLL_MS. */
bool ui_draw_due(ui_pace *p, bool touched, unsigned shown);

/* The ping-pong offset a marquee is at, in pixels, for `phase` ms into it.
 * Exposed so a panel that scrolls itself vertically keeps the same timing as
 * a title that scrolls sideways. */
int ui_pingpong(int over, unsigned phase);

/* How many ms until ui_pingpong's answer for `over` next changes, from `phase`:
 * 0 while it is moving, the rest of the hold while it is standing still.
 *
 * So a caller that only draws when something changes can sleep through the
 * holds. A marquee ping-pongs for as long as its title is focused, and without
 * this it would keep the whole screen redrawing at the refresh rate the entire
 * time, through 1.4s of stillness at one end and 0.9s at the other. */
unsigned ui_pingpong_wait(int over, unsigned phase);

/* Copy `src` into `dst`, shortened with an ellipsis until it fits `maxw`
 * pixels in `f`. Bytes are stepped back one at a time and then walked off any
 * UTF-8 continuation, so a multi-byte character is never cut in half.
 *
 * One implementation because there is one rule. This lived inside notice.c,
 * where a name too long for an overlay had to be trimmed; the box art screen
 * needs exactly the same thing for a ROM name too long for a panel, and a
 * second copy would be a second set of decisions about where the dots go. */
void ui_fit_text(TTF_Font *f, const char *src, char *dst, size_t dstn,
                 int maxw);

/* Draw `s` left-aligned at (x,y), clipped to `w` pixels, sliding it back and
 * forth when it does not fit.
 *
 * Truncation destroys information permanently; this only delays it. `phase` is
 * milliseconds since the subject last changed - the caller owns that clock,
 * because only the caller knows what "the subject" is (a shelf cursor moving,
 * a menu selection changing).
 *
 * IT WAITS BEFORE IT MOVES, and that is the whole design. Started immediately
 * it is motion competing with a coverflow already easing under the player's
 * thumb - worse than a clipped title. Waiting means flicking through a shelf
 * never triggers it and stopping on a game always does, which turns it from
 * decoration into an answer to a question just asked by stopping.
 *
 * Ping-pong rather than a loop: a loop needs a gap and a wrap, and on a short
 * string you cannot tell where the title ended and restarted. This rests at
 * the beginning, so the idle state is always canonical.
 *
 * Cheap while it moves: ui_text caches the rendered texture per (font,
 * string, color), so sliding it is a moving destination rect, not a
 * re-render. Free while it holds: ui_pingpong asks for the frame it next
 * moves on (ui_redraw_at), and a gated loop sleeps until then. */
void ui_text_marquee(SDL_Renderer *r, TTF_Font *f, const char *s,
                     int x, int y, int w, unsigned phase, SDL_Color col);

/* The same travel, but one way and round again: hold at the top, scroll at the
 * same pace to `cycle`, then start over from nothing.
 *
 * For a body that REPEATS - the caller lays the content out twice with a rule
 * between the copies, so the wrap at `cycle` lands on a picture identical to
 * the one at zero and cannot be seen. Ping-pong is right for a row of text too
 * wide for its column, where running backwards is obviously a rewind; it is
 * wrong for fifteen lines of prose, where it means reading the end backwards
 * to get to the beginning.
 *
 * The hold happens once a lap, at the top, which is where a reader wants it. */
int ui_scrollthrough(int cycle, unsigned phase);

/* The panel border, in pixels. In the header because layout outside ui.c has
 * to know it: centering anything inside a panel means centering against the
 * INNER edge, since the border is a visible frame and the eye reads the space
 * within it. Centering against the outer edge is arithmetically right and looks
 * high by exactly this many pixels. */
#define UI_PANEL_BORDER 12

/* An additive radial glow, tinted, centered on rect and spilling past it.
 * This is what tells you which card has focus without drawing a frame
 * around anything. */
void ui_glow(SDL_Renderer *r, const SDL_Rect *rect, unsigned rgb, int alpha,
             float spread);

/* The color of item `index` on a rail, so its marker can be a window onto a
 * strip of every item's color rather than a bar that changes all at once. */
typedef unsigned (*ui_rail_hue)(void *ctx, int index);

/* The position rail across the bottom: a faint full-width track with a bright
 * accent segment showing where the shelf sits in a list of `count`.
 *
 * `index` is a FLOAT and wants cf.pos, the shelf's own continuous position -
 * not the cursor, which is already at the destination on the frame of the
 * press. Whole values give the resting positions exactly. See rail_at.
 *
 * `hue` is optional and wins where it is given: the marker is then colored by
 * what it is OVER rather than by `rgb`, so a move carries one system's color
 * into the next instead of swapping it. Pass NULL, and `rgb` alone, for a list
 * whose items all share a color - every games rail, since a game is drawn in
 * its system's accent. */
void ui_rail(SDL_Renderer *r, int screen_w, int screen_h, float index, int count,
             unsigned rgb, ui_rail_hue hue, void *ctx);
/* The same down a portrait column's left edge, from `top` to `bottom`, the
 * first item at the top (plorpos-auv.11, after the Vertical shelf's rail
 * removed in plorpos-gwf.2). */
void ui_rail_v(SDL_Renderer *r, int x, int top, int bottom, float index, int count,
               unsigned rgb, ui_rail_hue hue, void *ctx);

/* A filled rounded rectangle. SDL has no such primitive; this is the middle as
 * one rect and the two caps as one inset row each, so a panel costs a few
 * dozen fills rather than one per scanline. */
void ui_round_rect(SDL_Renderer *r, const SDL_Rect *q, int radius, SDL_Color col);
/* A button chip ("A") and its label ("type") at x, y; and the room it takes,
 * with the gap after it. */
void ui_hint(SDL_Renderer *r, int x, int y, const char *btn, const char *label);
int  ui_hint_width(const char *btn, const char *label);

/* A menu slab: near-opaque, so a list drawn on it reads against a paused game
 * frame or a lit shelf without either showing through, with a hairline of the
 * system accent around it. `border` is 0xRRGGBB. */
void ui_panel(SDL_Renderer *r, const SDL_Rect *q, int radius, unsigned border);

/* A card for a game with no art: a tinted slab with the title on it. Owned by
 * the caller. */
SDL_Texture *ui_make_card(SDL_Renderer *r, const char *title, unsigned rgb,
                          int *w, int *h);
/* The same, square and square-cornered, for an album with no cover. */
SDL_Texture *ui_make_cover(SDL_Renderer *r, const char *title, unsigned rgb,
                           int *w, int *h);

/* The play modes' marks, in the shapes everybody already reads: two arrows
 * chasing round a loop for repeat, the same with a 1 in it for repeat one, and
 * two crossing arrows for shuffle - and a padlock, for the Mute Switch's hold
 * (TortOS-7cv). Drawn here from a few lines of geometry
 * rather than taken from a font or an icon set. Centered on (cx, cy), `size`
 * pixels square, in `col`; each shape and size is rendered once and kept. */
typedef enum {
	UI_GLYPH_REPEAT, UI_GLYPH_REPEAT_ONE, UI_GLYPH_SHUFFLE, UI_GLYPH_LOCK,
	UI_GLYPH_COUNT
} ui_glyph;
void ui_glyph_draw(SDL_Renderer *r, ui_glyph g, int cx, int cy, int size,
                   SDL_Color col);

/* rgb interpolation, for easing the background tint between systems */
unsigned ui_mix(unsigned a, unsigned b, float t);

/* ---- touch targets (plorpos-3yv.23) -----------------------------------
 *
 * What a tap can land on. While a frame draws, a screen records each item
 * it shows as the presses that would select it from where the selection is
 * now - a tile two to the right is (IN_RIGHT, 2), the selected item itself
 * is n = 0 - so a tap sends the presses, and every screen's own wrapping,
 * scrolling and skipping applies as it does for the d-pad. A menu panel
 * drops whatever was recorded under it and makes a tap outside it a dismiss.
 * The frame plat_present shows is the one a tap is checked against.
 *
 * Only the Rotate has a touch panel; elsewhere these cost nothing. */
typedef enum {
	UI_HIT_UNMAPPED,   /* the screen recorded nothing: no idea what's where */
	UI_HIT_NONE,       /* empty space */
	UI_HIT_ITEM,       /* an item: *button x *n (n 0 = the selected one) */
	UI_HIT_OUTSIDE,    /* outside a menu panel */
	UI_HIT_ID,         /* a screen's own key: *n is its id (ui_hit_id) */
#ifdef UI_VSCROLL
	UI_HIT_ROW,        /* a list's row: *n is its index, *button: the selected one */
#endif
} ui_hit_kind;
/* ui_hit_act: the same, but a tap on it is also A once there - a menu's row,
 * which a touch means to choose; a shelf's tile only comes into focus
 * (plorpos-3yv.56). */
/* A screen whose items are not a d-pad walk away - the keyboard's keys, a
 * tap on which types at once - records them by id instead; any tap on one
 * hands the id to ui_hit_take, read on the screen's next poll (-1: none).
 * ui_hit_clear drops what was recorded so far, as a backdrop drew it. */
#if defined(PLATFORM_ROTATE) || defined(PLATFORM_RGDS) || defined(PLATFORM_ZERO40) || defined(PLATFORM_ANDROID)
#define UI_TOUCH 1          /* a touch panel drives the UI (touch.c) */
#endif
#ifdef UI_TOUCH
void ui_hit(const SDL_Rect *r, int button, int n);
void ui_hit_act(const SDL_Rect *r, int button, int n);
void ui_hit_id(const SDL_Rect *r, int id);
void ui_hit_modal(const SDL_Rect *panel);
void ui_hit_clear(void);
void ui_hit_frame(void);
/* The hit set drawing records into and ui_hit_find reads: 0 the primary's,
 * 1 the RG DS secondary's own list (plorpos-rgds.18.3.4). */
void ui_hit_set(int k);
ui_hit_kind ui_hit_find(int x, int y, int *button, int *n, bool *act);
void ui_hit_give(int id);
int  ui_hit_take(void);
#ifdef UI_VSCROLL
/* A row of a list that scrolls by itself (vscroll.h): no walk of the d-pad's,
 * the list is told the index on its next poll (-1: none). `act` as ui_hit_act. */
void ui_hit_row(const SDL_Rect *r, int i, bool selected, bool act);
void ui_hit_row_give(int i);
int  ui_hit_row_take(void);
#endif
#else
static inline void ui_hit(const SDL_Rect *r, int button, int n) { (void)r; (void)button; (void)n; }
static inline void ui_hit_act(const SDL_Rect *r, int button, int n) { (void)r; (void)button; (void)n; }
static inline void ui_hit_id(const SDL_Rect *r, int id) { (void)r; (void)id; }
static inline void ui_hit_modal(const SDL_Rect *panel) { (void)panel; }
static inline void ui_hit_clear(void) { }
static inline int  ui_hit_take(void) { return -1; }
#endif

#if defined(PLATFORM_ANDROID)
/* An app's icon made into a card beside the box art: the generated card's face
 * and band, the icon whole in its middle. Replaces *s; unchanged on failure. */
void ui_app_card(SDL_Surface **s, unsigned rgb);
#endif

#endif
