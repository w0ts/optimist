/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/ui_optimist_test.c with FELUCCA_LAUNCHPAD=1: a Launchpad write never clears the whole screen to black (the User, 2026-11-29:
 * "the FM-1 screen flashes black on every Launchpad write"). lu_step and its siblings (lp_unit.c) set ui.force, which op_frame_draw
 * answers with lcd_fill(0, 0, 240, 240, C_BLACK); the panel's own edits never do (the bands' signatures repaint what changed).
 * The panel's step edit is the control. Included by ui_optimist_test.c after launchpad.c. */
#if FELUCCA_LAUNCHPAD
#include "../firmware/src/io/launchpad/launchpad.c"
static void lpf_open(void)
{
    reset_ui();
    song.sel = 0;
    track_defaults_steps(TSEL);
    TSEL->p[P_SLEN] = 32;                               /* (two pages: a loop of one is a real loop) */
    tap(B_SEQ);
    frames(3);
}
static void lpf_act(uint8_t kind, uint8_t track, uint8_t note, uint8_t vel, uint8_t step, uint8_t op)
{
    struct jlapp_act a;
    memset(&a, 0, sizeof a);
    a.kind = kind, a.track = track, a.note = note, a.vel = vel, a.step = step, a.op = op;
    lp_act(&a);
}
/* Record HELD from the Launchpad's scene 8 (the User 2026-11-29): the panel's REC ring and clear (ui_optimist_rechold.h is the panel's own), jank's core timing them. The ring paints in place (no black fill of the
 * whole screen while it fills, a message does not cover it), the clear is the panel's (the same pattern left behind), one undo level (SAVE then HOME), let go before the end: nothing. */
