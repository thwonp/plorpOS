/* SPDX-License-Identifier: MIT */
/* What a .cht file becomes (plorpos-4a6l): the names a player sees and the
 * strings each core is given.
 *
 * Links src/cheats.c and src/cheats_ds.c alone. The forms are each core's own retro_cheat_set at
 * the version shipped; a string a core cannot read is not an error anywhere -
 * the row says On and nothing happens, or worse. The names and codes here are
 * made up. */
#include "../src/cheats.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
static char dir[] = "/tmp/cheats-check.XXXXXX", path[256], out[256];

static void ck(int cond, const char *what)
{
	printf("  %s %s\n", cond ? "ok  " : "FAIL", what);
	if (!cond) fails++;
}

static void put(const char *p, const char *s, size_t n)
{
	FILE *f = fopen(p, "wb");

	if (!f || fwrite(s, 1, n, f) != n) { perror(p); exit(1); }
	fclose(f);
}

static bool load(cheat_list *l, const char *text, const char *core, const char *tag)
{
	put(path, text, strlen(text));
	return cheats_load(l, path, core, tag);
}

/* One code through one core, or "-" when it is not offered. */
static void form(const char *core, const char *tag, const char *code, const char *want)
{
	char text[512], what[640];
	cheat_list l;
	const char *got;

	snprintf(text, sizeof text, "cheats = 1\ncheat0_desc = \"A\"\ncheat0_code = \"%s\"\n", code);
	load(&l, text, core, tag);
	got = l.n ? l.e[0].codes : "-";
	snprintf(what, sizeof what, "%s: %s", core, code);
	ck(!strcmp(got, want), what);
	if (strcmp(got, want)) printf("         got  %s\n         want %s\n", got, want);
	cheats_free(&l);
}

/* What cheats_write puts in the file. */
static const char *written(const cheat_list *l)
{
	static char buf[65536];
	size_t n;
	FILE *f;

	if (!cheats_write(l, out) || !(f = fopen(out, "rb"))) return "(no file)";
	n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = '\0';
	return buf;
}

