/* SPDX-License-Identifier: MIT */
/* pcm.c's output on Android: AAudio, included there and only there.
 *
 * The media stream, mixed by the system, so a game's sound and Muse's go
 * together without a hand-over. Power-saving mode: a deep buffer, since music
 * is latency tolerant and mostly plays with the screen off. Blocking writes
 * pace the player as ALSA's do.
 *
 * When the output changes (headphones, Bluetooth, a dock) AAudio ends the
 * stream with ERROR_DISCONNECTED: it is opened again on the new one and the
 * write goes on. Whether to pause for it is MuseService's. */
#include <stdatomic.h>

#define AA_RATE     48000
#define AA_BUFFER   (AA_RATE * 2 / 5)   /* 400 ms ahead of the ear */
#define AA_REOPEN_MS 3000

static atomic_int g_duck_q = 65536;     /* Q16: lowered for another app's short sound */
static int        g_gain_q = 65536;     /* what is applied, walked towards it */
static bool       g_started;

void pcm_duck(bool on) { atomic_store(&g_duck_q, on ? 13107 : 65536); }   /* -14 dB */

static bool aa_fail(const char *what, aaudio_result_t r)
{
	g_last = r;
	snprintf(g_err, sizeof g_err, "%s: %s", what, AAudio_convertResultToText(r));
	pcm_note("%s", g_err);
	return false;
}

bool pcm_open(const char *device)
{
	AAudioStreamBuilder *b;
	aaudio_result_t r;

	(void)device;                /* the system routes */
	pcm_close();
	if ((r = AAudio_createStreamBuilder(&b)) != AAUDIO_OK) return aa_fail("builder", r);
	AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
	AAudioStreamBuilder_setChannelCount(b, 2);
	AAudioStreamBuilder_setSampleRate(b, AA_RATE);
	AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
	AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
	AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_POWER_SAVING);
	AAudioStreamBuilder_setBufferCapacityInFrames(b, AA_BUFFER);
	r = AAudioStreamBuilder_openStream(b, &g_as);
	AAudioStreamBuilder_delete(b);
	if (r != AAUDIO_OK) { g_as = NULL; return aa_fail("open", r); }
	AAudioStream_setBufferSizeInFrames(g_as, AAudioStream_getBufferCapacityInFrames(g_as));
	g_last = 0;
	g_written = 0;
	g_started = false;
	pcm_note("open aaudio: ok, device %d, buffer %d of %d", AAudioStream_getDeviceId(g_as),
	         AAudioStream_getBufferSizeInFrames(g_as), AAudioStream_getBufferCapacityInFrames(g_as));
	return true;
}

/* Wait for a state the stream is passing through to end. */
static void aa_settle(aaudio_stream_state_t from)
{
	aaudio_stream_state_t now;

	AAudioStream_waitForStateChange(g_as, from, &now, 200 * 1000000LL);
}

void pcm_close(void)
{
	if (!g_as) return;
	pcm_note("close, %ld frames written, %d underruns", g_written, AAudioStream_getXRunCount(g_as));
	AAudioStream_close(g_as);
	g_as = NULL;
}

/* 5 ms from full to ducked, so the step does not click. */
static const int16_t *aa_ducked(const int16_t *in, int n)
{
	static int16_t buf[1024 * 2];
	int to = atomic_load(&g_duck_q), i;

	if (to == 65536 && g_gain_q == 65536) return in;
	if (n > 1024) n = 1024;
	for (i = 0; i < n; i++) {
		if (g_gain_q != to) {
			int d = to - g_gain_q;

			g_gain_q += d > 256 ? 256 : d < -256 ? -256 : d;
		}
		buf[i * 2]     = (int16_t)((in[i * 2] * (int64_t)g_gain_q) >> 16);
		buf[i * 2 + 1] = (int16_t)((in[i * 2 + 1] * (int64_t)g_gain_q) >> 16);
	}
	return buf;
}

bool pcm_write(const int16_t *frames, int n)
{
	while (g_as && n > 0) {
		int part = n > 1024 ? 1024 : n, done = 0;
		const int16_t *p = aa_ducked(frames, part);
		int stalls = 0;

		while (g_as && done < part) {
			aaudio_result_t w;

			g_write_since = now_ms();
			w = AAudioStream_write(g_as, p + done * 2, part - done, 1000000000LL);
			g_write_since = 0;
			if (w > 0) {
				done += w;
				g_written += w;
				stalls = 0;
				/* Started by its first write, so it does not run dry at once. */
				if (!g_started) {
					aaudio_result_t r = AAudioStream_requestStart(g_as);

					if (r != AAUDIO_OK) w = r;
					else g_started = true;
				}
			}
			if (w > 0 || (w == 0 && ++stalls < 3)) continue;
			/* The output went or stopped taking sound: the current one, for a
			 * few seconds, then the error is the caller's. */
			{
				long until = now_ms() + AA_REOPEN_MS;

				pcm_note("write: %s, opening again", w ? AAudio_convertResultToText(w) : "no room for 3 s");
				pcm_close();
				while (!pcm_open("") && now_ms() < until) usleep(100000);
				if (!g_as) return false;
				stalls = 0;
			}
		}
		frames += part * 2;
		n -= part;
	}
	return g_as != NULL;
}

void pcm_drop(void)
{
	if (!g_as || !g_written) return;
	pcm_note("drop");
	/* Only a paused stream can be flushed. One that will not is replaced. */
	if (g_started && AAudioStream_requestPause(g_as) == AAUDIO_OK) aa_settle(AAUDIO_STREAM_STATE_PAUSING);
	if (AAudioStream_requestFlush(g_as) == AAUDIO_OK) aa_settle(AAUDIO_STREAM_STATE_FLUSHING);
	else pcm_open("");
	g_started = false;
	g_written = 0;
}

long pcm_queued(void)
{
	int64_t at, when, q;
	struct timespec t;

	if (!g_as || !g_started) return 0;
	q = AAudioStream_getFramesWritten(g_as);
	if (AAudioStream_getTimestamp(g_as, CLOCK_MONOTONIC, &at, &when) == AAUDIO_OK) {
		clock_gettime(CLOCK_MONOTONIC, &t);
		q -= at + (t.tv_sec * 1000000000LL + t.tv_nsec - when) * AA_RATE / 1000000000LL;
	} else
		q -= AAudioStream_getFramesRead(g_as);
	return q < 0 ? 0 : q > AA_RATE ? AA_RATE : (long)q;
}

const char *pcm_error(void) { return g_err; }

bool pcm_is_open(void) { return g_as != NULL; }

bool pcm_busy(void) { return g_last != 0; }      /* worth claim()'s second */