static void lpf_cc(uint32_t cc, uint32_t val) { lp_in(0x1Bu | 0xB0u << 8 | cc << 16 | val << 24); }
static void lpf_run(uint32_t ms)                        /* the UI's frames and the Launchpad's step, for ms */
{
    uint32_t t0 = fm1_ms;
    while (fm1_ms - t0 < ms) {
        frame();
        lp_step(fm1_ms);
    }
}
static void lpf_pattern(track_t *t)                     /* a pattern with notes and, when the store is there, a lock */
{
    track_defaults_steps(t);
    t->step[0].time = ST_NOTE, t->step[0].n = 1, t->step[0].note[0] = 60;
    t->step[4].time = ST_NOTE, t->step[4].n = 1, t->step[4].note[0] = 64;
    t->step[9].time = ST_NOTE, t->step[9].n = 1, t->step[9].note[0] = 67;
}
static void lpf_rechold_tests(void)
{
    track_t *t = &trk[1];
    static track_t after_lp;
    uint32_t f0;
    reset_ui();
    if (song.playing)
        tap(B_PLAY), frames(3);
    song.sel = 1;
    song.rec = 0;
    rec_wait = 0;
    lp_attach("Launchpad X");
    lp.app.n.track = 1;
    lpf_pattern(t);
    frames(3);
    lpf_cc(19, 127);                                    /* Record held on T2 */
    lpf_run(500);
    check(rec_wait && !rh.ring, "Launchpad REC hold: 0.5 s: still the tap's arm, no ring");
    f0 = full_fills;
    lpf_run(300);
    check(!rec_wait && !song.rec && rh.ring && rh.lp && rh.trk == 1u && op_overlay() == 3u, "Launchpad REC hold: past 0.7 s the arm is undone and the panel's ring is up (overlay 3)");
    f0 = full_fills;
    txlog_reset();
    ui_lpmsg("TRACK 3");                                /* a message must not cover the ring */
    lpf_run(650);
    check(op_overlay() == 3u && px_in(80, OP_PY + MODAL_H / 2u - 50u, 80, 14, trk_col(1)) && t->step[0].n == 1, "Launchpad REC hold: the ring half full in T2's colour, no message over it, nothing cleared yet");
    printf("lpflash: rec hold ring: full-screen black fills %u (control 0)\n", full_fills - f0);
    check(full_fills == f0, "Launchpad REC hold: the ring fills in place: 0 full-screen black fills");
    ppm("opt-lp-rec-hold");
    lpf_run(800);
    check(!rh.ring && !rh.lp && t->step[0].n == 0 && t->step[4].n == 0 && t->step[9].n == 0 && !strcmp(ui.msg, "T2 CLEARED") && !rec_wait, "Launchpad REC hold: held to the end (0.7 + 1.3 s): T2 cleared, said as the panel says it, not armed");
    memcpy(&after_lp, t, sizeof after_lp);
    lpf_cc(19, 0);
    lpf_run(50);
    check(t->step[0].n == 0 && !rh.ring, "Launchpad REC hold: let go after: nothing more");
    press(B_SAVE);                                      /* SAVE then HOME: undo, one level */
    press(B_HOME);
    release(B_HOME);
    release(B_SAVE);
    check(t->step[0].n == 1 && t->step[4].n == 1 && t->step[9].n == 1, "Launchpad REC hold: undo (SAVE then HOME): the whole pattern back, in one level");
    check(undo_apply(1) && t->step[0].n == 0 && t->step[9].n == 0, "Launchpad REC hold: redo clears it again: the clear is one undo level");
    /* the panel's own hold on the same pattern leaves the same pattern behind */
    lpf_pattern(t);
    frames(3);
    rh_hold_ms(700 + 1300 + 50);
    release(B_REC);
    frames(2);
    check(!memcmp(t->step, after_lp.step, sizeof t->step) && t->p[P_SLEN] == after_lp.p[P_SLEN], "Launchpad REC hold: the pattern left is the panel's REC ring's, step for step");
    /* let go before the end: nothing cleared, the ring gone, the screen repainted */
    lpf_pattern(t);
    frames(3);
    lpf_cc(19, 127);
    lpf_run(1500);
    check(rh.ring && rh.lp, "Launchpad REC hold: the ring fills again");
    lpf_cc(19, 0);
    frames(3);
    check(!rh.ring && !rh.lp && t->step[0].n == 1 && t->step[9].n == 1 && op_overlay() != 3u && !rec_wait, "Launchpad REC hold: let go at 1.5 s: the ring gone, the pattern untouched");
    lpf_run(2500);
    check(t->step[0].n == 1 && !rh.ring, "Launchpad REC hold: and nothing later");
    lp_detach();
    track_defaults_steps(t);
    song.sel = 0;
    reset_ui();
}
static void lpf_tests(void)
{
    uint32_t f0, s0;
    lpf_open();                                         /* control: the panel's own step edit */
    f0 = full_fills, s0 = ui.sig[2];
    key(WK(5));
    frames(2);
    check(step_on(&TSEL->step[5]) || TSEL->step[5].n, "Launchpad flash: the panel's step key set step 5");
    check(full_fills == f0, "Launchpad flash: the panel's step edit clears the screen to black 0 times");
    check(ui.sig[2] != s0, "Launchpad flash: ... the grid repainted (its signature changed)");
    lpf_open();                                         /* the Launchpad's step */
    f0 = full_fills, s0 = ui.sig[2];
    lpf_act(JLAPP_ACT_STEP, 0, 60, 100, 7, JDL_STEP_TRIG);
    frames(2);
    check(TSEL->step[7].n == 1, "Launchpad flash: the Launchpad's step 7 is set");
    printf("lpflash: step: full-screen black fills %u (control 0), grid sig %s\n", full_fills - f0, ui.sig[2] != s0 ? "changed" : "same");
    check(full_fills == f0, "Launchpad flash: lu_step clears the screen to black 0 times");
    check(ui.sig[2] != s0, "Launchpad flash: ... the grid repainted (its signature changed)");
    lpf_open();                                         /* the chord gesture's writes: a replace then an add */
    f0 = full_fills, s0 = ui.sig[2];
    TSEL->p[P_VOICE] = V_POLY;
    lpf_act(JLAPP_ACT_STEP, 0, 60, 100, 9, JDL_STEP_REPLACE);
    lpf_act(JLAPP_ACT_STEP, 0, 64, 100, 9, JDL_STEP_ADD);
    frames(2);
    check(TSEL->step[9].n == 2 && TSEL->step[9].note[0] == 60 && TSEL->step[9].note[1] == 64, "Launchpad flash: a chord replace + add write the step's two notes");
    check(full_fills == f0, "Launchpad flash: the chord acts clear the screen to black 0 times");
    lpf_open();                                         /* the loop selector (page 1 only: the second page loops) */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_LOOP, 0, 1, 1, 0, 1);
    frames(2);
    printf("lpflash: loop: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: the loop act clears the screen to black 0 times");
    lpf_open();                                         /* a mixer fader */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_MIX, 0, 0, 40, 0, 0);
    frames(2);
    printf("lpflash: mix: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: a mixer fader clears the screen to black 0 times");
    lpf_open();                                         /* the mute mask: T1 muted */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_MUTE, 0, 1, 0, 0, 0);
    frames(2);
    check(TSEL->p[P_MUTE] == 1, "Launchpad flash: T1 is muted");
    printf("lpflash: mute: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: a mute clears the screen to black 0 times");
    lpf_open();                                         /* the scale page: SCL and ROOT of the selected part */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_SCALE, 0, 2, 3, 0, 0);
    frames(2);
    check(TSEL->p[P_SCALE] == 2 && TSEL->p[P_ROOT] == 3, "Launchpad flash: the scale act wrote SCL and ROOT");
    printf("lpflash: scale: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: the scale act clears the screen to black 0 times");
    lpf_open();                                         /* grid speed: the track's SEQ DIV (scene 3) */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_GRID, 0, JLAPP_GRID_32, 0, 0, 0);
    frames(2);
    check(TSEL->p[P_SDIV] == 19, "Launchpad flash: the grid act wrote the track's DIV (1/32)");
    printf("lpflash: grid: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: the grid act clears the screen to black 0 times");
    lpf_open();                                         /* solo (scene 7): the mask's solo bit of T1 */
    f0 = full_fills;
    lpf_act(JLAPP_ACT_MUTE, 0, 1, 0, 0, 1);
    frames(2);
    check(song.solo & 1u, "Launchpad flash: T1 is soloed");
    printf("lpflash: solo: full-screen black fills %u\n", full_fills - f0);
    check(full_fills == f0, "Launchpad flash: a solo clears the screen to black 0 times");
    song.solo = 0;
    lpf_rechold_tests();
#if FELUCCA_AUTO
    lpf_open();                                         /* a step's mute (Mute held + a step pad) */
    lpf_act(JLAPP_ACT_STEP, 0, 60, 100, 7, JDL_STEP_TRIG);
    frames(2);
    f0 = full_fills, s0 = ui.sig[2];
    lpf_act(JLAPP_ACT_STEP_MUTE, 0, 0, 0, 7, 1);
    frames(2);
    check(step_muted(TSEL, 7, 0), "Launchpad flash: step 7 is muted");
    printf("lpflash: step mute: full-screen black fills %u, grid sig %s\n", full_fills - f0, ui.sig[2] != s0 ? "changed" : "same");
    check(full_fills == f0, "Launchpad flash: a step mute clears the screen to black 0 times");
    check(ui.sig[2] != s0, "Launchpad flash: ... the grid repainted (the muted step shows)");
#endif
}
#endif
