/* SPDX-License-Identifier: MIT */
/* See btvol.h. alsa-lib's simple mixer against bluealsa's control plugin (or a
 * USB DAC's own card),
 * reached with dlopen like Muse reaches ALSA: the launcher links no libasound,
 * and forking amixer out of this process is what menu_wifi exists to avoid. */
#include "btvol.h"

/* bluealsa on the TrimUI and the H700. The GKD takes the host stubs until
 * gkd.9. */
#if defined(__linux__) && !defined(PLATFORM_GKD) && !defined(PLATFORM_ANDROID)
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

static int  (*m_open)(void **, int);
static int  (*m_attach)(void *, const char *);
static int  (*m_register)(void *, void *, void *);
static int  (*m_load)(void *);
static int  (*m_close)(void *);
static void *(*m_first)(void *);
static void *(*m_next)(void *);
static const char *(*m_name)(void *);
static int  (*m_has_volume)(void *);
static int  (*m_is_mono)(void *);
static int  (*m_set_all)(void *, long);
static int  (*m_range)(void *, long *, long *);
static int  (*m_has_switch)(void *);
static int  (*m_switch_all)(void *, int);
static int  (*m_pcm_open)(void **, const char *, int, int);
static int  (*m_pcm_close)(void *);

static bool bind(void)
{
	static int state;          /* 0 not tried, 1 bound, -1 failed */
	void *lib;

	if (state) return state > 0;
	state = -1;
	if (!(lib = dlopen("libasound.so.2", RTLD_NOW))) return false;
#define SYM(v, n) if (!(*(void **)&v = dlsym(lib, n))) return false
	SYM(m_open,       "snd_mixer_open");
	SYM(m_attach,     "snd_mixer_attach");
	SYM(m_register,   "snd_mixer_selem_register");
	SYM(m_load,       "snd_mixer_load");
	SYM(m_close,      "snd_mixer_close");
	SYM(m_first,      "snd_mixer_first_elem");
	SYM(m_next,       "snd_mixer_elem_next");
	SYM(m_name,       "snd_mixer_selem_get_name");
	SYM(m_has_volume, "snd_mixer_selem_has_playback_volume");
	SYM(m_is_mono,    "snd_mixer_selem_is_playback_mono");
	SYM(m_set_all,    "snd_mixer_selem_set_playback_volume_all");
	SYM(m_range,      "snd_mixer_selem_get_playback_volume_range");
	SYM(m_has_switch, "snd_mixer_selem_has_playback_switch");
	SYM(m_switch_all, "snd_mixer_selem_set_playback_switch_all");
	SYM(m_pcm_open,   "snd_pcm_open");
	SYM(m_pcm_close,  "snd_pcm_close");
#undef SYM
	state = 1;
	return true;
}

/* The software volume bt-alsa.sh puts in front of a DAC that has none
 * (dacvol:CARD=<id>, plorpos-j0b5): its control is "plorpOS Volume", which
 * the simple mixer calls this. */
#define SOFTVOL "plorpOS"

static void *usb_mixer(const char *sink)
{
	char card[48];
	const char *id = sink + 12, *end = strchr(id, ',');
	void *mixer = NULL;

	snprintf(card, sizeof card, "hw:CARD=%.*s", end ? (int)(end - id) : (int)strlen(id), id);
	if (!bind() || m_open(&mixer, 0) < 0) return NULL;
	if (m_attach(mixer, card) < 0 || m_register(mixer, NULL, NULL) < 0 ||
	    m_load(mixer) < 0) {
		m_close(mixer);
		return NULL;
	}
	return mixer;
}

int btvol_usb_mixerless(const char *sink)
{
	void *mixer = usb_mixer(sink), *e;
	int none = 1;

	if (!mixer) return -1;
	for (e = m_first(mixer); e && none; e = m_next(e)) {
		const char *name = m_name(e);

		if (m_has_volume(e) && !(name && !strcmp(name, SOFTVOL))) none = 0;
	}
	m_close(mixer);
	return none;
}

/* One pass over the card's controls: the DAC's own - the first stereo one
 * that has a volume, else the first mono one, by whatever name the DAC gives
 * it (the KA13's is PCM; others say Master, or Speaker, or the product name)
 * - or, for dacvol, the software one. Stereo first because a headset's mic
 * monitor is mono and can come first: Apple's USB-C EarPods list a mono
 * "Headset" (-62..-24 dB, the mic) before the stereo one that is the sound
 * (-60..0 dB), and the keys moved only the mic (plorpos-5tm.2). Mapped
 * straight onto the range: a DAC's raw steps are usually decibels, and the
 * software one's are (-51 to 0 dB), so straight is already a curve. Level 0
 * also turns the switch off where there is one, because the bottom of a
 * range is often only very quiet; the software one is silent at 0. `afresh`:
 * another value goes first, the bottom, because alsa-lib and the driver both
 * skip one equal to what they believe the DAC has (plorpos-lxzb.48). -1: no
 * such control. */
