/* SPDX-License-Identifier: GPL-3.0-only */
/* The panel (docs/UI-OPTIMIST-DESIGN.md 2 The grammar) and the entry points the core calls (system/main.c).
 *   SELECT       the cursor: the row               ALGORITHM   the walk MASTER T1..DR the lanes, the page's part (op_walk.c)
 *   PRESETS      the sound (DR: the kit; a lane: its own sound)   KNOB 1..4   the cursor row's cells; a turn makes its cell hot
 *   SAVE tapped  YES: enter, toggle, do, confirm    HOME tapped NO: cancel, back; at the root nothing
 *   SHIFT held + a knob: the cell to its default; + a key: its mute; SHIFT2 + a key: it selected (shift_keys); + a button: op_combos.c
 *   SAVE held + a button: save what it owns (op_combos.c); SAVE then HOME: undo, HOME then SAVE: redo
 *   ENV LFO EDIT FX SCL ARP SEQ tapped: their rows of SOUND (again: the family's next, past the last the first); the global FX screen: FX on the mixer's MASTER row, or ALGORITHM left past T1 on a page (SCOPE: its master source)
 *   GLO tapped: GLOBAL; on GLOBAL SYSTEM, on SYSTEM GLOBAL (op_global.c: their settings lists, where SELECT pages, a knob picks and
 *   sets its line, PRESETS does nothing; ALGORITHM moves their cursor a line); the mixer's knob sets are SELECT's
 *   FX EDIT ARP SCL GLO LFO held: the performance layers (op_layers.c); PLAY held: the TEMPO page (op_tempo.c); SAVE held on PROJECT: SONG
 *   On the mixer: SAVE tapped PROJECT (always, D6), SHIFT held alone nothing (D1); a family button with no rows nothing
 *   PLAY tapped: start / stop (when let go); REC: record the selected track (stopped it arms)
 * SAVE, HOME and the page buttons act when let go, and only when nothing else was pressed, turned or played while
 * they were down (a page button: and held less than LAY_TAP_MS): that is how a tap, a layer and a combination are
 * told apart. OCT- / OCT+ held alone + a key: SHIFT mutes it, SHIFT2 selects it (shift_keys); STEP's white keys: a ghost /
 * hard hit. */

/* ---- moving */
static void op_rows_fix(void)                          /* the cursor inside the rows (another track: other rows) */
{
    uint32_t n;
    if (ui.scr == SCR_SOUND && snd_fam != SND_ALL)
        snd_family(snd_fam);                            /* (another track: the family may have no rows there) */
    n = SCR->rows();
    op_keep(n);                                         /* (rows came or went: the cursor on its page still, op_keep.c) */
    if (ui.row[ui.scr] >= n)
        ui.row[ui.scr] = (uint8_t)(n ? n - 1u : 0u);
}
static void op_row_pick(uint32_t r)
{
    step_cards_show();                                  /* (STEP: a page change shows the cards) */
    if (r == ui.row[ui.scr])
        return;
    ui.row[ui.scr] = (uint8_t)r;
    ui.hot = 0;                                         /* (the SOUND row: PRESETS is the preset again) */
    ui.hot_lit = 0;
    op_disarm();                                        /* (the question was about the other row) */
}
static int sys_scr(uint32_t scr) { return scr == SCR_SYSTEM || scr == SCR_GLOBAL; }   /* SYSTEM's settings shown */
/* the pages whose keys have a job of their own, so they play nothing (the user, 2026-10-30: "every page without a track"
 * plays the selected track, "exception the patterns/save page that use the keyboard of course"; before, 2026-10-13, no
 * page without a track played): PROJECT (its slot rows pick the slot, op_project.c prj_key) and SONG off its PATTERNS row
 * (the scenes, the parts window: op_song.c song_keys). There the keys play and send nothing, light nothing and start no
 * pick or record. Everywhere else, GLOBAL, SYSTEM (INFO: the meters while playing), MASTER FX, the mixer's MASTER row,
 * USB IN and SCOPE included, the keys play the selected track as on its own pages. SONG's PATTERNS row launches
 * patterns (a layer's); TEMPO's keys (PLAY held) are the MIX layer's; NAME, the memory list and the Wi-Fi password own
 * their keys (page_owned). The layers (a held button) are not these pages: their keys stay theirs (ui_input: the lock
 * is LY_PLAY then) */
/* MASTER entered by both OCT: the keys stay the track's that was left (the user, 2026-10-15: "when we go to master using OCT+ and
 * OCT- at the same time, the keyboard should still work"). mk_trk (op_walk.c) = that track + 1, 0 none; op_walk.c oct_master_toggle sets it.
 * Any other way to MASTER (ALGORITHM, the mixer's row) keeps the keys silent. Lives only on the mixer / master FX screen
 * with MASTER selected and the same track selected: leaving MASTER, or another track picked, clears it */
static int mk_live(void)
{
    if (mk_trk && (!(ui.scr == SCR_HOME || ui.scr == SCR_FX) || !master_sel() || song.sel != mk_trk - 1u))
        mk_trk = 0;
    return mk_trk != 0;
}
static int keys_none(void)
{
    if (mk_live())
        return 0;
    return ui.scr == SCR_PROJECT
           || (ui.scr == SCR_SONG && !song_on_pat_row());   /* (SONG's PATTERNS row: the keys launch patterns, a layer's) */
}
/* ALGORITHM walks the track only where there is one (the user, 2026-10-14: "it makes no sense to change track when i am
 * on a page that has no track"). The header's classification (HEAD_TRK_SCR / HEAD_TRK_LY, op_draw.c), so the badge and
 * the walk agree, plus the mixer (its rows are the tracks) and SCOPE (no badge, but its source follows ALGORITHM). Inert:
 * SYSTEM (BLE list; GLOBAL and SYSTEM's lists: ALGORITHM scrolls their lines, glo_walk), PROJECT, SONG, MASTER FX (opened by the FX button; reached by the walk it is the walk's MASTER
 * stop and ALGORITHM right leaves it), TEMPO, NAME, an armed question; a held layer follows the layer's
 * own flag (ERASE, STEP, SCALE, OPS walk; FX, ROLL, MIX, SONG do not; PATTERNS walks T1..DR, op_layers.c). The master FX cards in a layer
 * (ui.master) keep the walk: it is how you leave MASTER */
static int algo_has_track(void)
{
    uint32_t l = lay_now();
    if (page_owned() || op_armed())
        return 0;
    if (l != LY_PLAY)
        return HEAD_TRK_LY[l % LY_COUNT];
    if (ui.scr == SCR_FX)
        return fx_by_walk;                              /* (MASTER reached by the walk: ALGORITHM right leaves it; opened by FX: no track) */
#if FELUCCA_SD_UI
    if (sdc_track_page())
        return 1;                                       /* (a card's PRESETS, SAMPLES: op_sdcard.c) */
#endif
    return ui.scr == SCR_HOME || ui.scr == SCR_SCOPE || HEAD_TRK_SCR[ui.scr % SCR_N];
}
/* both OCT together (tapped, let go): the track <-> MASTER toggle (op_walk.c oct_master_toggle). Where a track or MASTER is: not on
 * NAME, under a question, in a layer, or on a page with neither (GLOBAL, SYSTEM, PROJECT, SONG) */
static int oct_master_ok(void)
{
    return !page_owned() && !op_armed() && lay_now() == LY_PLAY && !ft_on && (algo_has_track() || master_sel());
}
static void oct_master_toggle(void);                    /* op_walk.c */
static uint8_t oct_both;                                /* both OCT are down and nothing else was used: the toggle when they are let go */
static uint32_t oct_both_t;                             /* (when both went down: FOLD wants a quick tap) */
#define FOLD_TAP_MS 400u                                /* both OCT let go within this on a synth track's STEP: FOLD on / off */
static int oct_fold_here(void) { return ui.scr == SCR_STEP && !is_drum(TSEL) && !st.held && !op_armed() && !page_owned(); }
static void op_enter(uint32_t scr)
{
    fx_by_walk = 0;                                     /* (a screen entered: the master FX screen is the walk's again only via walk_master_in) */
    rt_keep();                                          /* (a return's pages left: their row kept, op_mixer.c) */
    uint8_t from_master = ui.scr == SCR_HOME && mx_row() == MXR_MASTER;   /* (SCOPE opened on the mixer's MASTER row: its source) */
    uint8_t from_ret = (uint8_t)(ui.scr == SCR_HOME && mx_is_ret(mx_row()) ? 1u + mx_row() - MXR_RET0 : 0u);   /* (... a return's) */
    if (ui.scr == SCR_SCOPE)
        ui.master = 0, ui.sret = 0;                     /* (the scope's MASTER or return source goes with the scope) */
    if (scr != ui.scr && (sys_scr(ui.scr) || (tp.on && sys_scr(tp.prev))))
        sys_leave();                                    /* (SYSTEM or GLOBAL left: their settings saved; the TEMPO page over
                                                         * them: ui.scr is SCR_TEMPO) */
    if (tp.on)                                          /* (a screen entered from the TEMPO page: it is closed) */
        tp.on = 0, clk_nudge = 0;
    lx_undo_end();                                      /* (and from the LANE FX page: its knobs' undo level closed) */
    lx.on = 0;
    speek.on = 0;                                          /* (and from a held step's cards) */
    if (scr == SCR_PROJECT && ui.scr != SCR_PROJECT && prj_cur >= 0)
        song.g[G_SLOT] = (int16_t)(prj_cur + 1);        /* (PROJECT opens on the slot loaded or saved last) */
    ui.scr = (uint8_t)(scr % SCR_N);
    if (scr == SCR_SCOPE)
        ui.master = from_master, ui.sret = from_ret;
    if (scr == SCR_FX)                                  /* (the FX screen opened: MASTER's until a return's is asked, op_mixer.c rt_open) */
        ui.fxo = 0;
    if (scr == SCR_FX)                                  /* (the master FX opened: right goes to SOUND T1, unless the walk */
        ui.m_scr = SCR_SOUND, ui.m_fam = SND_ALL, ui.m_row = 0;   /* sets where it came from: op_walk.c) */
    step_reset();                                       /* (STEP: the keys are steps again, nothing held) */
    /* (STEP keeps its page: it opens on the one it was left on, the user 2026-10-13: "screen should remember its page") */
    snd_fam = SND_ALL;                                  /* (SOUND entered: every row; a page button narrows it) */
    ui.toast_t = 0;                                     /* (a result belongs to the screen it was done on) */
    prj_op_reset();                                     /* (PROJECT's operation is LOAD again: op_prjflow.c) */
    ui.cards_t = 0;
    cards_snap_use = 0;                                 /* (STEP's held-step snapshot goes with its cards) */
    cards_long = 0;                                     /* (the long time lasts until STEP is left) */
    ui.hot = 0;
    ui.hot_lit = 0;
    op_disarm();
    op_rows_fix();
    ui.force = 1;
}
static void go_home(void)                               /* power-on, a new project: the mixer, MASTER */
{
    op_enter(SCR_HOME);
    ui.lane = 0;                                        /* (the drum track: DR itself, its kit) */
    ui.row[SCR_HOME] = (uint8_t)(MXR_T1 + song.sel);   /* (the mixer opens on the track: MASTER is above it) */
}
/* the PAGES entry the cursor is on (main.c's breadcrumb) */
static uint32_t op_cursor_page(void)
{
    uint32_t r = ui.row[ui.scr];
    if (ui.scr == SCR_SOUND && snd_page(r))             /* (a lane's LFO, this UI's own page: PAGES' LFO) */
        return lane_lfo_pg(snd_page(r)) ? page_first(snd_page(r)->fam) : lane_fx_pg(snd_page(r)) ? page_first(FAM_FX) : smp_pg(snd_page(r)) ? src_page_ix() : (uint32_t)(snd_page(r) - PAGES);
    if (ui.scr == SCR_FX)
        return fx_ix[r % OP_MAXROWS] == FX_RET_IX ? page_first(FAM_FX) : fx_ix[r % OP_MAXROWS];
    return page_first(FAM_TRK);
}
/* a page button tapped: SOUND with only its family's rows; again: the family's next row, from its last the first */
static int snd_has_fam(uint32_t fam)                    /* the selected track has rows of family fam */
{
    uint8_t keep = snd_fam;
    uint32_t n;
    if (fam == SND_FM6)
        return fm6_sel();
    snd_fam = (uint8_t)fam;
    n = page_rows(snd_row_page, snd_ix);
    snd_fam = keep;
    page_rows(snd_row_page, snd_ix);
    return n != 0;
}
static void op_jump_sound(uint32_t fam)
{
    if (ui.scr == SCR_SOUND && snd_fam == fam) {        /* again: the next row, round */
        op_row_pick(ui.row[SCR_SOUND] + 1u < SCR->rows() ? ui.row[SCR_SOUND] + 1u : 0u);   /* (past the last: the first) */
        return;
    }
    if (!snd_has_fam(fam))
        return;                                         /* (none on this track: nothing, as its dark LED says; P25) */
    if (ui.scr != SCR_SOUND)
        op_enter(SCR_SOUND);
    snd_fam = (uint8_t)fam;
    ui.row[SCR_SOUND] = 0xFF;                           /* (so that the pick below is a change) */
    op_row_pick(snd_mem_row(fam));                      /* (the family's page last shown on this track: op_screens.c) */
    ui.force = 1;
}
static void op_jump(uint32_t fam)
{
    op_jump_sound(fam == FAM_ENV && fm6_sel() ? SND_FM6 : fam);   /* (an FM6 track: its operators, op_fm6.c) */
}