int main(void)
{
	cheat_list l;
	char *saved;
	int i, max;

	if (!mkdtemp(dir)) { perror(dir); return 1; }
	snprintf(path, sizeof path, "%s/a.cht", dir);
	snprintf(out, sizeof out, "%s/out", dir);

	printf("the file:\n");
	ck(load(&l, "cheats = 3\r\n\r\ncheat0_desc = \"Lives \"for\" ever\"\r\ncheat0_code = \"SXIOPO\"\r\n"
	            "cheat0_enable = true\r\ncheat1_desc = bare words # and a comment\r\ncheat1_code = 0010:05\r\n"
	            "  cheat2_code=\"0011:06+0012:07\"\r\n", "fceumm", "NES") && l.n == 3,
	   "CRLF, quoted, bare and unspaced lines are read");
	ck(l.n == 3 && !strcmp(l.e[0].desc, "Lives \"for\" ever"), "a name keeps the quotes in it");
	ck(l.n == 3 && !strcmp(l.e[1].desc, "bare words") && !strcmp(l.e[1].codes, "0010:05"), "a bare value ends at its comment");
	ck(l.n == 3 && !strcmp(l.e[2].desc, "Cheat 3"), "a cheat with no name is numbered");
	ck(l.n == 3 && cheats_on(&l) == 0, "nothing is on, whatever cheat0_enable says");
	ck(!*written(&l), "and nothing would be sent");
	cheats_free(&l);

	load(&l, "cheat0_desc = \"No count\"\ncheat0_code = \"SXIOPO\"\ncheat7_desc = \"A gap\"\ncheat7_code = \"0010:05\"\n",
	     "fceumm", "NES");
	ck(l.n == 2 && !strcmp(l.e[1].desc, "A gap"), "no count and a gap in the numbers: what is there is listed");
	cheats_free(&l);

	load(&l, "cheats = 5\ncheat0_desc = \"Heading\"\ncheat0_code = \"\"\ncheat1_desc = \"No code line\"\n"
	         "cheat2_desc = \"Memory\"\ncheat2_code = \"0010:05\"\ncheat2_handler = \"1\"\n"
	         "cheat3_desc = \"Pick a value\"\ncheat3_code = \"0010:??\"\n"
	         "cheat4_desc = \"Good\"\ncheat4_code = \"0010:05\"\n", "fceumm", "NES");
	ck(l.n == 1 && l.skipped == 4 && !strcmp(l.e[0].desc, "Good"),
	   "no code, RetroArch's own memory writes and unfilled ?? are counted, not offered");
	cheats_free(&l);

	{
		static const char junk[] = "cheat0_desc = \"\0\x01\xff\xfe caf\xc3\xa9\"\ncheat0_code = \"0010:05\"\n"
		                           "cheat99999999999_code = \"0010:05\"\ncheat-1_code = \"0010:05\"\ncheat_code\ncheat1_\n=\n\"";

		put(path, junk, sizeof junk - 1);
		ck(cheats_load(&l, path, "fceumm", "NES") && l.n == 1 && !strcmp(l.e[0].desc, "?? café"),
		   "a broken file gives what can be read, in letters that can be drawn");
		cheats_free(&l);
	}
	put(path, "", 0);
	ck(cheats_load(&l, path, "fceumm", "NES") && !l.n, "an empty file is an empty list");
	cheats_free(&l);
	ck(!cheats_load(&l, dir, "fceumm", "NES") || !l.n, "a folder of that name is none");
	cheats_free(&l);
	snprintf(out, sizeof out, "%s/none", dir);
	ck(!cheats_load(&l, out, "fceumm", "NES") && !l.n, "nor is a missing file");
	cheats_free(&l);
	snprintf(out, sizeof out, "%s/out", dir);

	{
		char *big = malloc(4 * 1024 * 1024), *p = big;

		for (i = 0; i < 1500; i++)
			p += sprintf(p, "cheat%d_desc = \"Number %d\"\ncheat%d_code = \"%04X:01\"\n", i, i, i, i);
		load(&l, big, "fceumm", "NES");
		ck(l.n == CHEATS_MAX && l.more == 500, "1500 cheats: the first 1000, and it knows of the rest");
		ck(l.n == CHEATS_MAX && !strcmp(l.e[999].desc, "Number 999"), "in the file's order");
		cheats_free(&l);
		p = big + sprintf(big, "cheat0_desc = \"");
		memset(p, 'x', 1000000);
		strcpy(p + 1000000, "\"\ncheat0_code = \"0010:05\"\n");
		load(&l, big, "fceumm", "NES");
		ck(l.n == 1 && strlen(l.e[0].desc) <= 160, "an endless name is cut");
		cheats_free(&l);
		p = big + sprintf(big, "cheat0_code = \"");
		for (i = 0; i < 600; i++) p += sprintf(p, "%s_L 0x20000000 0x%08X", i ? " " : "", (unsigned)i);
		strcpy(p, "\"\n");
		load(&l, big, "ppsspp", "PSP");
		ck(l.n == 1 && strlen(l.e[0].codes) > 14000 && !strchr(l.e[0].codes, '\n'), "a 15 KB code is one line");
		cheats_free(&l);
		free(big);
	}

	printf("what each core is given:\n");
	form("fceumm", "NES", "SXIOPO+AEKPTZGA", "SXIOPO\nAEKPTZGA");
	form("fceumm", "NES", "00075209", "00075209");
	form("fceumm", "NES", "8000?12:34", "8000?12:34");
	form("fceumm", "NES", "SXIOP", "-");
	form("snes9x2010", "SFC", "7E0DBF09+DD62-3DAD", "7E0DBF09\nDD62-3DAD");
	form("snes9x2010", "SFC", "7E0DBF09+junk", "-");
	form("snes9x2010", "SFC", "00FFC04C5F48F0", "-");   /* Gold Finger: it reads no value from one */
	form("mednafen_supafaust", "SFC", "DD62-3DAD", "DD62-3DAD");
	form("mednafen_supafaust", "SFC", "7E0DBF09", "-");    /* ends the emulator */
	form("gambatte", "GB", "01FF56D0;00A-17B-C49", "01FF56D0\n00A-17B-C49");
	form("mgba", "GBC", "3EA-CDF", "3EA-CDF");
	form("mgba", "GBA", "82025BD4 270F", "82025BD4+270F");
	form("armgba", "GBA", "82025BD4270F+4A5C8D1E 9B3F0A72", "82025BD4+270F+4A5C8D1E+9B3F0A72");
	form("armgba", "GBA", "82025BD4", "-");
	form("gpsp", "GBA", "82025BD4+270F", "82025BD4+270F");
	form("gpsp", "GBA", "4A5C8D1E+9B3F0A72", "-");
	form("picodrive", "MD", "AJDA-AA4L+FFFE12:0009", "AJDA-AA4L\nFFFE12:0009");
	form("picodrive", "MD", "FFFE12:09", "-");             /* read as four digits, two of them noise */
	form("picodrive", "SMS", "3EA-CDF-E66", "3EA-CDF-E66");
	form("picodrive", "GG", "00C0-2505", "-");             /* would patch the ROM */
	form("mednafen_pce_fast", "PCE", "1F0052:09+F82053:09", "1F0052:09\nF82053:09");
	form("pcsx_rearmed", "PS", "D00A1234 0100 + 800A5678 03E7", "D00A1234+0100+800A5678+03E7");
	form("pcsx_rearmed", "PS", "00000000+0000", "-");
	form("arq_n64", "N64", "81112233 03E7;8011223403E8", "81112233 03E7+80112234 03E8");
	form("yabanjin", "SATURN", "F6000914+C305+160123450+0063", "-");
	form("yabanjin", "SATURN", "F6000914+C305+16012345+0063+360123460063", "16012345 0063\n36012346 0063");
	form("ppsspp", "PSP", "_L 0x20123456 0x0000270F _L 0x10000000 0x00000001",
	     "_L 0x20123456 0x0000270F _L 0x10000000 0x00000001");
	form("ppsspp", "PSP", "_L 0x20123456", "-");

	/* Action Replay DS. Both cores do whatever a code says, so what is broken
	 * must not get there. */
	form("dsperate", "NDS", "0202f2e0 00000063", "0202F2E0+00000063");
	form("pokedaisy_ds", "NDS", "94000130+FFFB0000;2202F2E0 00000063, D200000000000000",
	     "94000130+FFFB0000+2202F2E0+00000063+D2000000+00000000");   /* while SELECT is held */
	form("dsperate", "NDS", "B2101234+00000000+10000040+0000270F+D9000000+02101000+C0000000+0000000F+D7000000+00000044+DC000000+00000002+D2000000+00000000",
	     "B2101234+00000000+10000040+0000270F+D9000000+02101000+C0000000+0000000F+D7000000+00000044+DC000000+00000002+D2000000+00000000");
	form("dsperate", "NDS", "E2002000+0000000A+E3A00001+E12FFF1E+00004770+00000000",
	     "E2002000+0000000A+E3A00001+E12FFF1E+00004770+00000000");       /* new instructions, ten bytes in two lines */
	form("dsperate", "NDS", "D3000000+02101000+F2102000+00000100", "D3000000+02101000+F2102000+00000100");
	form("dsperate", "NDS", "0202F2E0+00000063+00000000+00000000", "0202F2E0+00000063+00000000+00000000");
	form("dsperate", "NDS", "0202F2E0", "-");
	form("dsperate", "NDS", "0202F2E0+0063", "-");
	form("dsperate", "NDS", "0202F2E0+000000??", "-");
	form("dsperate", "NDS", "master+00000000+023F0000", "-");
	form("dsperate", "NDS", "00000000+023FE000+00000000+02380010+00000000+00000001", "-");  /* the cartridge's hook */
	form("dsperate", "NDS", "0202F2E0+00000063+04000208+00000000", "-");    /* a register: turns the interrupts off */
	form("dsperate", "NDS", "1300410A+0000E3A0", "-");
	form("dsperate", "NDS", "D3000000+04000000+10000208+00000000", "-");    /* the same, by the offset */
	form("dsperate", "NDS", "22FFFFFF+00000001", "22FFFFFF+00000001");
	form("dsperate", "NDS", "02FFFFFE+00000001", "-");
	form("dsperate", "NDS", "94000130+FFFB0000+D2000000+00000000", "-");    /* does nothing */
	form("dsperate", "NDS", "C2000000+00000008+E3A00001+E12FFF1E+0202F2E0+00000001", "-");
	form("dsperate", "NDS", "0202F2E0+00000001+DE000000+00000000", "-");
	form("dsperate", "NDS", "E2002000+00000011+E3A00001+E12FFF1E", "-");    /* ends before its data does */
	form("dsperate", "NDS", "E2002000+FFFFFFFF+E3A00001+E12FFF1E", "-");
	form("dsperate", "NDS", "D3000000+02000000+F2100000+C0000000", "-");    /* 3 GB a frame */
	form("dsperate", "NDS", "C0000000+FFFFFFFF+02101000+00000001+D1000000+00000000", "-");
	form("dsperate", "NDS", "D3000000+02000000+C0000000+00000FFF+F2100000+00001000+D2000000+00000000", "-");
	form("dsperate", "NDS", "C0000000+00FFFFFF+52000000+00000000+C0000000+00000001+D0000000+00000000+02101000+00000001+D1000000+00000000", "-");
	form("dsperate", "NDS", "C0000000+00000FFF+02101000+00000001+DC000000+00000004+D2000000+00000000",
	     "C0000000+00000FFF+02101000+00000001+DC000000+00000004+D2000000+00000000");
	form("fbneo", "ARCADE", "SXIOPO", "-");
	ck(cheats_kind("melondsds", "NDS", &max) == CHT_NONE && cheats_kind("flycastrophe", "DC", &max) == CHT_NONE &&
	   cheats_kind("mednafen_ngp", "NGP", &max) == CHT_NONE && cheats_kind("new_core", "NES", &max) == CHT_NONE,
	   "a core that takes no codes, or is not known, gets no menu");

	printf("on and off:\n");
	load(&l, "cheat0_desc = \"A\"\ncheat0_code = \"0010:01\"\ncheat1_desc = \"B\"\ncheat1_code = \"0010:02+0011:02\"\n"
	         "cheat2_desc = \"C\"\ncheat2_code = \"0010:03\"\ncheat3_desc = \"C\"\ncheat3_code = \"0010:03\"\n", "fceumm", "NES");
	ck(l.n == 3, "the same cheat twice is one");
	cheats_toggle(&l, 1);
	cheats_toggle(&l, 2);
	ck(!strcmp(written(&l), "0010:02\n0011:02\n0010:03\n"), "only what is on is sent, a code a line");
	cheats_toggle(&l, 2);
	ck(!strcmp(written(&l), "0010:02\n0011:02\n"), "and off is off");
	saved = cheats_saved(&l);
	cheats_free(&l);
	load(&l, "cheat0_desc = \"New\"\ncheat0_code = \"0020:01\"\ncheat1_desc = \"A\"\ncheat1_code = \"0010:01\"\n"
	         "cheat2_desc = \"B\"\ncheat2_code = \"0010:02+0011:02\"\n", "fceumm", "NES");
	cheats_restore(&l, saved);
	ck(cheats_on(&l) == 1 && l.e[2].on, "a newer file keeps the choice, wherever the cheat went");
	cheats_restore(&l, "");
	ck(!cheats_on(&l), "none kept is none on");
	cheats_restore(&l, "zz,,12345678,");
	ck(!cheats_on(&l), "nor is one that is not in the file");
	free(saved);
	cheats_free(&l);

	{
		char *big = malloc(65536), *p = big;

		for (i = 0; i < 160; i++) p += sprintf(p, "cheat%d_desc = \"%d\"\ncheat%d_code = \"7E%04X01\"\n", i, i, i, i);
		load(&l, big, "snes9x2010", "SFC");
		for (i = 0; i < 150 && cheats_toggle(&l, i); i++) ;
		ck(l.n == 160 && i == 150 && !cheats_toggle(&l, 150) && !l.e[150].on, "Snes9x's table holds 150, and no more go on");
		ck(cheats_toggle(&l, 0) && cheats_toggle(&l, 150), "until one goes off");
		cheats_free(&l);
		free(big);
	}

	printf("where it is:\n");
	{
		char d[256], got[256];

		snprintf(d, sizeof d, "%s/NES", dir);
		mkdir(d, 0755);
		ck(!cheats_find(dir, "NES", "Game (USA).zip", got, sizeof got) && !*got, "no file, no cheats");
		snprintf(d, sizeof d, "%s/NES/Game (USA).cht", dir);
		put(d, "", 0);
		ck(cheats_find(dir, "NES", "Game (USA).zip", got, sizeof got) && !strcmp(got, d), "the game's name without its extension");
		ck(cheats_find(dir, "NES", "Game (USA)/Game (USA).m3u", got, sizeof got) && !strcmp(got, d), "a game in its own folder too");
		ck(!cheats_find(dir, "NES", "Game.zip", got, sizeof got), "another game's is not it");
		snprintf(d, sizeof d, "%s/NES/Game (USA).zip.cht", dir);
		put(d, "", 0);
		ck(cheats_find(dir, "NES", "Game (USA).zip", got, sizeof got) && !strcmp(got, d), "or with it, which comes first");
	}

	{
		char cmd[300];

		snprintf(cmd, sizeof cmd, "rm -r '%s'", dir);
		if (system(cmd)) fails++;
	}
	printf(fails ? "\n%d FAILED\n" : "\nok: cheats\n", fails);
	return fails != 0;
}
