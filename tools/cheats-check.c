/* SPDX-License-Identifier: MIT */
/* What a .cht file becomes (plorpos-4a6l): the names a player sees and the
 * strings each core is given.
 *
 * Links src/cheats.c, src/cheatmem.c and src/cheats_ds.c alone. The forms are
 * each core's own retro_cheat_set at the version shipped; a string a core cannot read is not an error anywhere -
 * the row says On and nothing happens, or worse. The names and codes here are
 * made up. */
#include "../src/cheats.h"
#include "../src/cheatmem.h"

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
static const char *written(cheat_list *l)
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
	int i;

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
	ck(l.n == 1 && l.skipped == 2 && !strcmp(l.e[0].desc, "Good"),
	   "a memory entry with no address and unfilled ?? are counted, not offered; a heading is neither");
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

		for (i = 0; i < 40000; i++)   /* the database's largest file has 30,911 */
			p += sprintf(p, "cheat%d_desc = \"Number %d\"\ncheat%d_code = \"%04X:%02X\"\n", i, i, i, i & 0x7FFF, i >> 15);
		load(&l, big, "fceumm", "NES");
		ck(l.n == 40000 && !strcmp(l.e[999].desc, "Number 999") && !strcmp(l.e[39999].codes, "1C3F:01"),
		   "40,000 cheats are all listed, in the file's order");
		for (i = 0; i < CHEATS_ON_MAX && cheats_toggle(&l, l.n - 1 - i); i++) ;
		ck(i == CHEATS_ON_MAX && !cheats_toggle(&l, 0), "as many go on as Diatom takes");
		saved = cheats_saved(&l);
		cheats_restore(&l, "");
		cheats_restore(&l, saved);
		ck(cheats_on(&l) == CHEATS_ON_MAX && l.e[39999].on && !l.e[0].on, "and are found again");
		free(saved);
		cheats_free(&l);
		sprintf(big, "cheat%d_code = \"0010:05\"\ncheat%d_code = \"0010:05\"\n", CHEATS_MAX - 1, CHEATS_MAX);
		load(&l, big, "fceumm", "NES");
		ck(l.n == 1, "a number past any file's is not read");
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
	form("mednafen_supafaust", "SFC", "7E0DBF09+7FFFFF01", "@poke 1 3 0 3519 9 1 1 0 0\n@poke 1 3 0 131071 1 1 1 0 0");
	form("mednafen_supafaust", "SFC", "001FFF02", "@poke 1 3 0 8191 2 1 1 0 0");   /* work RAM seen in bank 0 */
	form("mednafen_supafaust", "SFC", "00800009", "-");    /* ROM: given to the core it ends the emulator */
	form("mednafen_supafaust", "SFC", "00200009", "-");    /* registers */
	form("gambatte", "GB", "01FF56D0;00A-17B-C49", "01FF56D0\n00A-17B-C49");
	form("mgba", "GBC", "3EA-CDF", "3EA-CDF");
	/* 9x: Gambatte runs type 01 alone, so into its memory map, in its order. */
	form("gambatte", "GBC", "916412CB", "@poke 1 3 0 2834 100 1 1 0 0");
	form("gambatte", "GBC", "91FFEAD6+01FF56D0", "@poke 1 3 0 5866 255 1 1 0 0\n01FF56D0");
	form("gambatte", "GBC", "90724ED9", "@poke 1 3 0 6478 114 1 1 0 0");
	form("gambatte", "GBC", "920100D0", "@poke 1 3 0 8320 1 1 1 0 0");
	form("gambatte", "GBC", "9701FFDF", "@poke 1 3 0 32895 1 1 1 0 0");
	form("gambatte", "GBC", "910180FF", "@poke 1 3 0 8192 1 1 1 0 0");
	form("gambatte", "GBC", "91092BB0", "-");              /* the cartridge */
	form("gambatte", "GBC", "910100E0", "-");
	form("gambatte", "GBC", "980100D0", "-");
	form("gambatte", "GBC", "10606ED5", "-");              /* nor a type it leaves alone */
	form("gambatte", "GB", "0049A4C7+01FF56D0", "-");
	form("mgba", "GBC", "916412CB+97897BC3+91FFEAD6", "916412CB\n97897BC3\n91FFEAD6");   /* read as 01 */
	form("pokedaisy_gbc", "GBC", "9206BBD4", "-");         /* and that is not bank 2 */
	form("mgba", "GBC", "0049A4C7", "-");
	form("mgba", "GBA", "82025BD4 270F", "82025BD4+270F");
	form("armgba", "GBA", "82025BD4270F+4A5C8D1E 9B3F0A72", "82025BD4+270F+4A5C8D1E+9B3F0A72");
	form("armgba", "GBA", "82025BD4", "-");
	form("armgba", "GB", "010238CD+01FF16D0;00A-17B", "010238CD\n01FF16D0\n00A-17B");
	form("armgba", "GBC", "3EB-7DF-F7A", "3EB-7DF-F7A");
	form("armgba", "GBC", "910238D0", "910238D0");
	form("gpsp", "GBA", "82025BD4+270F", "82025BD4+270F");
	form("gpsp", "GBA", "4A5C8D1E+9B3F0A72", "-");
	form("picodrive", "MD", "AJDA-AA4L+FFFE12:0009", "AJDA-AA4L\nFFFE12:0009");
	form("picodrive", "MD", "FFFE12:09", "-");             /* read as four digits, two of them noise */
	form("picodrive", "SMS", "3EA-CDF-E66", "3EA-CDF-E66");
	form("picodrive", "GG", "00C0-2505", "@poke 1 3 0 37 5 1 1 0 0");   /* given to the core it patches the ROM */
	form("picodrive", "SMS", "00DF-FF09+3EA-CDF-E66", "@poke 1 3 0 8191 9 1 1 0 0\n3EA-CDF-E66");
	form("picodrive", "SMS", "00FF-FF09", "@poke 1 3 0 8191 9 1 1 0 0");
	form("picodrive", "SMS", "00BF-FF09", "-");
	form("picodrive", "SMS", "01C0-2505", "-");
	form("arq_atr", "A2600", "00C0:48", "@poke 1 3 0 64 72 1 1 0 0");
	form("arq_atr", "A2600", "40:48", "@poke 1 3 0 64 72 1 1 0 0");
	form("arq_atr", "A2600", "F000:EA", "-");
	form("arq_atr", "A7800", "20B1:04", "@poke 1 3 0 2225 4 1 1 0 0");
	form("arq_atr", "A7800", "00B1:04", "@poke 1 3 0 2225 4 1 1 0 0");
	form("arq_atr", "A7800", "28B1:04+1800:01", "@poke 1 3 0 2225 4 1 1 0 0\n@poke 1 3 0 0 1 1 1 0 0");
	form("arq_atr", "A7800", "0001:04", "-");
	form("picodrive", "GG", "00C0-25??", "-");
	form("picodrive", "MD", "00C0-2505", "00C0-2505");     /* a Game Genie code there */
	form("mednafen_ngp", "NGPC", "2B3F:09", "@poke 1 3 0 11071 9 1 1 0 0");
	form("race", "NGP", "3FFF:63+0000:01", "@poke 1 3 0 16383 99 1 1 0 0\n@poke 1 3 0 0 1 1 1 0 0");
	form("mednafen_ngp", "NGPC", "4000:09", "-");
	form("mednafen_ngp", "NGPC", "0B3F:??", "-");
	form("flycastrophe", "DC", "SXIOPO", "-");
	form("mednafen_pce_fast", "PCE", "1F0052:09+F82053:09", "1F0052:09\nF82053:09");
	form("pcsx_rearmed", "PS", "D00A1234 0100 + 800A5678 03E7", "D00A1234+0100+800A5678+03E7");
	form("pcsx_rearmed", "PS", "00000000+0000", "-");
	form("pcsx_rearmed", "PS", "800A5678+03E7+740A5678+0001", "-");
	form("pcsx_rearmed", "PS", "C20A5678+0010+740B0000+0000+500002FF+0001+300C0000+0009", "C20A5678+0010+740B0000+0000+500002FF+0001+300C0000+0009");
	form("pcsx_rearmed", "PS", "C20A5678+0010+000B0000+0000", "-");
	form("pcsx_rearmed", "PS", "1f800010 0001 e00a5678 0001 300a5679 0002", "1f800010+0001+e00a5678+0001+300a5679+0002");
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
	form("fake08", "PICO8", "lives=9", "lives=9");
	form("fake08", "PICO8", "if (p) p.hp+=1 name=\"x\" -- 2; 3", "if (p) p.hp+=1 name=\"x\" -- 2; 3");
	form("fake08", "PICO8", "if (btn(❎)) t[1]=#u", "if (btn(❎)) t[1]=#u");
	form("fake08", "PICO8", " ", "-");
	form("fake08", "PICO8", "@poke 1 3 0 0 1 1 1 0 0", "-");
	{
		char text[1100] = "cheat0_code = \"";
		size_t n = strlen(text);

		memset(text + n, 'x', 1001);
		strcpy(text + n + 1001, "\"\n");
		load(&l, text, "fake08", "PICO8");
		ck(!l.n && l.skipped == 1, "fake08: a line of 1001 letters is not offered");
		cheats_free(&l);
		strcpy(text + n + 1000, "\"\n");
		load(&l, text, "fake08", "PICO8");
		ck(l.n == 1 && strlen(l.e[0].codes) == 1000, "fake08: one of 1000 is");
		cheats_free(&l);
	}
	form("fbneo", "ARCADE", "SXIOPO", "-");
	ck(!cheats_core("melondsds", "NDS") && !cheats_core("new_core", "NES"),
	   "a core that takes no codes, or is not known, gets no menu");

	printf("memory entries:\n");
	{
#define AT(i, d, a, v) "cheat" i "_desc = \"" d "\"\ncheat" i "_handler = \"1\"\ncheat" i "_address = \"" a "\"\ncheat" i "_value = \"" v "\"\n"
		load(&l, AT("0", "Lives", "1234", "9") "cheat0_big_endian = \"false\"\ncheat0_cheat_type = \"1\"\n"
		         "cheat0_memory_search_size = \"5\"\ncheat0_repeat_count = \"3\"\ncheat0_repeat_add_to_address = \"4\"\n"
		         "cheat0_repeat_add_to_value = \"2\"\ncheat0_address_bit_position = \"0\"\ncheat0_code = \"\"\n"
		         "cheat0_rumble_type = \"0\"\ncheat0_enable = \"true\"\n" AT("1", "Defaults", "0x10", "1"),
		     "flycastrophe", "DC");
		ck(l.n == 2 && !strcmp(l.e[0].codes, "@poke 1 5 0 1234 9 3 4 2 0"), "every field goes along");
		ck(l.n == 2 && !strcmp(l.e[1].codes, "@poke 1 3 0 16 1 1 1 0 0") && !cheats_on(&l), "RetroArch's values for those not given, and all off");
		cheats_free(&l);

		load(&l, AT("0", "Health", "10", "1") AT("1", "Health (Continued)", "20", "2") AT("2", "Health (Continued)", "30", "3")
		         AT("3", "In a race", "40", "5") "cheat3_cheat_type = 4\n" AT("4", "Time", "50", "6") AT("5", "Time", "60", "7"),
		     "flycastrophe", "DC");
		ck(l.n == 3 && l.e[0].n == 3 && !strcmp(l.e[0].desc, "Health") &&
		   !strcmp(l.e[0].codes, "@poke 1 3 0 10 1 1 1 0 0\n@poke 1 3 0 20 2 1 1 0 0\n@poke 1 3 0 30 3 1 1 0 0"), "(Continued) is one cheat");
		ck(l.n == 3 && !strcmp(l.e[1].codes, "@poke 4 3 0 40 5 1 1 0 0\n@poke 1 3 0 50 6 1 1 0 0") && l.e[2].n == 1,
		   "a condition takes the entry it decides about, and no more");
		cheats_free(&l);

		load(&l, AT("0", "Off in the file", "1", "1") "cheat0_cheat_type = 0\n" AT("1", "Beyond", "16777216", "1")
		         AT("2", "Hangs over", "16777213", "1") "cheat2_memory_search_size = 5\n" AT("3", "Size", "1", "1") "cheat3_memory_search_size = 9\n"
		         AT("4", "Endless", "1", "1") "cheat4_repeat_count = 4294967295\n" AT("5", "Words", "here", "1")
		         AT("6", "Half", "1", "1") AT("7", "Half (Continued)", "16777216", "1") AT("8", "Fine", "16777215", "255")
		         AT("9", "Nothing after", "1", "1") "cheat9_cheat_type = 5\n", "flycastrophe", "DC");
		ck(l.n == 1 && l.skipped == 8 && !strcmp(l.e[0].desc, "Fine"), "disabled, out of its memory, broken or half: counted, not offered");
		cheats_free(&l);
		load(&l, AT("0", "A", "1", "1"), "arq_n64", "N64");
		ck(!l.n && l.skipped == 1, "nor any for a core whose memory is a copy");
		cheats_free(&l);
		load(&l, AT("0", "A", "2047", "1") AT("1", "B", "2048", "1") "cheat2_desc = \"C\"\ncheat2_code = \"SXIOPO\"\n", "fceumm", "NES");
		ck(l.n == 2 && !strcmp(l.e[1].codes, "SXIOPO"), "beside codes, where the core takes both");
		cheats_free(&l);
		load(&l, AT("0", "A", "8369", "4") AT("1", "B", "65", "1") AT("2", "C", "32768", "1"), "arq_atr", "A7800");
		ck(l.n == 2 && l.skipped == 1 && !strcmp(l.e[0].codes, "@poke 1 3 0 2225 4 1 1 0 0") &&
		   !strcmp(l.e[1].codes, "@poke 1 3 0 2113 1 1 1 0 0"), "the 7800's by the console's addresses");
		cheats_free(&l);
		load(&l, AT("0", "A", "64", "72") AT("1", "B", "157", "6"), "arq_atr", "A2600");
		ck(l.n == 2 && !strcmp(l.e[0].codes, "@poke 1 3 0 64 72 1 1 0 0") && !strcmp(l.e[1].codes, "@poke 1 3 0 29 6 1 1 0 0"),
		   "the 2600's from 0 or from $80");
		cheats_free(&l);
	}

	printf("FBNeo's files:\n");
	{
		static const char ini[] =
			"cheat \"Infinite Credits\"\r\ndefault 0\r\n0 \"Disabled\"\r\n1 \"Enabled\", 0, 0x921D51, 0x09\r\n\r\n"
			"cheat \" \"\n\ncheat \"Weapon\"\ndefault 0\n0 \"Disabled\"\n1 \"Shot\", 0, 0x92BFF6, 0x00\n2 \"Laser\", 0, 0x92BFF6, 0xFF, 1, 0x10, 7 // both\n"
			"3 \"No address\", 0, 0, 1\n4 \"Short\", 0, 0x10\n5 \"CPU\", 9, 0x10, 1\n6 \"Wide\", 0, 0x10, 0x100\n7 \"Letters\", 0, 0x10, x\n"
			"cheat \"Once\"\ntype 1\n1 \"Enabled\", 0, 0x10, 1\ninclude \"b\"\ninclude \"../b\"\ninclude \"a\"\nnonsense \"\n1 \"stray\", 0, 1, 1";
		char d[300], got[300];

		snprintf(d, sizeof d, "%s/FBN", dir);
		mkdir(d, 0755);
		snprintf(d, sizeof d, "%s/FBN/b.ini", dir);
		put(d, "cheat \"From b\"\n1 \"Enabled\", 0, 0x20, 2\n", 40);
		snprintf(d, sizeof d, "%s/FBN/a.ini", dir);
		put(d, ini, sizeof ini - 1);
		ck(cheats_find(dir, "FBN", "a.zip", got, sizeof got) && !strcmp(got, d), "found by the set's name");
		ck(cheats_load(&l, d, "fbneo", "ARCADE") && l.n >= 4 && !strcmp(l.e[0].desc, "Infinite Credits") &&
		   !strcmp(l.e[0].codes, "0,921D51,9") && !cheats_on(&l), "a cheat with one choice is a row, off");
		ck(l.n >= 4 && !strcmp(l.e[1].desc, "Weapon: Shot") && !strcmp(l.e[2].desc, "Weapon: Laser") &&
		   !strcmp(l.e[2].codes, "0,92BFF6,FF,1,10,7"), "with more, a row each");
		ck(l.n == 4 && !strcmp(l.e[3].desc, "From b") && !strcmp(l.e[3].codes, "0,20,2"), "another file's come along once, from this folder alone");
		ck(l.skipped >= 6, "one that is broken, or not a plain write, is counted");
		ck(cheats_load(&l, d, "fbneo_cps12", "ARCADE") && l.n == 4 && cheats_core("fbneo_neogeo", "NEOGEO") == cheats_core("fbneo", "NEOGEO"),
		   "the Flip's family cores read the same");
		cheats_toggle(&l, 0); cheats_toggle(&l, 1); cheats_toggle(&l, 2);
		ck(l.e[0].on && !l.e[1].on && l.e[2].on, "one weapon at a time");
		cheats_toggle(&l, 2);
		ck(l.e[0].on && !l.e[1].on && !l.e[2].on, "or none");
		cheats_free(&l);
		{
			char many[1000], text[64], *p = many;

			for (i = 0; i < 40; i++) {
				snprintf(got, sizeof got, "%s/FBN/n%d.ini", dir, i);
				put(got, text, (size_t)sprintf(text, "cheat \"%d\"\n1 \"Enabled\", 0, 0x20, 2\n", i));
				p += sprintf(p, "include \"n%d\"\n", i);
			}
			snprintf(got, sizeof got, "%s/FBN/many.ini", dir);
			put(got, many, strlen(many));
			ck(cheats_load(&l, got, "fbneo", "ARCADE") && l.n == 16, "no more than 16 are read: one that includes itself would not end");
			cheats_free(&l);
		}
		ck(cheats_load(&l, d, "fceumm", "NES") && !l.n, "and it is nothing to another core");
		cheats_free(&l);
	}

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

	load(&l, "cheat0_code = \"a=1\"\ncheat1_code = \"b=(\"\ncheat2_code = \"c=1\"\ncheat3_code = \"d=(\"\n", "fake08", "PICO8");
	cheats_toggle(&l, 0); cheats_toggle(&l, 1); cheats_toggle(&l, 3);
	written(&l);
	ck(!cheats_failed(&l, "1,2", ""), "an error is no reason to forget the choice");
	ck(!l.e[0].failed && l.e[1].failed && !l.e[2].failed && l.e[3].failed, "Diatom's failed=1,2 is the second and third of those on");
	cheats_toggle(&l, 1);
	ck(!l.e[1].on && !l.e[1].failed, "one with an error goes off as any other");
	cheats_failed(&l, "", "");
	ck(!l.e[3].failed && l.e[3].on, "none failed is none");
	cheats_failed(&l, "9,x", "7,");
	ck(!l.e[0].failed && !l.e[3].failed, "nor does a number that is no cheat's mark one");
	cheats_toggle(&l, 1);   /* on: 0, 1, 3 */
	saved = cheats_saved(&l);
	written(&l);
	ck(cheats_failed(&l, "0,1", "1") && l.e[1].failed && l.e[1].on, "one that ran for too long shows as an error too");
	ck(!cheats_failed(&l, "1", "1") && l.e[1].stopped && !l.e[0].stopped && !l.e[3].failed, "and is the same one when Diatom says it again");
	ck(!strcmp(written(&l), "a=1\nd=(\n"), "but is not sent again with the others");
	{
		char *kept = cheats_saved(&l);

		ck(strlen(saved) == 26 && strlen(kept) == 17 && !strncmp(saved, kept, 8) && !strcmp(saved + 18, kept + 9),
		   "nor kept for the next start");
		free(kept);
	}
	free(saved);
	ck(!cheats_failed(&l, "1", "") && !l.e[0].failed && l.e[1].failed && l.e[3].failed, "the others are counted without it");
	cheats_toggle(&l, 1);
	cheats_toggle(&l, 1);
	ck(!l.e[1].failed && !strcmp(written(&l), "a=1\nb=(\nd=(\n"), "turned on again it is tried again");
	ck(!cheats_write(&l, "/dev/full"), "a card with no room is no list");
	cheats_free(&l);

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
		ck(cheats_find(dir, "NES", "Game (USA).p8.png", got, sizeof got) && !strcmp(got, d), "a PICO-8 cart's extension is .p8.png");
		ck(!cheats_find(dir, "NES", "Game (USA).v2.zip", got, sizeof got), "no other is taken off twice");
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