/* ---- undo / redo: the message says which and where (as SLOOP's ui.c undo_say) */
static void op_undo(int redo)
{
    char b[32];
    if (!undo_apply(redo)) {
        ui_message(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO");
        return;
    }
    sync_reload = 1;
    ui.force = 1;
    str_cpy(b, redo ? "REDO" : "UNDO", sizeof b);
#if FELUCCA_UNDO_HISTORY
    {
        uint32_t n, m, tk, k;
        undo_status(&n, &m, &tk);
        k = str_len(b);
        b[k++] = ' ';
        fmt_int(b + k, (int32_t)n);
        k = str_len(b);
        b[k++] = '/';
        fmt_int(b + k, (int32_t)m);
        k = str_len(b);
        b[k++] = ' ';
        str_cpy(b + k, trk_tag(tk), sizeof b - k);
    }
#endif
    ui_message(b);
}

#if FXM_NEED
/* an effect's line or another buffer refused (fx/fx_arena.c, core/arena_bufs.c: bypassed until there is room): said
 * only once the refusal has stood MEM_SAY_MS, and only if it still stands then. The blocks are placed in turns (a
 * load, a boot: the parts, the effects, the card's sounds, the features), so a refusal the next pass's retry places
 * is no news (the user, 2026-11-07, on pink at power-on: "same silly error message i cannot understand"). Said in
 * plain words: what is off, and why */
#define MEM_SAY_MS 2000u
static uint32_t mem_news_ms;                            /* fm1_ms when the refusals waiting began (mem_news_on) */
static uint8_t mem_news_on;
static void mem_news_tick(void)
{
    uint32_t news;
    if (op_armed())
        return;
    fxm_news &= fxm_full;                               /* (placed meanwhile: not said) */
    news = fxm_news | arb_unsaid();
    if (!news) {
        const char *m;
        mem_news_on = 0;
        m = arb_said();                                 /* (PUNCH OFF; refusals placed meanwhile forgotten) */
        if (m)
            ui_message(m);
        return;
    }
    if (!mem_news_on) {
        mem_news_on = 1, mem_news_ms = fm1_ms;
        return;
    }
    if (fm1_ms - mem_news_ms < MEM_SAY_MS)
        return;
    mem_news_on = 0;
    if (fxm_news) {
        ui_message(fxm_news & 1u ? "MEMORY FULL: CHORUS OFF" : fxm_news & 2u ? "MEMORY FULL: DELAY OFF" :
                   fxm_news & 4u ? "MEMORY FULL: REVERB OFF" : "MEMORY FULL: INSERT FX OFF");
        fxm_news = 0;
    } else {
        const char *m = arb_said();
        if (m)
            ui_message(m);
    }
}
#endif

/* ---- memory short (engines.c part_mem_refused, model.c mem_offer): "DROP T2 FM6?" with the one confirm, red (it replaces
 * a part's sound with the silent placeholder); YES drops it and the change is tried again once its switch is done; a
 * confirm let go without YES (NO, another row, 3 s) passes to the next part; none left: MEMORY FULL: SOUND NOT LOADED,
 * given up */
static void mem_tick(void)
{
    fxz_tick();                                         /* (FX MEMORY: a TIME halved to fit a short DLY MEM, op_fxmem.c) */
#if PART_DROPS
    uint32_t k;
    char a[24];
    if (!part_mem_refused.on)
        lno.on = 0;                                     /* (the list entry that was refused: settled, op_edits.c) */
#if FXM_NEED
    mem_news_tick();
#endif
#if FMEM_ANY
    {                                                   /* a feature switched on with no room: its question (feat_mem.c) */
        uint32_t f;
        int red = 0;
        const char *v;
        if (fmem_gone() && ui.arm_scr == ARM_OP && ui.arm_row == OA_FMEM)
            op_disarm();                                /* (it stopped, or there is room now: nothing to ask) */
        v = fmem_ui(op_armed(), a, sizeof a, &f, &red);
        if (v) {
            op_arm(ARM_OP, OA_FMEM, f, v, a, red);
            return;
        }
    }
    if (!part_mem_refused.on)
        fmem_offer_reset();                             /* (a new refusal offers the idle features again) */
#endif
    if (ml_tick())                                      /* a load's refusals: its list (op_memlist.c), the edit's waits */
        return;
    if (!part_mem_refused.on || op_armed())
        return;
    if (mem_retry() >= 0 && (!part_mem_refused.on || part_mem_refused.waiting))
        return;                                         /* (done, or a dropped part still switching) */
#if FXZ_ANY
    if (fxz_offer_engine())
        return;                                         /* (first: smaller FX lines, when they free it; op_fxmem.c) */
#endif
#if FMEM_ANY
    {                                                   /* before any part: the features on but idle, all at once */
        uint32_t m = fmem_offer();
        if (m) {
            fmem_list(a, sizeof a, m);
            op_arm(ARM_OP, OA_FMOFF, m, "OFF", a, 1);
            return;
        }
    }
#endif
    if (!mem_offer(&k)) {
        part_mem_refused.on = 0;
        ui_message("MEMORY FULL: SOUND NOT LOADED");
        return;
    }
#if FXM_NEED
    if (k >= NPART) {                                   /* an effect's line (fx_arena.c, after every part): "REV 32 KB" */
        static const char *const FXN[3] = {"CHO", "DLY", "REV"};
        uint32_t n;
        str_cpy(a, FXN[(k - NPART) % 3u], sizeof a);
        str_app(a, " ", sizeof a);
        n = str_len(a);
        fmt_int(a + n, (int32_t)(fxm_bytes((k - NPART) % 3u) / 1024u));
        str_app(a, " KB", sizeof a);
        op_arm(ARM_OP, OA_DROP, k, "DROP", a, 1);
        return;
    }
#endif
    str_cpy(a, trk_tag(k), sizeof a);
    str_app(a, " ", sizeof a);
    str_app(a, trk_eng_name(&trk[k]), sizeof a);
    op_arm(ARM_OP, OA_DROP, k, "DROP", a, 1);
#endif
}

/* ---- YES and NO */
static void op_yes(void)
{
    if (op_armed()) {                                   /* confirm */
        uint32_t scr = ui.arm_scr, row = ui.arm_row, k = ui.arm_k;
        op_disarm();
        ui.toast_next = 1;                              /* (what it says: a toast in the middle) */
        if (scr == ARM_OP)
            op_act(row, k);
        else
            SCREENS[scr % SCR_N].yes(row, k, 1);
        ui.toast_next = 0;
        return;
    }
    if (st_holding()) {                                 /* a step held: the hot lock's HOLD, else its fill condition */
        held_yes();
        return;
    }
    if (pk_save())
        return;                                         /* (STEP, the cards down, a note picked: its cards, op_step.c) */
    if (!SCR->yes(ui.row[ui.scr], ui.hot, 0)) {         /* SAVE works on every page but SEQ (where it is "reverse", the user, 2026-10-14): where YES has
                                                         * nothing to do it opens PROJECT, as on the mixer (GLOBAL and SYSTEM too, 2026-10-15) */
        if (ui.scr == SCR_STEP) {
            (void)step_save_own();                      /* (STEP, no note picked: the pattern into its own slot; SAVE is also
                                                         * the TOOLS cards' verb and the undo chord's first half: no tap then) */
            return;
        }
        if (ui.scr != SCR_PROJECT)
            op_enter(SCR_PROJECT);
        else if (ui.row[SCR_PROJECT] != 0u)
            op_row_pick(0);                             /* (PROJECT's read-out lines: SAVE goes back to the first line, the project's own) */
    }
}
static void op_no(void)
{
    if (op_armed()) {
#if FELUCCA_PATTERNS
        if (pat_new_no())
            return;                                     /* ("CLONE T1 5?" -> "EMPTY T1 5?") */
#endif
        if (!prj_no())
            op_disarm();                                /* cancel (op_prjflow.c: "SAVE <open>?" asks the LOAD instead) */
        return;
    }
#if FELUCCA_BT_UI
    if (dev_listing()) {                                /* the BLE devices: back to SYSTEM's BLUETOOTH row (op_project.c) */
        dev_close();
        return;
    }
#endif
    if (ui.scr == SCR_STEP && st.latch) {               /* the picked note's cards (SAVE): HOME lets them go, the note kept */
        pk_unlatch();
        return;
    }
    if (st_holding()) {                                 /* a step held, HOME tapped: the step cleared */
        held_clear();
        return;
    }
#if FELUCCA_SD_UI
    if (sdc_home())
        return;                                         /* (PROJECT, a card's list: up a folder, SAVES back: op_sdcard.c) */
#endif
    if (ui.scr == SCR_HOME)
        op_enter(SCR_SCOPE);                            /* at the root: the mixer and the scope, in turn [P] */
    else
        home_in();                                      /* the mixer, on the selection's row, nothing else changed (op_walk.c) */
}

/* ---- transport (as SLOOP's ui_input.c B_PLAY and ui_studio.c rec_toggle) */
static void op_play(void)
{
    if (se_play())
        return;                                         /* (STEP ENTRY: PLAY arms the take, the first note starts it: op_stepentry.c) */
#if FELUCCA_ARRANGER
    if (!song.playing && arrangement_enabled && !arr_valid(&arrangement, arrangement_ready())) {
        ui_message("EMPTY SECTION: REC");
        return;
    }
#endif
    if (!ft_owns_press())                               /* (it closed or dropped a free take: seq.c) */
        transport_req = song.playing ? 2 : 1;
}
static int op_rec(void)                                 /* one record arm, on the selected track; 1: a plain arm /
                                                         * disarm (REC held then clears: rec_held) */
{
    uint32_t sc;
    if (ft_owns_press())
        return 0;
    if (song_rec_scene(&sc)) {                          /* (SONG's scenes: a tap does nothing, no arm; held, the ring clears the scene) */
        rh.scn = (uint8_t)(sc + 1u);
        return 1;
    }
    if (song.playing && arrangement_enabled) {
        ui_message("STOP THE SONG FIRST");
        return 0;
    }
    if (song.rec || rec_wait) {
        song.rec = 0;
        rec_wait = 0;
        ui_message("REC OFF");
        return 1;
    }
    arrangement_enabled = 0;
    if (song.playing)
        rec_begin();                                    /* playing: record now */
    else
        rec_wait = 1;                                   /* stopped: the first note starts it */
    return 1;
}
/* SHIFT2 + REC held while playing (op_combos.c shift2_combo): every note the sequencer enters on the selected track (a picked drum lane: that lane) is erased,
 * undone in one step; let go of either, or stopped: it ends */
/* a delete asked from a held key or button (op_arm_hold): held RH_CLEAR_MS it is done, let go before it is cancelled */
static void arm_ring_tick(void)
{
    if (!ui.arm_ring || ui.arm_scr == ARM_NONE)
        return;
    if (!fm1_in.notes && !fm1_in.buttons)
        op_disarm();                                    /* (let go: no) */
    else if (fm1_ms - ui.arm_ms >= RH_CLEAR_MS)
        op_yes();                                       /* (held to the end: yes) */
}
static void wipe_frame(uint32_t held)
{
    int on = wipe_req && (held & (1u << panel.btn[B_REC])) && (held & (1u << panel.btn[B_OCTUP])) && song.playing;
    static uint8_t was;
    if (!on)
        wipe_req = 0;
    int lane = is_drum(TSEL) && lane_picked();          /* (a drum lane picked: that lane's notes alone, as the REC ring) */
    uint32_t lanes = lane ? 1u << lane_selected() : ~0u;
    if (!on && seq_wipe_ext_get(&lanes)) {              /* the Launchpad's Delete held while playing: the same wipe (its track's lanes) */
        on = 1;
        lane = 0;
    }
    if (seq_wipe(on, lanes) && !was)
        ui_say("WIPING ", lane ? lane_name(lane_selected()) : trk_tag(song.sel));
    if (!on && was)
        ui_message("WIPE DONE (UNDO: SAVE + HOME)");
    was = (uint8_t)on;
}
static void rh_ring_go(void)                            /* the ring starts: on this track, a picked lane's steps only */
{
    rh.ring = 1;
    rh.t1 = fm1_ms;
    rh.trk = song.sel;
    rh.lane = (int8_t)(is_drum(TSEL) && lane_picked() ? (int32_t)lane_selected() : -1);
}
#if FELUCCA_SD_REC
/* the card recorder (storage/sd/sd_rec.c; the user, 2026-10-26: "short plus long click on rec, and then rec is flashing
 * while on"): REC tapped, then pressed again within CR_GAP_MS and held CR_HOLD_MS starts or stops a take of the
 * master on the card. The tap's arm is put back as it was before it; that second press does nothing on its own and
 * never starts the clear ring; let go sooner, it is a plain REC press after all */
#define CR_TAP_MS 300u
#define CR_GAP_MS 400u
#define CR_HOLD_MS 500u
static int sdr_toggle(void);                            /* storage/sd/sd_rec.c */
static const char *sdr_shown(void);
static int sdr_busy(void);
static int sdr_news(void);
static struct {
    uint8_t down, tapped, second;                       /* REC down; tapped (let go quickly); the second press waiting */
    uint8_t prev_rec, prev_wait;                        /* the arm before the tap */
    uint32_t t0, up_t;
} crec;
static int crec_press(void)                             /* REC pressed: 1 = the second press (held: the card take) */
{
    uint32_t t = op_t0[panel.btn[B_REC] % 14u];
    if (crec.tapped && t - crec.up_t < CR_GAP_MS) {
        crec.second = 1;
        crec.tapped = 0;
        crec.t0 = t;
        rh.on = rh.ring = 0;                            /* (no clear ring from this press) */
        return 1;
    }
    crec.down = 1;
    crec.t0 = t;
    crec.prev_rec = song.rec;
    crec.prev_wait = rec_wait;
    return 0;
}
static int crec_frame(uint32_t held)                    /* once a frame, before rec_held: 1 = REC is this gesture's */
{
    int down = (held >> panel.btn[B_REC]) & 1u, n = sdr_news();
    if (n)
        ui_say(n == 1 ? "CARD REC FULL " : "CARD REC FAILED ", sdr_shown());
    if (crec.second) {
        if (down && fm1_ms - crec.t0 >= CR_HOLD_MS) {   /* held: the take on or off, the tap's arm put back */
            int r;
            crec.second = 0;
            song.rec = crec.prev_rec;
            rec_wait = crec.prev_wait;
            r = sdr_toggle();
            ui_say(r > 0 ? "CARD REC " : r == 0 ? "CARD STOP " : "NO SD CARD", r >= 0 ? sdr_shown() : "");
            crec.down = 2;                              /* (until REC is let go: nothing more) */
        } else if (!down) {
            crec.second = 0;                            /* let go sooner: a plain REC press after all */
            rh.prev_rec = song.rec;
            rh.prev_wait = rec_wait;
            (void)op_rec();
        }
        return 1;
    }
    if (!down && crec.down) {
        crec.tapped = crec.down == 1 && fm1_ms - crec.t0 < CR_TAP_MS;
        crec.up_t = fm1_ms;
        crec.down = 0;
    }
    return crec.down == 2;
}
#endif
/* REC held (op_state.c rh): once a frame. Held RH_ARM_MS after a plain press, the press is undone and the ring fills;
 * RH_CLEAR_MS more, the track is cleared (op_clear_track: undoable, "T2 cleared"); let go before: nothing */
static void rec_held(uint32_t held)
{
#if FELUCCA_SD_REC
    if (crec_frame(held))
        return;
#endif
    if (rh.lp) {                                        /* the Launchpad's Record held: its ring, drawn and ended by lu_rec_ring / lu_rec_clear (the core's timing); lost its end, it goes */
        if (fm1_ms - rh.t1 > RH_CLEAR_MS + 1000u) {
            rh.lp = rh.ring = 0;
            ui.force = 1;
        }
        return;
    }
    if (!(held & (1u << panel.btn[B_REC]))) {
        if (rh.on && !rh.ring && !rh.knob && op_btn_span(panel.btn[B_REC], rh.t0) >= RH_ARM_MS) {
            song.rec = rh.prev_rec;                     /* (held past the ring's start, a slow frame between: a hold, the */
            rec_wait = rh.prev_wait;                    /* press undone as the ring would have, let go before its end) */
            ui.msg_t = 0;
        }
        if (rh.ring)
            ui.force = 1;                               /* (let go before the end: the ring goes, nothing done) */
        rh.on = rh.ring = rh.knob = rh.kdone = rh.motion = rh.scn = 0;
        return;
    }
    if (rh.on && !rh.ring && fm1_ms - rh.t0 >= RH_ARM_MS) {
        song.rec = rh.prev_rec;                         /* a hold: the press is undone */
        rec_wait = rh.prev_wait;
        ui.msg_t = 0;
        rh_ring_go();
    }
    if (rh.ring && fm1_ms - rh.t1 >= RH_CLEAR_MS) {
        ui.toast_next = 1;                              /* (what it says: a toast, as a confirmed clear) */
        if (rh.scn) {
            if (ui.scr == SCR_SONG)
                scene_clear_ask((uint32_t)rh.scn - 1u); /* (a SONG scene: asked, YES clears; said EMPTY when it is) */
            rh.scn = 0;
        } else if (rh.motion)
            op_clear_motion(rh.trk, rh.lane);           /* (SHIFT + REC: the motion and locks, the notes stay) */
        else if (rh.lane >= 0)
            op_clear_lane((uint32_t)rh.lane);           /* ("SNARE CLEARED": the lane's steps, locks and motion; the rest stays) */
        else
            op_clear_track(rh.trk);
        ui.toast_next = 0;
        rh.on = rh.ring = 0;                            /* (until REC is up: nothing more) */
    }
}

/* SHIFT + REC (op_combos.c): the ring starts at once (no press to undo: REC recorded nothing) and, closed, clears the
 * track's motion and locks, a picked lane's only (the user, 2026-10-16: every clear of recorded material on REC) */
static void rec_motion_ring(void)
{
    rh.on = 0;
    rh.knob = rh.kdone = 0;
    rh.motion = 1;
    rh.scn = 0;
    rh_ring_go();
}
/* select track i (ALGORITHM, the editor): its sound and pattern from now on */
static void track_select(uint32_t i)
{
    ui.master = 0;                                      /* (a track picked: no longer MASTER) */
    if (i >= NTRK || i == song.sel)
        return;
    song.sel = (uint8_t)i;
    rec_follow(i);                                      /* recording follows the selected track */
    op_disarm();
    sync_reload = 1;
    op_repaint();                                       /* (in place: no clear, no flash) */
}
/* the drum lane l selected (the pick, the mixer's lane rows, STEP's SELECT): SOUND's rows, STEP's header and grid
 * follow. A change previews the sound once on STEP (the clip editor) while the transport is stopped, never while it
 * plays and never elsewhere: the mixer's ALGORITHM walk is silent (the user, 2026-10-10). key: the pick's own key did
 * it (stopped it sounded as a key does; playing it was kept silent: pick_silent) */
static void lane_pick_from(uint32_t l, int key)
{
    uint32_t was = lane_selected();
    lane_select(l);
    ui.lane = 1;                                        /* (a lane selected, not DR itself: PRESETS its sound) */
    if (!key && ui.scr == SCR_STEP && l != was && l != DRUM_ACC && !song.playing && !transport_req)
        audition_lane(l);                               /* (the ACCENT lane has no sound to preview) */                               /* (seq.c: the next block plays it, as SLOOP's pages do) */
}
static void lane_pick(uint32_t l) { lane_pick_from(l, 0); }
/* the pick's modifier held on the drum track: none since 2026-10-16 (the black keys select the lane on every page, the
 * white keys are steps; was SHIFT + a white key) */
static int pick_mod(uint32_t held)
{
    (void)held;
    return 0;
}
/* the pick while playing: its key must not sound over the pattern, so the keys reach the UI only (seq.c LY_STEP:
 * they play nothing) and op_drain drops them as steps; stopped, the key plays: it is the preview */
/* The shifts with the keys (the user, 2026-10-16, the shifts' language: OCT- off, OCT+ pick): SHIFT (OCT-) held alone + a
 * key mutes what the key names, SHIFT2 (OCT+) held alone + a key selects it, on every page. The keys (seq_mute.c
 * smute_key): the black keys the 10 drum lanes, F#5 the ACCENT lane, the first four white keys T1 T2 T3 DR. The key plays
 * nothing, playing or stopped. One mute: the sequencer's (op_mixer.c mx_mute_flip). STEP is the exception: its white keys
 * stay steps (SHIFT / SHIFT2 + a step: its ghost / hard hit, op_step.c), its black keys follow the rule. Not in a layer
 * (its keys are its own), on SONG's PATTERNS row (the patterns' grammar), on NAME, or on PROJECT and SONG (keys_none: their
 * keys have a job of their own) */
static int shift_alone(uint32_t held, uint32_t b, int master)
{
    return (held & 0x3FFFu) == (1u << panel.btn[b]) && !page_owned() && lay_now() == LY_PLAY && !song_on_pat_row() &&
           (!keys_none() || (master && (ui.scr == SCR_FX || mx_on_master() || mx_on_usb())));
}
/* the mute mode works on the master channel too (the user, 2026-10-22: "left shift mute should work when on master channel
 * too"): the mixer's MASTER row (and USB IN), the master FX page */
static int mute_mod(uint32_t held) { return shift_alone(held, B_OCTDN, 1); }
static int sel_mod(uint32_t held) { return shift_alone(held, B_OCTUP, 0); }
static int shift_step_key(uint32_t k)                   /* STEP's white keys: steps, under the shifts too */
{
    return ui.scr == SCR_STEP && step_keys(fm1_in.buttons) && !se_on() && punch_key(k) >= 0 && punch_key(k) < 16;
}
static int32_t ret_in_key(uint32_t k)                   /* the mute mode's return keys: the last three white keys -> A B C (0..2), else -1 */
{
    uint32_t w;
    for (w = 0; w < 3u; w++)
        if (k == white_key(13u + w))
            return (int32_t)w;
    return -1;
}
static int pick_silent(uint32_t held) { return mute_mod(held) || sel_mod(held) || (song.playing && pick_mod(held)); }
/* the mute held (the user, 2026-10-26: "holding mute and press and holding long a key mute the track and unmute on
 * release"): SHIFT + a key flips its mute at once, as a tap; the key held past the hold time flips it back when let go
 * (a muted track is heard while held), SHIFT let go first or not. A bit a key, its press time */
static struct {
    uint32_t keys;                      /* the keys whose mute flipped and are still down */
    uint16_t t0[27];                    /* each one's press (fm1_ms, low 16 bits) */
} hm;
static void hm_flip(uint32_t k)                         /* key k's mute flipped: a track, a lane, a return's input */
{
    if (ret_in_key(k) >= 0) {
        mx_ret_in_toggle((uint32_t)ret_in_key(k));
    } else {
        uint32_t r = mx_row_of_smute(smute_key(k));
        mx_say(r, mx_mute_flip(r) ? " SEQ MUTE" : " SEQ ON");
    }
}
static void hm_down(uint32_t k)
{
    hm_flip(k);
    hm.keys |= 1u << k;
    hm.t0[k] = (uint16_t)fm1_ms;
}
static void hm_frame(void)                              /* each frame: a key let go after a long hold flips back */
{
    uint32_t k, up = hm.keys & ~fm1_in.notes;
    for (k = 0; up; k++, up >>= 1)
        if ((up & 1u) && (uint16_t)((uint16_t)fm1_ms - hm.t0[k]) >= op_hold_ms())
            hm_flip(k);
    hm.keys &= fm1_in.notes;
}
static void shift_keys(uint32_t notes, int mute)
{
    uint32_t id, r;
    for (id = 0; id < 27u; id++) {
        int32_t m;
        if (((notes >> id) & 1u) && fm6_shift_key(id, mute))   /* (SOUND's FM6 rows: the operator, PIT, GLO, the mode; op_fm6draw.c) */
            continue;
        if (mute && ((notes >> id) & 1u) && ret_in_key(id) >= 0 && !shift_step_key(id)) {   /* (the last three white keys: a return's input) */
            hm_down(id);
            continue;
        }
        if (!((notes >> id) & 1u) || shift_step_key(id) || (m = smute_key(id)) < 0)
            continue;
        r = mx_row_of_smute(m);
        if (mute) {
            hm_down(id);
            continue;
        }
        if (m == SMUTE_ACC || m < SMUTE_T0) {           /* a lane: the drum track, that lane */
            uint32_t l = m == SMUTE_ACC ? DRUM_ACC : (uint32_t)m;
            if (is_drum(TSEL) && ui.scr == SCR_STEP) {  /* STEP: the inverse of the key alone, which selects there (the user,
                                                         * 2026-10-17: "on the seq the logic is inverted"): it sounds the
                                                         * lane and selects nothing */
                if (l != DRUM_ACC)
                    audition_lane(l);
                continue;
            }
            track_select(TRK_DRUM);
            lane_pick_from(l, 1);                       /* (elsewhere the key alone plays it: SHIFT2 selects it, silent) */
        } else {
            track_select((uint32_t)(m - SMUTE_T0));
            ui.lane = 0;                                /* (DR itself: its kit) */
        }
        if (ui.scr == SCR_HOME)
            ui.row[SCR_HOME] = (uint8_t)r;              /* (the mixer: its row) */
        op_repaint();
    }
}
/* a drum key played while the keys play selects its lane, DR itself included (the user, 2026-10-12: "when i play a note
 * for the drums on the keyboard it should switch to that instrument in all the relevant pages"), as SHIFT + a key and
 * ALGORITHM do: the mixer's lane row, the drum SOUND / ENV / FX pages, STEP's LANE page, PRESETS by the lane's SOURCE.
 * Not where the keys mean something else (STEP's steps, a layer's tiles, NAME, the FM6 layer: ui_input's other
 * branches), not on MASTER, and not while a value is being turned (a knob in the last 300 ms: the cards stay). On a
 * key down, from the main loop's note edges: nothing in seq.c's key ISR. The lowest key of a chord wins */
/* the patterns screen (LFO layer, SONG's PATTERNS row): K1..K4 = T1 T2 T3 DR, the grid's rows top to bottom (the user, 2026-11-01: "k2 should control t2"; the 2x2 cards are gone) */
static const uint8_t PAT_KNOB_CELL[4] = {0, 1, 2, 3};
#define HIT_KNOB_MS 300u
static void drum_hit_pick(uint32_t notes)
{
    uint32_t k, now = fm1_ticks();
    if (!is_drum(TSEL) || mx_no_track() || ui.scr == SCR_STEP)
        return;                                         /* (STEP: step_played picks the last hit, the keys playing) */
    for (k = 0; k < 4u; k++)
        if (now - ui.enc_t[EN_K1 + k] < HIT_KNOB_MS * 1000u * FM1_TICKS_PER_US)
            return;
    for (k = 0; k < 27u && !(((notes >> k) & 1u) && lane_key(k)); k++)
        ;                                               /* (the lowest white key, or key 1, the ACCENT lane: the other upper keys play and pick nothing) */
    if (k == 27u || (ui.lane && lane_of(k) == lane_selected()))
        return;
    lane_pick_from(lane_of(k), 1);
    if (ui.scr == SCR_HOME)
        ui.row[SCR_HOME] = (uint8_t)(MXR_LANE0 + lane_selected());   /* (the mixer: its lane row) */
    op_repaint();                                       /* (in place: the cards, the badge, the pictures follow) */
}

/* the layers the keyboard knows (seq.c): the performance layers' buttons (op_layers.c lay_bits), REC closes a free take,
 * PLAY drops it; dyn_bit the OCT buttons (the TEMPO nudge, ARP's rolls; no ghost / hard while the keys play, seq.c: the
 * user 2026-10-16, OCT- and OCT+ held are SHIFT and SHIFT2, mute and select; a ghost or hard hit is entered on STEP) */
static void layers_init(void)
{
    ly_bit[LY_PLAY] = 0;
    lay_bits();                                         /* (LY_STEP: no button, STEP locks the layer: ui_input) */
    dyn_bit[0] = (1u << panel.btn[B_OCTDN]);
    dyn_bit[1] = (1u << panel.btn[B_OCTUP]);
    ft_btn_mask = (1u << panel.btn[B_REC]);
    ft_drop_mask = (1u << panel.btn[B_PLAY]);
}

/* ---- the keys' velocity: SHIFT2 (OCT+) held + SELECT, 1..127 a detent each, 100 the default (seq.c key_vel), a toast with the value.
 * Where SHIFT2 + SELECT has no other job: not STEP (the cards for the long time), SONG, GLOBAL, SYSTEM */
static int kvel_wanted(void)
{
    return btn_held(B_OCTUP) && ui.scr != SCR_STEP && ui.scr != SCR_SONG && !glo_cycle() && !song_tbl_on();
}
static void kvel_turn(int32_t s)
{
    char b[8];
    int32_t v = (int32_t)key_vel + s;
    key_vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
    fmt_int(b, key_vel);
    ui.toast_next = 1;
    ui_say("VELOCITY: ", b);
    ui.toast_next = 0;
}

/* ---- the octave: OCT- / OCT+ tapped (let go, nothing else used while they were down), with its toast */
static void oct_set(int32_t o)
{
    char b[8];
    song.octave = (int8_t)o;
    fmt_int(b, o);
    ui.toast_next = 1;
    ui_say("OCTAVE: ", b);
    ui.toast_next = 0;
}
static void oct_tap(uint32_t b)                         /* the keyboard octave, STEP's roll view too (op_stepdraw.c roll_range);
                                                         * the drum track: ghost / hard while held, seq.c */
{
    int32_t o = song.octave + (b == B_OCTDN ? -1 : 1);
    if (prj_bank_tap(b == B_OCTUP))
        return;                                         /* (PROJECT: the bank) */
    if (ui.scr == SCR_SONG && !page_owned()) {
        if (!song_on_pat_row())
            song_page_tap(b == B_OCTUP);                /* (SONG: the parts window by eight) */
        return;                                         /* (the PATTERNS row, the LFO patterns screen: nothing, the keys launch patterns) */
    }
    if (is_drum(TSEL))
        return;
    oct_set(o < -3 ? -3 : o > 3 ? 3 : o);
}

/* ---- the input, every main-loop pass */
static uint32_t op_held;                                /* the buttons down (op_clean: op_combos.c) */
#if FELUCCA_FILLS
static uint8_t oct_pend;                                /* OCT pressed with a step held: its octave waits for the let go (SHIFT2 + SAVE is the lock <-> HOLD switch there) */
#endif
static const uint8_t JUMP_FAM[NB] = {[B_FX] = FAM_FX, [B_SCL] = FAM_SCL, [B_ENV] = FAM_ENV, [B_LFO] = FAM_LFO,
                                     [B_EDIT] = FAM_EDIT, [B_GLO] = FAM_GLO, [B_ARP] = FAM_ARP, [B_SEQ] = 0xFF,
                                     [B_HOME] = 0xFF, [B_SAVE] = 0xFF, [B_PLAY] = 0xFF, [B_REC] = 0xFF,
                                     [B_OCTDN] = 0xFF, [B_OCTUP] = 0xFF};
#define BIT(b) (1u << panel.btn[b])

/* (noinline: inlined into op_drain's merged loop it was there twice, ~450 B more in everything-that-fits) */
static __attribute__((noinline)) void op_press(uint32_t b, uint32_t held)
{
    if (b != B_OCTDN && b != B_OCTUP)
        oct_both = 0;                                   /* (another button: the OCT pair is a SHIFT combo, not the toggle) */
#if FELUCCA_FILLS
    oct_pend = 0;
#endif
    if (b < NB && mx_master_dead(b)) {                  /* the mixer's MASTER: no track button (no SHIFT + it either) */
        op_clean &= ~BIT(b);
        return;
    }
    if (op_combo(b, held))                              /* a locked layer let go, a lock, SAVE / SHIFT + it */
        return;
    if (st_holding() && b < NB && JUMP_FAM[b] != 0xFF) {   /* a step held + a page button: locks */
        if ((b != B_EDIT || is_drum(TSEL)) && b != B_GLO)   /* (EDIT: the drum lane's SOUND pages, its locks) */
            step_lock_page(JUMP_FAM[b]);
        op_clean &= ~BIT(b);
        return;
    }
    switch (b) {
    case B_PLAY:
        if (ft_on) {
            op_play();                                  /* (a free take: PLAY drops it, seq.c; at once) */
            op_clean &= ~BIT(B_PLAY);
        } else {
            tp.pend = 1;                                /* a tap starts / stops when let go; held: TEMPO */
            tp.t0 = op_t0[panel.btn[B_PLAY] % 14u];     /* (its press: the button's own time, ui_input) */
        }
        break;
    case B_REC:
#if FELUCCA_SD_REC
        if (crec_press())
            break;                                      /* (the card take's second press: crec_frame) */
#endif
        rh.prev_rec = song.rec;                         /* (a hold undoes the press: rec_held) */
        rh.prev_wait = rec_wait;
        rh.t0 = op_t0[panel.btn[B_REC] % 14u];
        rh.ring = rh.motion = rh.scn = 0;
        rh.on = (uint8_t)op_rec();
        break;
    case B_OCTDN:
    case B_OCTUP:
        if (st_holding()) {                             /* a step held: its notes an octave (synths), nothing else */
#if FELUCCA_FILLS
            oct_pend = 1;                               /* (when let go with nothing used meanwhile: op_tap) */
#else
            if (!is_drum(TSEL))
                held_octave(b == B_OCTDN ? -1 : 1);
            op_clean &= ~BIT(b);
#endif
        } else if ((held & (BIT(B_OCTDN) | BIT(B_OCTUP))) == (BIT(B_OCTDN) | BIT(B_OCTUP))) {   /* both OCT: the track <-> MASTER toggle when let go */
            oct_both = (uint8_t)(oct_fold_here() || oct_master_ok());
            oct_both_t = op_t0[panel.btn[b] % 14u];
            op_clean &= ~(BIT(B_OCTDN) | BIT(B_OCTUP));
        } else if (lay_is(LY_OPS)) {                    /* ENV held on FM6: the page back / on (op_fm6.c) */
            fm6_lay_page(b == B_OCTDN ? -1 : 1);
            lay.used = 1;
            op_clean &= ~(BIT(B_ENV) | BIT(b));
        } else if (tempo_nudging() || (held & BIT(B_PLAY))) {   /* (the TEMPO page, GLOBAL's TEMPO row: the nudge) */
            tp.pend = 0;
            op_clean &= ~BIT(b);
        } else if (lay_is(LY_FX) && b == B_OCTDN) {
#if FELUCCA_PUNCH_LATCH
            punch.keybit = 0;                           /* FX + OCT-: the latched effect off (punch.c) */
            punch.req = -1;
#endif
            op_clean &= ~BIT(b);
        }                                               /* (a plain press does nothing yet: it is SHIFT / SHIFT2 while held; let go with
                                                         * nothing else used it changes the octave, op_tap) */
        break;
    default:
        break;
    }
}
/* the mixer with nothing asked: SAVE tapped there opens PROJECT, always (the user, 2026-10-12, D6: the mixer has no YES;
 * FX on and MUTE are knobs, the SOUND row is EDIT's first). SHIFT held alone there does nothing (D1: SYSTEM is in GLO's cycle) */
static int mx_quiet(void) { return ui.scr == SCR_HOME && !op_armed(); }
/* SAVE held alone past the hold time, let go with nothing else used (the user, 2026-10-16): on PROJECT, SONG (SAVE tapped
 * runs PROJECT's operation, launches SONG's scene). On SONG it does nothing (the user, 2026-10-23: a store gesture held
 * long must not leave the screen; back is a SAVE tap, or SEQ held); on a SONG scene row the hold is the scene's clear
 * instead (save_clear_tick) */
static void save_hold(void)
{
    if (ui.scr != SCR_SONG)
        song_shortcut(0);
}
static void op_tap(uint32_t b, uint32_t id)
{
    const uint32_t held = op_btn_span(id, op_t0[id % 14u]);   /* (how long it was down, by the button's own times: a slow frame
                                                         * between its press and release no longer makes a tap a hold) */
    const int hold = held >= op_hold_ms();
    if (lay_btn_layer(b) != LY_PLAY && held > LAY_TAP_MS && !(b == B_SAVE && op_armed()))
        return;                                         /* (held: the layer was looked at, no tap) */
#if FELUCCA_PATTERNS
    if (b == B_LFO && lay.lock == LY_PAT)
        return;                                         /* the pattern page locked open: LFO alone does nothing (LFO + key stores, as SAVE) */
#endif
    if (b < NB && rt_tap(b))
        return;                                         /* (a return's EDIT and FX: its pages, op_mixer.c) */
    if (b < NB && mx_master_dead(b))
        return;                                         /* (the mixer's MASTER: a track button does nothing) */
    if (b == B_FX && mx_on_master())
        op_enter(SCR_FX);                               /* (the mixer's MASTER: FX is the master FX) */
    else if (b == B_FX && mx_on_usb())
        (void)mx_ut_fx();                               /* (the mixer's USB row: its inserts, op_mixer.c) */
    else if (b == B_SAVE && !op_armed() && hold) {
        if (bt_key(B_SAVE, 1))
            ;                                           /* (SYSTEM > Bluetooth: forget the remembered device, op_global.c) */
        else if (wf_key(B_SAVE, 1))
            ;                                           /* (SYSTEM > WI-FI: forget the network, op_wifi.c) */
        else if (ui.scr == SCR_PROJECT || ui.scr == SCR_SONG)
            save_hold();                                /* SAVE held alone on PROJECT: SONG; on SONG: PROJECT */
        else
            (void)pk_mute();                            /* STEP, a note picked: muted / not (op_step.c; let go with nothing
                                                         * else used: SAVE then HOME, the undo chord, is no tap) */
    }                                                   /* (held elsewhere: nothing, no YES, as when it was the scenes' layer) */
    else if (b == B_SAVE && bt_key(B_SAVE, 0))
        ;                                               /* (SYSTEM > Bluetooth: disconnect, else connect, op_global.c) */
    else if (b == B_SAVE && wf_key(B_SAVE, 0))
        ;                                               /* (SYSTEM > WI-FI: let go, else join, op_wifi.c) */
    else if (b == B_SAVE)
        mx_quiet() ? op_enter(SCR_PROJECT) : op_yes();     /* the mixer: PROJECT */
    else if (b == B_HOME) {
        if (hold && pk_delete())
            ;                                           /* (held alone on STEP, a note picked: deleted, op_step.c) */
#if FELUCCA_PATTERNS
        else if (lay.lock == LY_PAT && !op_armed()) {
            lay_pat_home();                             /* the pattern page locked open (SHIFT2 + LFO): HOME alone goes HOME, the mixer (HOME
                                                         * + key clears a slot, SAVE + key stores: op_combos.c) */
            home_in();
        }
#endif
        else if (!(mx_quiet() && hold))
            op_no();                                    /* (held alone on the mixer: nothing) */
    } else if (b == B_OCTDN || b == B_OCTUP) {
#if FELUCCA_FILLS
        if (oct_pend) {
            oct_pend = 0;
            if (!hold && st_holding() && !is_drum(TSEL))
                held_octave(b == B_OCTDN ? -1 : 1);
        } else
#endif
        if (!hold)
            oct_tap(b);                                 /* (a tap: let go with nothing used meanwhile; held long, nothing: the user,
                                                         * 2026-10-26, "pressing oct for long should not change octave") */
    }
    else if (b == B_SEQ && ui.scr == SCR_SONG && !hold)
        song_view_cycle();                              /* SEQ tapped on SONG: its views in turn (the user, 2026-10-20) */
    else if (b == B_SEQ && ui.scr != SCR_STEP && hold)
        song_shortcut(0);                               /* SEQ held alone off STEP: SONG (the user, 2026-10-20) */
    else if (b == B_SEQ)
        step_seq_tap(hold);   /* STEP; on it the next page; long: the keys */
    else if (b == B_GLO)
        glo_tap();                                      /* the one open last, then the other, and so on (op_global.c) */
    else if (b == B_FX && ui.scr == SCR_FX)
        op_row_pick(ui.row[SCR_FX] + 1u < SCR->rows() ? ui.row[SCR_FX] + 1u : 0u);   /* the global FX: its next page, round */
    else if (b < NB && JUMP_FAM[b] != 0xFF)
        op_jump(JUMP_FAM[b]);
}

/* PRESETS free to act: no question, no REC ring, not the NAME screen, not MASTER (the mixer's either) */
static int pre_free(void) { return !op_armed() && !rh.ring && !page_owned() && ui.scr != SCR_FX && !ui.master && !mx_on_master(); }
/* ... or under an engine list's make-room question, which PRESETS' own turn answers NO (op_edits.c lst_no) */
static int pre_free_list(void) { return (!op_armed() || lst_q()) && !rh.ring && !page_owned() && ui.scr != SCR_FX && !ui.master && !mx_on_master(); }
#if FELUCCA_FAVORITES
/* FAVORITES (docs/UI-OPTIMIST-DESIGN.md 13 Favorites) are marked and browsed where presets are picked, not on a SOUND row (the user, 2026-10-14: "we have a
 * preset button, that is enough"): SAVE held + PRESETS marks the sound playing a favorite (right: saved into the favorites, 2026-10-16)
 * or unmarks it (left); the FAVORITES filter (SHIFT2 + PRESETS, since 2026-10-31; before, SHIFT2 + SELECT) browses only them;
 * a synth track's, not under a question, the NAME screen, STEP or MASTER */
static int fav_gesture_ok(void)
{
    return !is_drum(TSEL) && pre_free() && ui.scr != SCR_STEP && !sys_scr(ui.scr);
}
#endif
/* PRESETS browses the selected track's presets (the drum track: its kits), one a detent, on every screen but STEP,
 * where it pages the window, and GLOBAL and SYSTEM, where it does nothing (the user, 2026-10-10: "presets knobs act as select everywhere, remove it"). Under a question, the REC ring or the NAME screen
 * the turn is drained and changes nothing. The shifts (the user, 2026-10-31: "Left shift plus preset should go to the next/prev
 * engine. Right shift should cycle thru (filter) types of preset"): SHIFT (OCT-, left) + PRESETS the instruments (DR: its kits;
 * a lane off KIT: its kinds; SHIFT2 had them since 2026-10-16), SHIFT2 (OCT+, right) + PRESETS the list's filter (ALL FACTORY
 * USER FAVORITES INIT; a synth track's; STEP: the window follows the playhead again); SAVE + PRESETS: the favorite. 1: a turn
 * was taken */
static int op_presets_turn(void)
{
    int32_t s = panel_enc(EN_PRESET);
    if (s == 0)
        return 0;
#if FELUCCA_SD_UI
    if (sdc_presets_turn(s))
        return 1;                                       /* (a card's PRESETS: the engine filter) */
#endif
    if (btn_held(B_OCTDN) || btn_held(B_OCTUP))
        op_clean &= ~(BIT(B_OCTDN) | BIT(B_OCTUP));     /* (a shift with PRESETS: no octave, no NO when let go) */
    if (sys_scr(ui.scr)) {                              /* GLOBAL, SYSTEM: PRESETS does nothing (the user, 2026-10-13): a knob k is
                                                         * line k */
    } else if (btn_held(B_OCTDN)) {                     /* SHIFT + PRESETS: the instruments (STEP, a step held: nothing, the turn drained) */
        if (ui.scr != SCR_STEP && pre_free_list() && !st_holding()) {
            if (lane_presets())
                lane_kind_step(s);                      /* (a lane off KIT: its sound's next / previous kind, op_walk.c) */
            else
                op_engine_step(s);                      /* (DR, a lane on KIT: its kits) */
            if (!op_armed())
                lane_presets() ? pre_toast() : pre_toast_engine();   /* (asked "Discard edits?": no toast) */
        }
    } else if (ui.scr == SCR_STEP && btn_held(B_OCTUP)) {   /* STEP: SHIFT2 + PRESETS: the window follows the playhead again
                                                         * (PRESETS alone scrolls the window) */
        st.follow = 1;
#if FELUCCA_FAVORITES
    } else if (btn_held(B_SAVE) && fav_gesture_ok()) {   /* SAVE + PRESETS: the sound playing a favorite (right) or not (left) */
        op_fav_mark(s > 0);
        pre_toast_fav(0);
        op_clean &= ~BIT(B_SAVE);                       /* (SAVE let go: no YES) */
#endif
    } else if (btn_held(B_OCTUP)) {                     /* SHIFT2 + PRESETS: the list's filter, a synth track's (the drum track,
                                                         * a lane: their kits and sounds have none, the turn drained) */
        if (pre_free() && !st_holding() && !is_drum(TSEL)) {
            op_pl_filter_step(s);
            pre_toast_filter();
        }
    } else if (ui.scr == SCR_STEP) {                    /* STEP: the window's pages, every track (the user, 2026-10-11:
                                                         * "in the step sequencer it scroll pages thru the piano roll"),
                                                         * stopping at the ends; a step held: nothing (the held keys are
                                                         * the window's) */
        if (!op_armed() && !rh.ring && !st.held)
            step_scroll(s > 0 ? 1 : -1);
    } else if (pre_free_list()) {   /* (MASTER, the mixer's too: nothing) */
        if (lane_presets())
            lane_sound_step(s);                         /* a lane off KIT: its own sound, the kit and the other lanes stay */
        else {
            pl_whole = 1;                               /* (PRESETS: one big list, every engine's sounds in a row, the user, 2026-10-21) */
            op_preset_step(s);                          /* (DR, a lane on KIT: the kit) */
        }
        if (!op_armed())
            pre_toast();                                /* (asked "Discard edits?": no toast) */
    }
    return 1;
}
/* the parameter of card c (row, knob k): its motion and locks over the whole track (a drum lane's value: that lane's; the
 * recorded notes' lengths and levels stay), one undo level (REC held + the knob: rec_knob). 0: not taken (STEP with a
 * step held: that step's, step held + SHIFT + the knob) */
static int knob_auto_clear(uint32_t row, uint32_t k, const cell_t *c)
{
#if FELUCCA_AUTO
    track_t *t = 0;
    int32_t sid = -1;
    uint32_t i, n;
    (void)row, (void)k;
    if (st_holding())
        return 0;                                       /* (a step held: SHIFT + the knob, that step's only) */
    for (i = 0; i < NTRK && c->vp; i++)
        if (c->vp >= trk[i].p && c->vp < trk[i].p + P_COUNT)
            t = &trk[i], sid = (int32_t)mot_sid((uint32_t)(c->vp - trk[i].p));
#if DLA_ON
    if (c->vp >= dsv && c->vp < dsv + DE_N)             /* (a lane's value: the cards show dsv, op_effval.c's lane) */
        t = TDRUM, sid = (int32_t)AUTO_LANE(effv_lane_l(), (uint32_t)(c->vp - dsv));
#endif
    if (!t) {
        ui_message("NOT AUTOMATABLE");
        return 1;
    }
    if (!auto_count_where(t, sid, -1)) {
        ui_say(c->label ? c->label : "", ": NO LOCKS");
        return 1;
    }
    undo_level(t);
    fm1_irq_off();
    n = auto_clear_where(t, sid, -1);
    fm1_irq_on();
    sync_reload = 1;
    ui_say(c->label ? c->label : "", " CLEARED");
    (void)n;
    return 1;
#else
    (void)row, (void)k, (void)c;
    return 0;
#endif
}

/* REC held + a knob: the parameter of card c, its motion and locks cleared (a drum lane's value: that lane's), once a
 * knob a hold. The first turn undoes REC's press (recording as it was) and stops the
 * ring, so the hold never clears the track (the user, 2026-10-16). 0: not taken (REC up; the cards knob_auto_clear
 * leaves alone) */
static int rec_knob(uint32_t row, uint32_t k, const cell_t *c)
{
#if FELUCCA_AUTO
    if (!btn_held(B_REC))
        return 0;
    if (!rh.knob) {
        if (rh.on && !rh.ring) {                        /* (the ring began: the press was undone already) */
            song.rec = rh.prev_rec;
            rec_wait = rh.prev_wait;
            ui.msg_t = 0;
        }
        if (rh.ring)
            ui.force = 1;                               /* (the ring goes) */
        rh.on = rh.ring = 0;
        rh.knob = 1;
    }
    if ((rh.kdone >> k) & 1u)
        return 1;
    if (!knob_auto_clear(row, k, c))
        return 0;
    rh.kdone |= (uint8_t)(1u << k);
    return 1;
#else
    (void)row, (void)k, (void)c;
    return 0;
#endif
}
static void op_knobs(uint32_t shift)
{
    uint32_t k, row = ui.row[ui.scr], n = SCR->rows(), turned = 0;
    int32_t s;
    cell_t c;
    ui.shift = btn_held(B_LFO);     /* SHIFT = LFO held (the user): the cells' fine path */
    if ((s = lay_knobs()) != 0) {                       /* a layer at work: its knobs (op_layers.c) */
        if (s == 2)
            op_clean &= ~op_held;                       /* (turned: the layer's button is no tap) */
        return;
    }
    if (kvel_wanted() && (s = panel_enc(EN_SELECT)) != 0) {   /* SHIFT2 + SELECT: the keys' velocity (issue #134) */
        kvel_turn(s);
        turned = 1;
    }
#if FELUCCA_PATTERNS
    if (lay_now() == LY_PAT && panel_enc(EN_SELECT) != 0)
        turned = 1;                                     /* (pattern mode: SELECT stays in it, it neither leaves SONG's PATTERNS row nor opens SONG; the user, 2026-10-31) */
#endif
    if (step_knobs())                                   /* STEP, a step held: SELECT, ALGORITHM its own */
        turned = 1;
    if (song_tbl_on()) {                                /* SONG's tables: the cursor, the part, the lane, the value (op_songtbl.c) */
        if (song_tbl_knobs())
            turned = 1;
        if (op_presets_turn())
            turned = 1;
        goto knobs_done;
    }
    if (ui.scr == SCR_HOME) {                           /* the mixer: SELECT its knob sets */
        if ((s = panel_enc(EN_SELECT)) != 0) {
            mx_page(s);
            turned = 1;
        }
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {              /* the cursor: a row a detent, stopping at the ends */
        if (glo_cycle())
            glo_step(s);                                /* (GLOBAL, SYSTEM: their pages of 4 lines, op_global.c) */
        else if (ui.scr == SCR_STEP && !st.held && btn_held(B_OCTUP))
            cards_long = 1, step_cards_show();          /* SHIFT2 + SELECT: the page's cards for the long time until STEP is
                                                         * left, the page kept (the user, 2026-10-23; op_step.c step_cards_show) */
        else if (step_cards_down())
            step_cards_show();                          /* (STEP, the cards down: they come back, the page kept) */
        else
            op_row_pick((uint32_t)step_in(row, s, n));
        turned = 1;
    }
    if ((s = panel_enc(EN_ALGO)) != 0 && !ft_on) {      /* the walk: MASTER T1..DR the lanes, the page's part (op_walk.c;
                                                         * not in a free take) */
        if (ui.scr == SCR_SONG
#if FELUCCA_PATTERNS
            || lay_now() == LY_PAT
#endif
            )
            ;                                           /* (SONG and the patterns screen are global: ALGORITHM does nothing, the user, 2026-10-21; the scenes table's lanes
                                                         * are read in op_songtbl.c) */
        else if (glo_cycle() && lay_now() == LY_PLAY && !page_owned())
            glo_walk(s);                                /* (GLOBAL, SYSTEM: the cursor a line a detent, no track here; a layer over them keeps the walk's rules) */
#if FELUCCA_SD_UI
        else if (ui.scr == SCR_PROJECT && lay_now() == LY_PLAY && algo_has_track()) {   /* (a card's PRESETS, SAMPLES: */
            uint32_t p = walk_pos(0), q = walk_step(p, s, 0);                           /* T1 .. the lanes, no MASTER) */
            if (q >= MXR_T1 && q != p)
                walk_to(q, 0);
        }
#endif
        else
            algo_walk(s, 0);
        turned = 1;
    }
    op_rows_fix();
    row = ui.row[ui.scr];
    if (op_presets_turn())                              /* PRESETS: the selected track's sound, wherever you are */
        turned = 1;
    for (k = 0; k < 4u; k++) {
        uint32_t ck;
        if ((s = panel_enc(EN_K1 + k)) == 0)
            continue;
        turned = 1;
#if FELUCCA_PATTERNS
        if (ui.shift && !lpk.on)
            lpk.fine = 1;                               /* (LFO + a knob before the patterns show: SHIFT, they stay away) */
#endif
        if (step_cards_down() && (!fm1_in.buttons || fm1_in.buttons == (1u << panel.btn[B_OCTDN]))) {
            pk_knob(k, s, fm1_in.buttons != 0u);       /* (STEP: the knobs edit only while the cards are up, SELECT or SEQ
                                                         * brings them, or with a button held: LFO + KNOB 1 LEN by one;
                                                         * else they are the note picker's, SHIFT its finer move: op_step.c) */
            continue;
        }
        step_cards_show();                              /* (STEP: a value edited) */
        ck = song_on_pat_row() ? PAT_KNOB_CELL[k] : k;   /* (the patterns screen: the rows in order, the user 2026-11-01) */
#if OP_TOP
        if (k == 0u && top_page()) {                    /* SYSTEM > TOP: KNOB 1 switches CPU / RAM (op_top.c top_view) */
            top_view();
            continue;
        }
        if (k == 1u && top_page()) {                    /* ... KNOB 2 scrolls its lines (op_top.c top_step) */
            top_step(s);
            continue;
        }
#endif
        SCR->cell(row, ck, &c);
        if (c.kind == CK_NONE)
            continue;
        ui.hot = (uint8_t)ck;                            /* (an action cell: the turn only picks it) */
        gl_pick(row, ck);                                /* (GLOBAL, SYSTEM: its line the cursor) */
        ui.hot_lit = 1;
        HL_NOTE(ck);                                     /* (the help line: what it changes, op_help.c) */
        if (c.kind == CK_RO && ck == 0u && cred_page()) {   /* SYSTEM > CREDITS: KNOB 1 scrolls the end titles (a read-out, no value) */
            cred_turn(s);
            continue;
        }
        if (c.kind == CK_VAL && rec_knob(row, ck, &c))
            continue;                                   /* REC held: its motion and locks cleared, the value stays */
        if (c.kind == CK_VAL)
            SCR->turn(row, ck, shift ? OP_RESET : s, 0);  /* SHIFT held: back to its default */
        if (c.kind == CK_VAL && !shift)
            pop_enum_open(row, ck);                      /* (a list value: the popup list, op_preset.c) */
    }
knobs_done:
    if (turned) {
#if FELUCCA_PATTERNS
        if (lay.held == LY_PAT)
            lay.quiet = 1;                              /* (LFO held + a knob: SHIFT, the screen under, no map) */
#endif
        op_clean &= ~op_held;                           /* (a button held while a knob turned: no tap) */
        oct_both = 0;
        st.pend &= (uint16_t)~st.held;                  /* (STEP: a step key held while a knob turned: no tap either) */
        lay.chord = 0;
        tp.pend = 0;
    }
}
/* the buttons down at time t (fm1_ms) of this pass: down now and pressed by then, or let go this pass after it. A slow frame's
 * key events and presses see the buttons as they were then (SHIFT at the key's time), not as the frame's end finds them */
static __attribute__((noinline)) uint32_t btn_at(uint32_t t, uint32_t held, uint32_t pressed)
{
    uint32_t id, b, m = 0;
    for (id = 0; id < 14u; id++) {
        b = 1u << id;
        if (!((held | pressed | op_held) & b) || ((pressed & b) && (int32_t)(t - op_btn_ms(id, 0)) < 0))
            continue;                                   /* (up all along, or pressed after t) */
        if (!(held & b) && (int32_t)(t - op_btn_ms(id, 1)) >= 0)
            continue;                                   /* (let go by t) */
        m |= b;
    }
    return m;
}
/* this pass's events in the order they came: lk_q (seq.c: STEP's keys and the layers' keys, with their times) merged with the
 * presses (ord: n button ids by their times, op_t0), each seen with the buttons down then (a step tapped, then a page button:
 * no lock; SHIFT pressed after a key: not SHIFT + it). The queue found full: an event may have been dropped (seq.c lk_push drops
 * when full, and only this empties it), the held steps mended from the keys down after them */
static void op_drain(uint32_t held, uint32_t pressed, const uint8_t *ord, uint32_t n)
{
    uint32_t lost = lk_w - lk_r >= LKQ, i = 0;
    lk_ev_ms = fm1_ms;
    while (lk_r != lk_w || i < n) {
        uint32_t e, h;
        if (i < n && (lk_r == lk_w || (int32_t)(lk_t[lk_r % LKQ] - op_t0[ord[i]]) >= 0)) {
            op_press(panel_btn_of(ord[i]), btn_at(op_t0[ord[i]], held, pressed) | (1u << ord[i]));   /* (a press, before
                                                         * the key events at its time or later) */
            i++;
            continue;
        }
        e = lk_q[lk_r % LKQ];
        lk_ev_ms = lk_t[lk_r % LKQ];                    /* (when this key event happened: step_key's tap time) */
        h = btn_at(lk_ev_ms, held, pressed);            /* (the buttons down then) */
        lk_r++;
        if ((e >> 8) == LY_STEP && keys_none() && ((e >> 7) & 1u)) {
            if (ui.scr == SCR_PROJECT && !op_shift(h))
                prj_key(e & 0x7Fu, 1);                  /* (PROJECT: the key picks the slot; no track, no other job) */
            continue;                                   /* (a press; its release goes on: a step held before the page changed) */
        }
        if ((e >> 8) == LY_STEP && ((e >> 7) & 1u) && (pick_mod(h) || mute_mod(h) || sel_mod(h)) &&
            !shift_step_key(e & 0x7Fu))
            continue;                                   /* (a shifted key: no step, ui_input's; its release goes on, as a held step's must;
                                                         * STEP's white keys stay steps) */
        if ((e >> 8) == LY_STEP) {
            lx_step_key(e & 0x7Fu, (e >> 7) & 1u);       /* (LANE FX over STEP: a step key closes it first, op_lanefx.c) */
            step_key(e & 0x7Fu, (e >> 7) & 1u, h);
        }
        else
            lay_key(e >> 8, e & 0x7Fu, (e >> 7) & 1u);
    }
    if (lost)
        step_keys_mend();                               /* (lk_q was full: a lost release must not leave a step held, op_step.c) */
}

/* SAVE held alone on a SONG scene row past the hold time: that scene's clear is asked, the ring fills (the user, 2026-10-21) */
static void save_clear_tick(uint32_t held)
{
    static uint8_t done;
    uint32_t a, sb = 1u << panel.btn[B_SAVE];
    if (!(held & sb)) {
        done = 0;
        return;
    }
    if (done || held != sb || ui.scr != SCR_SONG || op_armed() || page_owned() || song_rows() <= ui.row[SCR_SONG] ||
        song_kind(ui.row[SCR_SONG], &a) != SG_SCENE || fm1_ms - op_t0[panel.btn[B_SAVE] % 14u] < op_hold_ms())
        return;
    done = 1;
    op_clean &= ~BIT(B_SAVE);                           /* (the release is no tap: no PROJECT, no YES) */
    scene_clear_ask(a);
    op_arm_hold();                                      /* (SAVE is held: the ring) */
}
/* HOME held alone on PROJECT (any page, any depth of a card's list) past the hold time: the mixer at once, on the hold, not on the release
 * (the user, 2026-11-04: "in project pages, long home should go to home"). A question is cancelled first, a preset on trial and a sample's
 * preview end with the page (op_sdcard.c sdc_frame). Another button pressed meanwhile took HOME's bit from op_clean (that is a combo, not a
 * long press), so the release is no tap and no second HOME follows */
static void home_hold_tick(uint32_t held)
{
    uint32_t hb = 1u << panel.btn[B_HOME];
    if (ui.scr != SCR_PROJECT || held != hb || !(op_clean & hb) || fm1_ms - op_t0[panel.btn[B_HOME] % 14u] < op_hold_ms())
        return;
    op_clean &= ~hb;                                    /* (the release is no tap: no second HOME) */
    if (op_armed())
        op_disarm();                                    /* (the question cancelled first, as HOME) */
    home_in();
}
#include "../../system/hpjack.h"                      /* the headphone jack (PB5), debounced: hp_poll */
static void ui_input(void)
{
    uint32_t pressed = fm1_input_edges(0), notes = fm1_input_note_edges(), held = fm1_in.buttons, id, taps, keys, n;
    uint8_t ord[14];
    op_pass.gap = fm1_ms - op_pass.ms;                  /* (this pass's edges came since the last: op_btn_ms) */
    op_pass.ms = fm1_ms;
    op_pass.t = fm1_ticks();
    hp_poll();                                          /* the headphone jack: SPK LOWCUT or HPHN BASS (system/hpjack.h) */
#if FELUCCA_BT_UI
    bt_poll();                                          /* SYSTEM > Bluetooth: AUTO at boot, a connect given up (op_bt.c) */
#endif
#if WIFI_UI
    wf_poll();                                          /* SYSTEM > WI-FI: the scan follows the page, a failure said once (op_wifi.c) */
#endif
    enc_hold = 0;                                       /* (panel.c: every knob readable this pass) */
    if (pressed || notes)
        ui_input_ms = fm1_ms;
    if (name_on()) {                                    /* NAME: the keys type, SAVE done, HOME delete / cancel */
        name_frame(pressed, held);
        op_clean = 0;                                   /* (nothing pressed in NAME is a tap after it) */
        op_held = held;
        if (ly_lock != LY_STEP)
            ly_lock = LY_STEP;                          /* (the keys reach the UI and play nothing: seq.c) */
        return;
    }
#if FELUCCA_SD_UI
    sdc_frame();
    if (sdc_pick_on()) {                                /* a sample's sampler: the popup's knobs, YES, HOME (op_sdcard.c) */
        sdc_pick_frame(pressed);
        op_clean = 0;
        op_held = held;
        if (ly_lock != LY_STEP)
            ly_lock = LY_STEP;
        return;
    }
#if FELUCCA_SD_STREAM
    if (sdc_br_on()) {                                  /* the sample browser: its knobs, keys, SAVE, HOME (op_sdbrowse.c) */
        sdc_br_frame(pressed);
        op_clean = 0;
        op_held = held;
        if (ly_lock != LY_STEP)
            ly_lock = LY_STEP;
        return;
    }
#endif
#endif
    if (ml_on()) {                                      /* the load's memory list: the keys pick, SAVE drops, HOME keeps */
        ml_frame(pressed);                              /* (op_memlist.c) */
        op_clean = 0;
        op_held = held;
        if (ly_lock != LY_STEP)
            ly_lock = LY_STEP;
        return;
    }
    op_rows_fix();
    op_frame_up = (op_held | pressed) & ~held;          /* let go this frame: held for this frame's keys (btn_held, op_state.c) */
    if (pressed)
        op_clean &= ~op_held;                           /* a press: what was already down is no tap now */
    op_clean |= pressed;
    for (n = 0, id = 0; id < 14u; id++)                 /* this pass's presses in the order they came (SAVE then HOME: undo), when */
        if ((pressed >> id) & 1u) {                     /* they came (a tap is timed by the button, not by the frame). A known
                                                         * limit: a button tapped twice within one pass is one press (the edges
                                                         * are a bit a button; a frame that long is the slowness to fix) */
            uint32_t t = op_btn_ms(id, 0), i = n++;
            for (; i && (int32_t)(t - op_t0[ord[i - 1u]]) < 0; i--)
                ord[i] = ord[i - 1u];
            ord[i] = (uint8_t)id;
            op_t0[id] = t;
        }
    op_drain(held, pressed, ord, n);                    /* the presses and STEP's and the layers' keys (seq.c lk_q), in order */
    hm_frame();                                         /* SHIFT + a key held long: its mute back on release */
    if (!op_shift(held))
        mx_s2_done = 0;                                 /* (SHIFT + the volume card's knob: one mute toggle a hold) */
    lay_frame(held);                                    /* the layer held, shown (op_layers.c) */
    tempo_frame(held);                                  /* PLAY held: the TEMPO page, the nudge (op_tempo.c) */
    lx_frame(held);                                     /* a drum lane's black key held: LANE FX (op_lanefx.c) */
    sp_frame(held);                                     /* a step held on a drum page: its cards (op_lanefx.c) */
    seq_pick_quiet(is_drum(TSEL) && song.playing && !((song.rec >> TRK_DRUM) & 1u) &&
                   !(held & (1u << panel.btn[B_OCTUP])));   /* (the drum keys only pick the lane while it plays) */
    seq_step_rec_black(step_drum_rec());                /* (STEP, the drum track, REC on: the black keys play and record) */
    save_clear_tick(held);                              /* SAVE held on a scene row: its clear, the ring */
    home_hold_tick(held);                               /* HOME held on PROJECT: the mixer at once */
    arm_ring_tick();                                    /* a delete asked from a held key: the ring */
    wipe_frame(held);                                   /* SHIFT2 + REC: the wipe */
    rec_held(held);                                     /* REC held: the ring, the track cleared */
    keys = lay_now() != LY_PLAY || (held & BIT(B_PLAY)) || song_on_pat_row();   /* (the keys are a layer's) */
    if (notes) {
        lay.chord = 0;
        tp.pend = 0;
        oct_both = 0;
    }
    if (notes && keys && song_pat_ctx())
        song_pat_arm(notes);                            /* (the patterns' keys: a hold clears the pattern) */
    if (notes && keys) {
        lay.used = 1;
        op_clean &= ~(held | op_frame_up);              /* (a button let go in this frame: the key was its chord, no tap) */
    } else if (notes && ui.scr == SCR_SONG && !page_owned()) {   /* SONG: scenes, parts, PATTERNS / MODE (op_song.c): a key loads / launches, SHIFT2 + it selects */
        song_keys(notes);
        op_clean &= ~(held | op_frame_up);
    } else if (notes && (mute_mod(held) || sel_mod(held))) {   /* SHIFT + a key: its mute; SHIFT2 + a key: selected */
        shift_keys(notes, mute_mod(held));
        op_clean &= ~(BIT(B_OCTDN) | BIT(B_OCTUP));     /* (the shift let go: no octave) */
    } else if (notes && keys_none()) {                  /* PROJECT, SONG: the keys have their own job here */
        op_clean &= ~held;
    } else if (notes && ui.scr == SCR_STEP && step_keys(held)) {   /* the keys are steps: what they do came from lk_q */
        if (step_drum_rec())
            step_played(notes);                         /* (REC on: a black key played and recorded, it picks its lane) */
        op_clean &= ~held;
    } else if (notes && ui.scr == SCR_STEP && !op_shift(held)) {   /* SEQ held (the pick) or the keys play */
        step_played(notes);
        op_clean &= ~(held | op_frame_up);
    } else if (notes) {
        op_clean &= ~(held | op_frame_up);
        drum_hit_pick(notes);                           /* the drum track: the key's lane selected (the keys play) */
    }
    op_frame_up = 0;                                    /* (the keys are done: the knobs, SHIFT, the taps and the lights see what is down now) */
    op_knobs(op_shift(held));
    taps = op_clean & ~held & (op_held | pressed);      /* let go with nothing else done meanwhile: a tap */
    op_clean &= held;
    op_released((op_held | pressed) & ~held);           /* the chords, SAVE + REC, PLAY (op_combos.c) */
    if (oct_both && !(held & (BIT(B_OCTDN) | BIT(B_OCTUP)))) {   /* both OCT let go, nothing else used: track <-> MASTER */
        oct_both = 0;
        if (oct_fold_here()) {                          /* (a synth track's STEP: FOLD, a quick tap only; the user, 2026-10-16) */
            uint32_t a = op_btn_span(panel.btn[B_OCTDN], oct_both_t), c = op_btn_span(panel.btn[B_OCTUP], oct_both_t);
            if ((a > c ? a : c) < FOLD_TAP_MS) {        /* (to the last let go: the buttons' own times) */
                roll_fold ^= 1u;
                ui_message(!roll_fold ? "FOLD OFF" : trk[0].p[P_SCALE] ? "FOLD: SCALE" : "FOLD: NOTES");
                ui.force = 1;
            }
        } else if (oct_master_ok()) {
            oct_master_toggle();
        }
    }
    op_held = held;
    for (id = 0; id < 14u; id++)
        if ((taps >> id) & 1u && panel_btn_of(id) != B_PLAY)
            op_tap(panel_btn_of(id), id);
    held = fm1_in.buttons;                              /* the ISR's keys: a layer's, STEP's steps, else they play */
    id = page_owned() ? LY_STEP : lay.lock != LY_PLAY ? lay.lock : pick_silent(held) ? LY_STEP
       : lay.held != LY_PLAY || (held & BIT(B_PLAY)) ? LY_PLAY
       : step_keys(held) || keys_none() || lx_on_step() ? LY_STEP : FIF(FELUCCA_PATTERNS)(song_on_pat_row() ? LY_PAT :) LY_PLAY;
    if (ly_lock != id)
        ly_lock = (uint8_t)id;
}

/* ---- the LEDs (as SLOOP's ui_input.c: the picture built off-line, copied one byte a column) */
static uint8_t led_pos[41];                             /* (col << 3) | row bit, 0xFF = none */
static void led_put(uint8_t *nl, uint32_t id, int on)
{
    uint8_t q = led_pos[id];
    if (q != 0xFF && on)
        nl[q >> 3] |= (uint8_t)(1u << (q & 7u));
}
static void led_btn(uint8_t *nl, uint32_t b, int on) { led_put(nl, panel.btn[b], on); }   /* button b's LED */
static void led_keys(uint8_t *nl, uint32_t m)       /* the 27 keys' LEDs (ids 14..40): key k lit by bit k of m */
{
    uint32_t k;
    for (k = 0; k < 27u; k++)
        led_put(nl, 14u + k, (int)((m >> k) & 1u));
}
/* PLAY's second LED, green: a matrix site with no key (row PA5 = row bit 1, column 8; FM1_KEYMAP -1). Found on a unit by MAKU
 * (okumurari2/maku, GPL-3.0-only, firmware/src/ui_input.c LED_PLAY_GREEN: "found on the hardware at column 8, row PA9 (bit 1)")
 * and drawn by simonjohansson/fm1-emulator (fm1-panel.c); stock V15 lights it too (measured here in the emulator). It is a single
 * green LED; PLAY's own LED is red. The two read as one transport light (the user, 2026-10-19: "green while paused (dimmed),
 * fully green while playing, flashing red, and red while recording, flashing green"):
 *   stopped    green dim, red off
 *   playing    green full, red on each beat
 *   recording  red full, green on each beat (a take: song.rec, or the free take)
 * The count-in pulses the green on each beat of its bar (as MAKU does). REC's own LED shows the take as before. */
#define OP_LAMP_COL 8u
#define OP_LAMP_ROW 1u
static int play_led(void);
static int op_recording(void) { return song.rec != 0u || ft_on; }
static uint32_t lamp_on(void)                           /* the green lamp under PLAY, full */
{
    if (op_recording())
        return (uint32_t)play_led();                    /* (recording: the red is full, the green on each beat) */
#if FELUCCA_REC_MODES
    if (ci_on)                                          /* (the count-in: a pulse on each beat of the bar) */
        return ci_u % BEAT_U < BEAT_U / 4u;
#endif
    return song.playing != 0u && !rec_wait;
}
static uint32_t lamp_dim(void)                          /* ... dim: stopped (the transport waits) */
{
#if FELUCCA_REC_MODES
    if (ci_on)
        return 0;
#endif
    return !song.playing && !op_recording();
}
static int play_led(void)                               /* PLAY flashes on every beat, as heard */
{
    uint32_t p = clk_pos, lat = HALF_FRAMES * 3u / 2u * (uint32_t)song.g[G_BPM];
    if (!song.playing)
        return 0;
    p = p >= lat ? p - lat : p + BEAT_U - lat;
    return p < BEAT_U / 4u;
}
static uint32_t op_screen_btn(void)                     /* the button of what the screen shows */
{
    static const uint8_t FAM_B[FAM_COUNT] = {[FAM_ENV] = B_ENV, [FAM_LFO] = B_LFO, [FAM_FX] = B_FX, [FAM_SCL] = B_SCL,
                                             [FAM_EDIT] = B_EDIT, [FAM_GLO] = B_GLO, [FAM_ARP] = B_ARP,
                                             [FAM_SEQ] = B_SEQ};
    if (ui.scr == SCR_SOUND && snd_fam == SND_FM6)
        return B_ENV;
    if (ui.scr == SCR_SOUND && snd_page(ui.row[SCR_SOUND]))
        return FAM_B[snd_page(ui.row[SCR_SOUND])->fam % FAM_COUNT];
    if (ui.scr == SCR_SOUND && snd_fam == FAM_EDIT)
        return B_EDIT;                                  /* (EDIT's first row: the SOUND row, D7) */
    return ui.scr == SCR_FX ? B_FX : ui.scr == SCR_STEP ? B_SEQ : sys_scr(ui.scr) ? B_GLO : B_HOME;   /* (GLO: full on
                                                         * GLOBAL and SYSTEM, half lit elsewhere: op_btn_avail) */
}
/* the keys on STEP: the window's set steps (the drum track: the selected lane's), the playhead's key blinking, the
 * steps held; toggled to playing (or SEQ held): the keys down and the notes the track sounds (as KEYLIT) */
static uint32_t keys_of(uint32_t m)                     /* the white keys of the steps of a window (a bit per step) */
{
    uint32_t w, k = 0;
    for (w = 0; w < 16u; w++)
        if ((m >> w) & 1u)
            k |= 1u << white_key(w);
    return k;
}
/* the playhead's flashes a step while playing (the user, 2026-10-19: "flashes 2 or 4 times per step", aligned with
 * the bpm): on the track's own grid (seq.c trk_grid: its DIV, the swing), lit for the first half of each */
#define STEP_FLASHES 4u
/* the window's steps lit (a bit per step): those set (step_shown), the playhead's blinking (playing: STEP_FLASHES a
 * step, else the UI's blink); *in: those inside LEN */
static uint32_t step_win(uint32_t blink, uint32_t *in)
{
    const track_t *t = tsel();
    uint32_t m = 0, w, len = trk_len(t), at = t->seq_idx % len;
    if (song.playing) {
        uint32_t into, slen;
        (void)trk_grid(t, &into, &slen);
        blink = slen ? ((into * (2u * STEP_FLASHES) / slen) & 1u) ^ 1u : blink;
    }
    *in = 0;
    for (w = 0; w < 16u; w++) {
        uint32_t idx = st.page * 16u + w;
        if (idx < len)
            *in |= 1u << w, m |= (uint32_t)step_shown(t, idx) << w;
    }
    if (song.playing && at / 16u == st.page)
        m = blink ? m | 1u << (at % 16u) : m & ~(1u << (at % 16u));
    return m;
}
static uint32_t step_leds(uint32_t blink)
{
    const track_t *t = tsel();
    uint32_t m = 0, in;
    if (se_on())
        return se_leds() | fm1_in.notes;               /* (STEP ENTRY: the keys of the cursor step's notes, op_stepentry.c) */
    if (!step_keys(fm1_in.buttons)) {
        m = fm1_in.notes;
        if (is_drum(t))
            m |= 1u << key_of_lane(lane_selected());
        else
            m |= op_keys_sounding(t);
        return m;
    }
    return keys_of(step_win(blink, &in) | st.held);   /* (the playhead's key blinking, the steps held lit) */
}
/* ---- the buttons' half light (the user, 2026-10-11: "the buttons that are available should be half lit, for instance
 * no LFO on a drum lane"): a button that does something now glows dim (fm1_led_dim: the HAL's glow layer, under the
 * full light of the active button), one that does nothing stays dark. "Does something" is what ui_input would do with
 * a tap: the page buttons need rows of their family on the selected track (op_jump), or a layer of their own held
 * (lay_bits: none on MASTER's ERASE / ARP, the steps' locks on a held step); the NAME screen takes only HOME, SAVE
 * and PLAY. LFO is the exception: its held layer (patterns) does not count, so the drum track's LFO is dark. */
static uint32_t op_fam_mask(void)                       /* a bit per family the selected track has SOUND rows of */
{
    uint32_t i, m = 0;
    for (i = 0; i < OP_NPG; i++)                        /* (a lane's LFO too: LFO half lit on a lane, dark on DR) */
        if (sound_page(op_pg(i)))
            m |= 1u << (op_pg(i)->fam % 32u);
    return m;
}
/* OCT- / OCT+ glow like any button, only where a tap or a hold + something does something (the user, 2026-10-14: "oct +/-
 * should be lit up only when they do something"). Both: the octave where the note keys play on a synth track (a tap on
 * release; a held step's notes; both = octave 0 / FOLLOW), STEP on the drum track (ghost / hard held), the TEMPO nudge.
 * OCT- is SHIFT, OCT+ SHIFT2, so both also where the shifts work: the pages with keys (a key's mute, a key selected),
 * SOUND (a knob's default, PRESETS), STEP, the mixer off MASTER, and since 2026-10-30 every page where the keys play the
 * track (keys_none: GLOBAL, SYSTEM, MASTER FX, the mixer's MASTER row, USB IN, SCOPE; on GLOBAL's tempo line a tap is the
 * nudge, op_press); OCT- the BLE devices list (FORGET LAST). Dark: the NAME screen and the other pages that own their keys
 * (page_owned), PROJECT (but its banks), SONG */
#if FELUCCA_BT_UI
static int dev_listing(void);                           /* op_project.c: the BLE devices list is open */
#endif
#if FELUCCA_ED_MIRROR                                   /* (with or without Bluetooth: the USB mirror hashes frames too) */
static void mir_draw_begin(void);                       /* io/editor/ed_mirror.c: the frame the mirror's self-check hashes */
static void mir_draw_end(void);
#endif
static uint32_t op_oct_avail(void)
{
    uint32_t both = 1u << B_OCTDN | 1u << B_OCTUP, m = 0;
    int mixer = ui.scr == SCR_HOME && !mx_on_master();
    if (oct_master_ok() || tempo_nudging())
        m = both;                                       /* (the track <-> MASTER toggle; the TEMPO nudge) */
    if (mixer || ui.scr == SCR_SOUND || ui.scr == SCR_STEP || (!keys_none() && !page_owned()))
        m |= both;                                      /* (SHIFT: a value's default, a key's mute; SHIFT2: a key selected, PRESETS) */
#if FELUCCA_BT_UI
    if (dev_listing())
        m |= 1u << B_OCTDN;
#endif
    m |= prj_bank_avail();                              /* (PROJECT with more than one bank: the bank that way) */
    return m;
}
static int step_yes_any(void)                           /* STEP: would YES do something on this line (as step_yes / page_yes) */
{
    int16_t *vp;
    const param_desc_t *d;
    if (st.held || op_armed() || (!ui.cards_t && pk_ok()))
        return 1;                                       /* (the cards down, a note picked: SAVE its cards) */
    if (FELUCCA_PATTERNS && !pk_ok())
        return 1;                                       /* (no note picked: the pattern stored into its own slot) */
#if FELUCCA_SEQTOOLS || FELUCCA_GENS
    if (stp_tl(ui.row[SCR_STEP]) >= 0)
        return stp_tl(ui.row[SCR_STEP]) == 0 || (stp_tl(ui.row[SCR_STEP]) == 2 && (ui.hot == 0u || (ui.hot == 2u && ng_on())));
                                                        /* (TOOLS: always; GEN OUT: ON, and WRITE while ON) */
#endif
    d = page_desc(&PAGES[stp_pattern()], ui.hot, &vp);
    return d && vp && !PARAM_HIDDEN(d) && (is_go(d) || (is_toggle(d) && d->max != d->min));
}
static uint32_t op_btn_avail(void)                      /* a bit per panel button (B_*) that has a function now */
{
    static const uint8_t PAGE_BTN[] = {B_ENV, B_LFO, B_FX, B_SCL, B_EDIT, B_ARP};
    static const uint8_t PAGE_FAM[] = {FAM_ENV, FAM_LFO, FAM_FX, FAM_SCL, FAM_EDIT, FAM_ARP};
    uint32_t m = 1u << B_HOME | 1u << B_SAVE | 1u << B_PLAY, fam, i, l;
    if (page_owned())
        return m;
    m |= 1u << B_REC | 1u << B_GLO | 1u << B_SEQ | op_oct_avail();
    fam = op_fam_mask();
    for (i = 0; i < sizeof PAGE_BTN; i++) {
        uint32_t b = PAGE_BTN[i];
        int on = (fam >> PAGE_FAM[i]) & 1u;
        if (b == B_ENV && fm6_sel())
            on = 1;                                     /* (an FM6 track: its operators, held: their pages) */
        if (b == B_FX && (ui.scr == SCR_FX || mx_on_usb()))
            on = 1;                                     /* (the global FX: its next page; the mixer's USB row: its inserts) */
        if (st_holding() && (b != B_EDIT || is_drum(TSEL)))
            on = 1;                                     /* (a step held: the page buttons lock their page) */
        l = b == B_LFO ? LY_PLAY : lay_btn_layer(b);
        if (l != LY_PLAY && ly_bit[l])
            on = 1;
        if (on)
            m |= 1u << b;
    }
    if (is_drum(TSEL) && !st_holding())
        m &= ~(1u << B_ARP | 1u << B_SCL);             /* (the drum track and its lanes: no arp, no scale; a held layer alone is no light, 2026-10-15) */
    if (ui.scr == SCR_STEP && !step_yes_any())
        m &= ~(1u << B_SAVE);                           /* (STEP: SAVE lit only where YES acts: a tool card, a toggle or GO, a held step) */
    m &= ~mx_dead_mask();                               /* the mixer's USB row: no track button (FX: its inserts); MASTER (any
                                                         * page): no track button (op_mixer.c) */
    if (master_sel())
        m |= 1u << B_FX;                                /* (MASTER: FX the master FX) */
    return m;
}
static void keys_lit(uint32_t *f, uint32_t *d, uint32_t *h);   /* op_keys.c: the keys' lights */
static void ui_leds(void)
{
    uint8_t nl[FM1_NCOL] = {0}, dl[FM1_NCOL] = {0}, hl[FM1_NCOL] = {0};
    uint32_t c, blink = (fm1_ms / 125u) & 1u, armed = op_armed(), avail = op_btn_avail(), kf, kd, kh;
    static uint8_t ready;
    if (!ready) {
        uint32_t id, p, r;
        for (id = 0; id < 41u; id++) {
            led_pos[id] = 0xFF;
            for (p = 0; p < FM1_NCOL; p++)
                for (r = 1; r < 5u; r++)
                    if (FM1_KEYMAP[r][p] == (int8_t)id)
                        led_pos[id] = (uint8_t)((p << 3) | r);
        }
        ready = 1;
    }
    for (c = 0; c < NB; c++)
        led_btn(dl, c, c != B_PLAY && (avail >> c & 1u));   /* (the half light: under the full light below; PLAY's red never: stopped,
                                                         * its green is dim instead) */
    if (ui.scr == SCR_SONG)                             /* SONG (SEQ held long, SHIFT2 + SEQ): a page of SEQ's, SEQ flashes as a locked layer's
                                                         * button does (the user, 2026-11-02: HOME was lit); the patterns peek (LFO) flashes LFO below */
        led_btn(nl, B_SEQ, FIF(FELUCCA_PATTERNS)(!lpk.on &&) ((fm1_ms / 300u) & 1u));
    else
        led_btn(nl, op_screen_btn(), 1);
    if (lay.shown != LY_PLAY)                           /* the layer shown: its button (locked: blinking) */
        led_btn(nl, LAYER_BTN[lay.shown], lay.lock == LY_PLAY || ((fm1_ms / 300u) & 1u));
#if FELUCCA_PATTERNS
    else if (lpk.on)                                    /* (the patterns layer: SONG's PATTERNS row, LFO lit as for a layer) */
        led_btn(nl, B_LFO, lay.lock == LY_PLAY || ((fm1_ms / 300u) & 1u));
#endif
    led_btn(nl, B_SAVE, armed && blink);                /* YES is asked for */
    led_btn(nl, B_PLAY, op_recording() || play_led());  /* (recording: full; playing: on each beat) */
    led_btn(nl, B_REC, song.rec != 0u || ft_on || (rec_wait && blink)
#if FELUCCA_SD_REC
                       || (sdr_busy() && blink)          /* (the card recording: REC flashes) */
#endif
           );
    if (is_drum(TSEL)) {                                /* the drum track: OCT lit while held on STEP (a ghost / hard hit) */
        led_btn(nl, B_OCTDN, ui.scr == SCR_STEP && btn_held(B_OCTDN));
        led_btn(nl, B_OCTUP, ui.scr == SCR_STEP && btn_held(B_OCTUP));
    } else {
        led_btn(nl, B_OCTDN, song.octave < 0 && ((avail >> B_OCTDN) & 1u));   /* (the octave shown only where it works) */
        led_btn(nl, B_OCTUP, song.octave > 0 && ((avail >> B_OCTUP) & 1u));
    }
    if (lamp_on())
        nl[OP_LAMP_COL] |= (uint8_t)(1u << OP_LAMP_ROW);   /* PLAY's green LED: full */
    else if (lamp_dim())
        dl[OP_LAMP_COL] |= (uint8_t)(1u << OP_LAMP_ROW);   /* ... dim (the HAL's glow layer, as an available button's) */
    keys_lit(&kf, &kd, &kh);                            /* the keys: full, half, dim, dark in every mode (op_keys.c, D10) */
    led_keys(nl, kf);
    led_keys(hl, kh);
    led_keys(dl, kd);
    for (c = 0; c < FM1_NCOL; c++) {                    /* (written on a change only) */
        if (fm1_led[c] != nl[c])
            fm1_led[c] = nl[c];
        if (fm1_led_half[c] != hl[c])
            fm1_led_half[c] = hl[c];
        if (fm1_led_dim[c] != dl[c])
            fm1_led_dim[c] = dl[c];
    }
}

/* ---- the frame (main.c, ~60 a second): what the core says, then the screen */
static void ui_draw(void)
{
    if (ui.msg_t)
        ui.msg_t--;
    if (ui.toast_t)
        ui.toast_t--;
    if (lpm_t | lpm_gap | lpm_has)
        lpm_tick();                                     /* (a Launchpad message: op_state.c) */
    if (ui.cards_t)
        ui.cards_t--;
    HL_TICK();                                          /* (the help line's time after a turn: op_help.c) */
    ed_tick();                                          /* (another sound: unedited; op_edits.c) */
    if (step_held_long())
        step_cards_show();                              /* (a step held, past the hold time: the cards up while it is held;
                                                         * the timer runs once it is let go; a tap: none) */
    op_dsnd_tick();                                     /* the drum lanes (user kits, user samples) */
    if (rec_go) {                                       /* the take started: say so */
        rec_go = 0;
        ui_message("RECORDING");
    }
    if (ft_bars) {                                      /* a free take closed: the loop it made */
        char m[24];
        uint32_t n = ft_bars;
        ft_bars = 0;
        if (n == 0xFFu) {
            ui_message("TAKE DROPPED");
        } else {
            str_cpy(m, n == 1u ? "LOOP 1 BAR " : n == 2u ? "LOOP 2 BARS " : "LOOP 4 BARS ", sizeof m);
            fmt_app(m, song.g[G_BPM]);
            str_app(m, " BPM", sizeof m);
            ui_message(m);
        }
    }
    er_flash = 0;                                       /* (EDIT's erase flash: SLOOP's tiles' only) */
    step_tick();                                        /* STEP's window: FOLLOW, LEN */
    lay_hint();                                         /* a layer opened: "Home locks it", once (op_laydraw.c) */
    mx_tick();                                          /* the mixer: its cursor follows the track, the hits */
    scope_tick();                                       /* the scope's source for the audio ISR */
    song_tick();                                        /* SONG: an edited reference written, the chain saved */
    op_rows_fix();
    snd_mem_tick();                                     /* SOUND's page, remembered per track and family (op_screens.c) */
    ui.page = (uint8_t)op_cursor_page();
#if FELUCCA_MISSING_WARN
    miss_tick();                                        /* a load used what this build lacks: say so (miss.c) */
#endif
    mem_tick();                                         /* memory short for an engine: propose what to drop (above) */
#if FELUCCA_ED_MIRROR
    mir_draw_begin();                                   /* (a frame the mirror's self-check hashes: io/editor/ed_mirror_sum.h) */
#endif
    op_frame_draw();
#if FELUCCA_ED_MIRROR
    mir_draw_end();
#endif
}

/* ---- panel setup: OCT- + OCT+ held at power-on only (no SYSTEM row; as SLOOP's ui_input.c panel_setup) */
#define SETUP_IDLE_MS 30000u                            /* 30 s without input: the old table stays */
static void panel_setup(void)
{
    uint32_t i, used = 0, t0 = fm1_ms;
    const panel_t old = panel;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_text_box(0, 10, 240, &FONT_S, "HARDWARE CALIBRATION", C_WHITE, 1);
    draw_text_box(0, 30, 240, &FONT_S, "TEACH EACH BUTTON AND KNOB", C_GRAY, 1);
    draw_text_box(0, 200, 240, &FONT_S, "NO INPUT 30 S: CANCEL", C_GRAY, 1);   /* (the only way out: SETUP_IDLE_MS) */
    while (fm1_in.buttons) {                            /* wait for the buttons to be let go */
        fm1_wdt_feed();
        if (fm1_ms - t0 > SETUP_IDLE_MS)
            goto timeout;
    }
    fm1_input_edges(0);
    for (i = 0; i < NB; i++) {
        uint32_t p = 0, id;
        draw_text_box(0, 80, 240, &FONT_S, "PRESS", C_GRAY, 1);
        draw_text_box(0, 100, 240, &FONT_L, B_NAME[i], C_WHITE, 1);
        t0 = fm1_ms;
        while (!(p & ~used)) {
            fm1_wdt_feed();
            p |= fm1_input_edges(0);
            if (fm1_ms - t0 > SETUP_IDLE_MS)
                goto timeout;
        }
        for (id = 0; id < 14u; id++)
            if (((p & ~used) >> id) & 1u)
                break;
        panel.btn[i] = (uint8_t)id;
        used |= 1u << id;
    }
    used = 0;
    for (i = 0; i < NE; i++) {
        uint32_t e;
        int32_t st = 0;
        draw_text_box(0, 80, 240, &FONT_S, "TURN RIGHT", C_GRAY, 1);
        draw_text_box(0, 100, 240, &FONT_L, E_NAME[i], C_WHITE, 1);
        for (e = 0; e < 7u; e++)
            fm1_enc_take(e);
        t0 = fm1_ms;
        for (;;) {
            fm1_wdt_feed();
            if (fm1_ms - t0 > SETUP_IDLE_MS)
                goto timeout;
            for (e = 0; e < 7u; e++)
                if (!((used >> e) & 1u) && (st = fm1_enc_take(e)) != 0)
                    break;
            if (e < 7u)
                break;
        }
        panel.enc[i] = (uint8_t)e;
        panel.dir[i] = (int8_t)(st > 0 ? 1 : -1);
        used |= 1u << e;
        fm1_delay_ms(300);
        fm1_enc_take(e);
    }
    panel.magic = PANEL_MAGIC;
    layers_init();
    ui.force = 1;
    return;
timeout:
    panel = old;
    ui.force = 1;
    ui_message("SETUP CANCELLED");
}
