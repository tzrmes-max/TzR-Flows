/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.9 (TZR-SND-00, TZR-BRK-01): the MIDI package's screens on the SMK-37 host harness (smc_ui_test.c),
 * with the AUDIO row's switch in (x0x.c X0X_AUDIO_ROW), built with sound and with X0X_TZR_NOSOUND=1
 * (tzr_nosound_ui_test.sh builds both). With no sound: no AUDIO row, AUDIO stays OFF, the drum parts are DRUM
 * MACHINE and DRUM MACHINE 2, and BREAK is not shown (X0X_TZR_HIDE_BREAK): not in GLO's lists, not on the part
 * knob, not on HOME, SONG or MIX, not on the black keys. With sound, the five parts as before. PNGs in the out dir. */
#define SMC_UI_MAIN tzr_nosound_ui_unused_main
#include "smc_ui_test.c"

volatile uint8_t tzr_idle_pads, tzr_loop_bars, tzr_knob_sens = 1, tzr_play_note;   /* main_fm1.c's (GLO), not in this harness */

static int fails;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "PASS" : "FAIL", what); fails += !c; }

static int rows_with(int kind, int part)          /* GLO's open list: rows of this kind (and part, if >= 0) */
{
    int i, n = 0;
    for (i = 0; i < ui.list_n; i++)
        n += list_rows[i].kind == kind && (part < 0 || list_rows[i].a == part);
    return n;
}