static int usb_set_once(const char *sink, int level, bool soft, bool afresh)
{
	void *mixer = usb_mixer(sink), *e, *pick = NULL;
	long lo = 0, hi = 0;
	int done = -1;

	if (!mixer) return 0;
	for (e = m_first(mixer); e; e = m_next(e)) {
		const char *name = m_name(e);
		bool ours = name && !strcmp(name, SOFTVOL);
		long l = 0, h = 0;

		if (ours != soft || !m_has_volume(e) || m_range(e, &l, &h) < 0 || h <= l)
			continue;
		if (!pick || !m_is_mono(e)) { pick = e; lo = l; hi = h; }
		if (!m_is_mono(e)) break;
	}
	if (pick) {
		long v = lo + ((hi - lo) * level + 63) / 127;

		done = (!afresh || m_set_all(pick, v > lo ? lo : lo + 1) >= 0) && m_set_all(pick, v) >= 0;
		if (m_has_switch(pick)) m_switch_all(pick, level > 0);
	}
	m_close(mixer);
	return done;
}

/* A USB DAC's volume, its own or the software one. That one exists only once
 * its PCM has been opened, and a player opening it first would play its
 * first frames at the full 0 dB it starts at - so it is made here, by an
 * open and close of the PCM, before the level goes to it. The caller sets the
 * level before telling any player where to play (aout_apply).
 *
 * No control to set, by either name: false, and it is not played to
 * (plorpos-lxzb.50). */
static bool usbvol_set(const char *sink, int level, bool afresh)
{
	bool soft = !strncmp(sink, "dacvol:", 7);
	int r = usb_set_once(sink, level, soft, afresh);

	if (r < 0 && soft) {
		void *pcm = NULL;

		if (m_pcm_open(&pcm, sink, 0 /* playback */, 1 /* nonblock */) >= 0) m_pcm_close(pcm);
		r = usb_set_once(sink, level, soft, afresh);
	}
	return r > 0;
}


bool btvol_set(const char *sink, int level, bool afresh)
{
	char card[48];
	void *mixer = NULL, *e;
	bool done = false;
	int i;

	if (level < 0) level = 0;
	if (level > 127) level = 127;
	if (sink && (!strncmp(sink, "plughw:CARD=", 12) || !strncmp(sink, "dacvol:CARD=", 12)))
		return usbvol_set(sink, level, afresh);
	/* bt_C0_86_B3_A7_48_7F back to C0:86:B3:A7:48:7F. */
	if (!sink || strncmp(sink, "bt_", 3) || strlen(sink) != 3 + 17) return false;
	snprintf(card, sizeof card, "bluealsa:DEV=%s", sink + 3);
	for (i = 13 + 2; card[i]; i += 3) card[i] = ':';
	if (!bind() || m_open(&mixer, 0) < 0) return false;
	/* One device's controls, by its address. The whole `bluealsa` card lists
	 * every connected headset's, and with two connected the first one's was
	 * set - not necessarily the one being heard. Scoped, the control is named
	 * plainly `A2DP`, and a device that is not connected is refused. */
	if (m_attach(mixer, card) < 0 || m_register(mixer, NULL, NULL) < 0 ||
	    m_load(mixer) < 0) {
		m_close(mixer);
		return false;
	}
	for (e = m_first(mixer); e; e = m_next(e)) {
		const char *name = m_name(e);

		if (!name || strcmp(name, "A2DP") || !m_has_volume(e)) continue;
		/* `afresh`: one step beside it first, as mixer and bluealsa both skip a
		 * level equal to the last, and bluealsa 4 also one that never arrived. */
		done = (!afresh || m_set_all(e, level > 0 ? level - 1 : 1) >= 0) && m_set_all(e, level) >= 0;
		break;
	}
	m_close(mixer);
	return done;
}

#else   /* not __linux__ */

bool btvol_set(const char *sink, int level, bool afresh) { (void)sink; (void)level; (void)afresh; return false; }
int btvol_usb_mixerless(const char *sink) { (void)sink; return 0; }

#endif
