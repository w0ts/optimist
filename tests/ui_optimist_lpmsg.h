/* SPDX-License-Identifier: GPL-3.0-only */
/* tests/ui_optimist_test.c: a Launchpad pad action's message (the User, 2026-11-29: "feedback messages on the FM-1 screen like we have them
 * on wishes ... full screen with the same big font we have on 4 line menus"). ui_lpmsg (op_state.c) shows it over the whole screen under
 * the header (op_overlay 7, op_graph.c lpm_paint) in the large face for about 1 s, the newest replacing it. The screen behind is drawn
 * again in place when it ends: never a black clear of the whole LCD (the flash test of ui_optimist_lpflash.h: full_fills). Included by
 * ui_optimist_test.c after ui_optimist_lpflash.h. */
static void lpm_open(void)
{
    reset_ui();
    lpm_t = lpm_gap = lpm_has = 0;
    song.sel = 0;
    tap(B_SEQ);
    frames(3);
}
static int lpm_drawn_big(const char *s)                 /* s was drawn since txlog_reset, in the large face */
{
    uint32_t i;
    for (i = 0; i < txlog_n && i < sizeof txlog / sizeof txlog[0]; i++)
        if (!strcmp(txlog[i].s, s) && txlog[i].f == font_big())
            return 1;
    return 0;
}
static int lpm_screen_same(const uint16_t *a)            /* the panel's rows (under the header, above the load lines) as in a */
{
    return !memcmp(a + OH_HEAD * 240u, screen + OH_HEAD * 240u, (OP_FOOT_Y - OH_HEAD) * 240u * sizeof screen[0]);
}
static void lpm_tests(void)
{
    static uint16_t before[240 * 240];
    uint32_t f0;
    lpm_open();
    memcpy(before, screen, sizeof before);
    f0 = full_fills;
    txlog_reset();
    ui_lpmsg("SCALE DORIAN");
    frames(2);
    check(ui.overlay == 7u && lpm_t > 0, "Launchpad message: shown as the overlay (7)");
    check(lpm_drawn_big("Scale dorian"), "Launchpad message: drawn through the large face, sentence case (the 4-line pages')");
    check(px_in(0, OH_HEAD + 40u, 240, 60, C_WHITE), "Launchpad message: its letters in the middle of the panel, full screen under the header");
    check(!lpm_screen_same(before), "Launchpad message: the panel behind is covered");
    ppm("opt-lpmsg");
    check(text_w(font_big(), "Scale dorian") <= 232, "Launchpad message: 'Scale dorian' fits one line");
    /* the same words again: they stay, nothing is drawn again */
    txlog_reset();
    frames(3);
    ui_lpmsg("SCALE DORIAN");
    frames(2);
    check(txlog_n == 0u, "Launchpad message: the same words again redraw nothing (their time starts afresh)");
    /* a second, different message: waits out the gap, then replaces the first */
    frames(OP_LPMSG_GAP);
    txlog_reset();
    ui_lpmsg("OCTAVE 3");
    frames(2);
    check(lpm_drawn_big("Octave 3") && !strcmp(lpm_txt, "OCTAVE 3") && ui.overlay == 7u, "Launchpad message: a second replaces the first");
    /* a flood: only the newest of a burst is shown, after the gap; the repaints are few */
    txlog_reset();
    ui_lpmsg("TRACK 1");
    ui_lpmsg("TRACK 2");
    ui_lpmsg("TRACK 3");
    ui_lpmsg("TRACK 4");
    frames(OP_LPMSG_GAP + 3u);
    check(!strcmp(lpm_txt, "TRACK 4") && lpm_drawn_big("Track 4") && !lpm_drawn_big("Track 2"),
          "Launchpad message: a burst shows the newest only, after the gap (no flood of repaints)");
    /* it goes away by itself in about a second, with no black flash and the screen behind drawn again in place */
    frames(OP_LPMSG_FRAMES + 4u);
    check(lpm_t == 0u && ui.overlay == 0u, "Launchpad message: gone by itself after about 1 s");
    frames(3);
    check(full_fills == f0, "Launchpad message: appearing, replacing and ending cleared the LCD to black 0 times");
    check(lpm_screen_same(before), "Launchpad message: the screen behind is drawn again as it was");
    /* nothing pending costs nothing: the flags stay 0 */
    check(!(lpm_t | lpm_gap | lpm_has), "Launchpad message: nothing pending: every flag 0");
    /* two lines: a long text is broken at a space, each line in the large face */
    txlog_reset();
    ui_lpmsg("REMOTE CONTROL OFF");
    frames(2);
    check(lpm_drawn_big("Remote control") && lpm_drawn_big("off") && lpm.n == 2u, "Launchpad message: a long text breaks at a space into lines of the large face");
    {
        uint32_t k, ok = 1;
        for (k = 0; k < lpm.n; k++)
            ok &= text_w(font_big(), lpm.l[k]) <= LPM_W;
        check(ok, "Launchpad message: every line fits the screen's width");
    }
    frames(OP_LPMSG_FRAMES + 4u);
    /* never over a question */
    lpm_open();
    op_arm(ARM_OP, OA_MISSING, 0, "MISSING", "PHYS T2", 0);
    frames(2);
    txlog_reset();
    ui_lpmsg("OCTAVE 4");
    frames(3);
    check(ui.overlay == 1u && lpm_t == 0u && !lpm_drawn_big("Octave 4"), "Launchpad message: not shown over a question (the modal)");
    op_disarm();
    frames(3);
    /* a message showing when a question comes: the question wins, the message does not come back after it */
    lpm_open();
    ui_lpmsg("OCTAVE 5");
    frames(3);
    op_arm(ARM_OP, OA_MISSING, 0, "MISSING", "PHYS T2", 0);
    frames(3);
    check(ui.overlay == 1u && lpm_t == 0u, "Launchpad message: a question that comes while it shows takes over, the message is dropped");
    op_disarm();
    frames(OP_LPMSG_FRAMES);
    check(ui.overlay == 0u, "Launchpad message: ... and it does not come back after the question");
    /* never over NAME */
    lpm_open();
    name_user(0);
    frames(3);
    check(name_on(), "Launchpad message: (NAME is open)");
    ui_lpmsg("OCTAVE 6");
    frames(3);
    check(lpm_t == 0u && ui.overlay != 7u, "Launchpad message: not shown over the NAME screen");
    name_close();
    go_home();
    frames(3);
    /* the overlay while it shows, then nothing */
    lpm_open();
    ui_lpmsg("OCTAVE 7");
    frames(2);
    check(op_overlay() == 7u, "Launchpad message: (the overlay is 7 while it shows)");
    frames(OP_LPMSG_FRAMES + 2u);
    check(op_overlay() == 0u && !(lpm_t | lpm_gap | lpm_has), "Launchpad message: ended, nothing is up");
#if FELUCCA_LAUNCHPAD
    /* the adapter: what jank's core says comes through lp_messages as the overlay, and the unit's own refusal too */
    lpm_open();
    txlog_reset();
    jlapp_say(&lp.app, "SCALE %s", "MINOR");
    lp_messages();
    frames(2);
    check(ui.overlay == 7u && lpm_drawn_big("Scale minor"), "Launchpad message: jank's SCALE MINOR reaches the screen from the adapter");
    frames(OP_LPMSG_FRAMES + 4u);
    lpm_open();
    song.playing = 1;
    arrangement_enabled = 1;
    lu_rec(1);
    frames(2);
    check(ui.overlay == 7u && !strcmp(lpm_txt, "STOP THE SONG FIRST"), "Launchpad message: the unit's 'STOP THE SONG FIRST' is the overlay too");
    song.playing = 0;
    arrangement_enabled = 0;
    frames(OP_LPMSG_FRAMES + 4u);
    /* the Delete button's message (the User 2026-11-29): 26 characters, longer than jank's 20: the FM-1's own text, kept whole and wrapped on the screen */
    lpm_open();
    txlog_reset();
    check(strlen(JLAPP_TXT_DELETE) > 20u && JLAPP_MSG_MAX <= OP_LPMSG_MAX, "Launchpad message: the Delete text is the FM-1's long one and its buffer holds it");
    lp.app.live_state = JDL_LIVE;
    lp.app.n.track = 1;
    {
        struct jlx_ev ev = {JLX_SIDE, 0, 0, JLAPP_SIDE_DELETE, 127};
        struct jlapp_act o[2];
        (void)jlapp_on_lpx_acts(&lp.app, &ev, o, 2);
        ev.value = 0;
        (void)jlapp_on_lpx_acts(&lp.app, &ev, o, 2);
    }
    lp_messages();
    frames(2);
    check(ui.overlay == 7u && !strcmp(lpm_txt, "DELETE NOTE UNDER PLAYHEAD") && lpm.n >= 2u && lpm.n <= 3u && lpm_drawn_big("Delete note") && lpm_drawn_big("under playhead"), "Launchpad message: DELETE NOTE UNDER PLAYHEAD shows whole, wrapped in the large face");
    for (uint32_t k = 0; k < lpm.n; k++)
        check(text_w(font_big(), lpm.l[k]) <= 232, "Launchpad message: ... each line fits the screen");
    frames(OP_LPMSG_FRAMES + 4u);
#endif
}