int main(void)
{
    int i, audio = -1, others = 0, seen = 0, brk_lit, first, at_end = 0;
    static const int other_kinds[] = {R_CLKSRC, R_CLKOUT, R_NOTEOUT, R_CKCH, R_ACT};
    const int shown = X0X_TZR_HIDE_BREAK ? (X0X_TZR_HIDE_BASS ? 2 : NPARTS - 1) : (X0X_TZR_HIDE_BASS ? 3 : NPARTS);
    const int bass_mask = (1 << PART_303A) | (1 << PART_303B);
    setup(V_HOME, PART_909);
    ui.msg_until = 0;
    global_index();
    ui.list_sel = 0;
    list_enter();
    ok(ui.glo_section == 0, "GLO > MIDI + CLOCK opens");
    first = list_rows[0].kind;
    for (i = 0; i < ui.list_n; i++) {
        pref_t r = list_rows[i];
        if (r.kind == R_AUDIO) audio = i;
        for (unsigned k = 0; k < sizeof other_kinds / sizeof other_kinds[0]; k++) others += r.kind == other_kinds[k];
        printf("  row %d: %s\n", i, pref_name(r));
    }
    ui_frame();
    shot("midi-clock");
    ok(others == 5, "CLOCK SOURCE, CLOCK OUT, NOTES OUT, the keys' channel and MIDI MONITOR are there");
    ok(rows_with(R_MIDICH, -1) == shown, "a MIDI channel row for each part shown");
    ok(rows_with(R_MIDICH, PART_909) && rows_with(R_MIDICH, PART_808), "the drum machines' channel rows");
    ok(!rows_with(R_MIDICH, PART_303A) == !!X0X_TZR_HIDE_BASS && !rows_with(R_MIDICH, PART_303B) == !!X0X_TZR_HIDE_BASS,
       X0X_TZR_HIDE_BASS ? "no row of the basses (CHICAGO, MIAMI: 1.0.10)" : "the basses' channel rows");
    global_back();
    ui.list_sel = 2;                                   /* AUDIO: the parts ON or OFF */
    list_enter();
    ok(ui.glo_section == 2 && rows_with(R_PARTON, -1) == shown, "GLO > AUDIO: an ON row for each part shown");
    ok(rows_with(R_QUEUEMUTE, -1) == 1, "and QUEUE MUTES");
#if X0X_TZR_NOSOUND
    ok(!strcmp(GLOBAL_SECTIONS[2], "PARTS") && !rows_with(R_OUTLOUD, -1) && !rows_with(R_USBFULL, -1) &&
       !rows_with(R_FINETUNE, -1) && !rows_with(R_NOTELOCK, -1),
       "no sound (1.0.10): the section is PARTS, with no OUTPUT, USB AUDIO, FINE TUNE or the basses' NOTE LOCK");
#else
    ok(!strcmp(GLOBAL_SECTIONS[2], "AUDIO") && rows_with(R_OUTLOUD, -1) && rows_with(R_USBFULL, -1) &&
       rows_with(R_FINETUNE, -1) && rows_with(R_NOTELOCK, -1), "with sound: AUDIO, with its rows");
#endif
    printf("  AUDIO: %d rows, PART ON %d\n", ui.list_n, rows_with(R_PARTON, -1));
    close_overlay();

    set_view(V_SEQ);                                   /* the part knob (ALGO), all the way up, then back */
    printf("  parts:");
    for (i = 0; i < 2 * (NPARTS + 2); i++) {
        printf(" %s", part_display(ui.part));
        seen |= 1 << ui.part;
        enc_acc[EN_ALGO] = i < NPARTS + 2 ? 1 : -1;
        input();
        ui_frame();
        if (i == NPARTS + 1)
            at_end = ui.part == part_at(shown - 1);
    }
    printf("\n");
    ok(at_end, "the last part shown is the end of the knob");
    ok(ui.part == PART_909, "and the first, back down");
    ok(!(seen & (1 << PART_BRK)) == !!X0X_TZR_HIDE_BREAK, X0X_TZR_HIDE_BREAK ? "the part knob never reaches BREAK"
                                                                       : "the part knob reaches BREAK");
    ok((seen & ((1 << PART_909) | (1 << PART_808))) == ((1 << PART_909) | (1 << PART_808)), "it reaches both drum machines");
    ok(!(seen & bass_mask) == !!X0X_TZR_HIDE_BASS, X0X_TZR_HIDE_BASS ? "and never a bass (CHICAGO, MIAMI: 1.0.10)"
                                                                     : "and both basses");

    {                                                  /* SONG: a column and a pattern knob for each part shown */
        int spat = 0, spat_brk = 0, spat_bass = 0, srep = 0;
        set_view(V_SONG);
        for (i = 0; i < pg.n; i++)
            for (int k = 0; k < 4; k++) {
                spat += pg.r[i][k].kind == R_SPAT;
                spat_brk += pg.r[i][k].kind == R_SPAT && pg.r[i][k].a == PART_BRK;
                spat_bass += pg.r[i][k].kind == R_SPAT && ((1 << pg.r[i][k].a) & bass_mask);
                srep += pg.r[i][k].kind == R_SREP;
            }
        ok(spat == shown && !spat_brk == !!X0X_TZR_HIDE_BREAK && !spat_bass == !!X0X_TZR_HIDE_BASS && srep == 1,
           "SONG: a pattern knob for each part shown, and REPEAT");
        if (!tzr_audio)                                /* (the knobs' width: DRUM MACHINE did not fit) */
            ok(!strcmp(pref_name(PR(R_SPAT, PART_909, 0, 0)), "DRUM") &&
               !strcmp(pref_name(PR(R_SPAT, PART_808, 0, 0)), "DRUM 2"), "SONG: the drum knobs say DRUM and DRUM 2");
        ui_frame();
        shot("song");
    }
    set_view(V_HOME);                                  /* HOME: a lane and a lit black key for each part shown */
    ui_frame();
    shot("home");
    brk_lit = 0;
    {
        leds();                                        /* (the host keeps them: lit_keys, dim_keys) */
        for (i = 0; i < NPARTS; i++) {
            int on = (int)(((lit_keys | dim_keys) >> BLACK_KEY[i]) & 1u);
            if (i >= shown) brk_lit |= on;
            else if (!on) brk_lit = 2;
        }
        ok(brk_lit == 0, "HOME: the black keys of the parts shown light, and no other");
    }
    set_view(V_MIX);
    ui_frame();
    shot("mix");
#if X0X_TZR_NOSOUND
    ok(audio < 0, "no sound: no AUDIO row");
    ok(first == R_CLKSRC, "no sound: MIDI + CLOCK starts as before");
    ok(tzr_audio == 0, "no sound: AUDIO stays OFF");
    ok(!strcmp(part_display(PART_909), "DRUM MACHINE") && !strcmp(part_display(PART_808), "DRUM MACHINE 2"),
       "no sound: the drum parts are DRUM MACHINE and DRUM MACHINE 2");
    ok(!strcmp(pref_name(PR(R_MIDICH, PART_909, 0, 0)), "DRUM MIDI CH") &&
       !strcmp(pref_name(PR(R_MIDICH, PART_808, 0, 0)), "DRUM 2 MIDI CH"), "no sound: their channel rows say so");
    ok(X0X_TZR_HIDE_BREAK && X0X_TZR_HIDE_BASS && shown == 2, "no sound: the two drum machines shown, no bass, no BREAK");
    seq.part_off = 0;
    ok(SEQ_PART_OFF(&seq, PART_303A) && SEQ_PART_OFF(&seq, PART_303B) && !SEQ_PART_OFF(&seq, PART_909) &&
       !SEQ_PART_OFF(&seq, PART_808) && seq.part_off == 0,
       "no sound: the basses play and send nothing (as OFF), their saved setting unchanged");
#else
    ok(audio == 3, "with sound: the AUDIO row after NOTES OUT");
    ok(!X0X_TZR_HIDE_BREAK && !X0X_TZR_HIDE_BASS && shown == 5, "with sound: the five parts, the basses and BREAK too");
    seq.part_off = 0;
    ok(!SEQ_PART_OFF(&seq, PART_303A) && !SEQ_PART_OFF(&seq, PART_303B), "with sound: the basses play");
#endif
    printf("%s\n", fails ? "FAILED" : "OK");
    return fails != 0;
}
