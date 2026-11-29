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
