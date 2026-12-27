/* SPDX-License-Identifier: GPL-3.0-only */
/* The screens as lists of rows (docs/UI-OPTIMIST-DESIGN.md section 4, The screens). A screen gives its
 * rows' count, names and cells, and what a knob, PRESETS and YES do on them; op_input.c and op_draw.c know nothing
 * else of a screen.
 *   HOME (MIX)  the mixer: op_mixer.c (the rows are the tracks, the knobs the selected row's values)
 *   SOUND       the selected track's sound: the SOUND row (preset, engine, INIT, SAVE AS), then its pages
 *   FX          the global effects and the master: the FX and GLO pages
 *   PROJECT     the project slots, snapshots, user presets
 *   SYSTEM      the settings of the FM-1 (SLOOP's HOME-held menu), the calibration, ABOUT */
typedef struct {
    uint32_t (*rows)(void);
    void (*name)(uint32_t r, char *b);                  /* the row's name (b holds 12) */
    void (*cell)(uint32_t r, uint32_t k, cell_t *c);
    void (*turn)(uint32_t r, uint32_t k, int32_t s, int fine);   /* a knob, PRESETS (fine) or OP_RESET */
    int (*yes)(uint32_t r, uint32_t k, uint32_t ok);    /* YES on the row, k the hot cell, ok: confirmed */
} screen_t;
static void op_enter(uint32_t scr);                     /* op_input.c */
static void name_user_free(void);                       /* op_name.c: NAME for the first free user preset slot */
static void pre_toast(void);                            /* op_preset.c: a preset's name and engine, a toast */
static void pre_toast_edit(void);                       /* op_preset.c: the same for EDIT's PRESET card (the engine's own sounds) */
static void pre_toast_engine(void);                     /* op_preset.c: the engine step's popup list of the engines */

static int fxr_decode(const uint8_t *a, uint32_t n, int all);   /* fx/fx_rec.c */
#if FELUCCA_AUTO
static void auto_init(void);                            /* storage/auto_proj.c */
#endif

/* ---- shared actions */
/* a new project: every track empty, the default sounds (as SLOOP's ui_input.c project_new, PROJECT > NEW) */
static void op_project_new(void)
{
    uint32_t i, sess = (undo_sess += 4u) | 3u;          /* (one session: the history undoes NEW at once) */
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        undo_mark(t, sess);
        fm1_irq_off();
        sound_change(t);                                /* (SLOOP 2.6: what sounds fades out with its own sound) */
        track_defaults(t);
        if (i < NPART) {
            set_engine_of(t, trk_def_engine(i));
            trk_def_sound(t, i);
            t->p[P_REV] = 0;                            /* (a new project: no reverb send, the preset's other sends kept) */
        }
        fm1_irq_on();
    }
#if FELUCCA_DRUMS
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;
#elif FELUCCA_MACROS
    memset(mac_pos, 0, sizeof mac_pos);                 /* (the macros' positions: the drum track's values with drums) */
#endif
    for (i = 0; i < G_COUNT; i++)
        if (i != G_SLOT && i != G_DRCH && i != G_VIEW && i != G_SYNC)
            song.g[i] = GP[i].def;
    song.g[G_RSIZE] = RSIZE_NEW;                        /* (the reverb a little larger than its default: fx.c) */
#if FELUCCA_PUNCH_SW
    punch_sw = 0;                                       /* (PUNCH off: its ring not held, fx/punch/punch.c) */
#endif
    fm1_irq_off();                                      /* (blank, as a project with nothing stored loads: the mixing, the sends, the inserts) */
#if FELUCCA_ANALOG2 && FELUCCA_DRUMS
    dlrec_apply(0, DRREV_MOVED);                        /* the drum lanes (levels, pan, tune...) and their sends */
    dl_e0 = TDRUM->p[P_E0];
#endif
#if FELUCCA_DRUMS
    dsend_dry();                                        /* (the lanes: no reverb either) */
#endif
    (void)fxr_decode(0, 0, 1);                          /* the FX slots, the tracks' and the drum sounds' inserts, the returns at unity, the lanes at the
                                                         * centre, no sequencer mute, the voice counts (fx_rec.c: what a load with no record does) */
    (void)dlfo_decode(0, 0);                            /* the drum lanes' LFOs and envelopes at their defaults */
    klfo_decode(0, 0);                                  /* the kit's LFOs too (GRIDS_LFO, lane_play.c) */
    fm1_irq_on();
#if FELUCCA_AUTO
    auto_init();                                        /* the locks and the motion: none (auto_proj.c) */
#endif
    song.solo = 0;
    dlm_solo_clear();                                   /* (the lanes' solo too: drums/drum_mix.c) */
    song.octave = 0;
#if BP_SET_ANY
    bps_defaults();
#endif
    rev_defaults();
    sync_reload = 1;
    ui.force = 1;
}
static void op_clear_track(uint32_t i)                  /* the REC ring and HOME + a pattern key: the track's pattern (undo brings it back) */
{
    track_t *t = &trk[i % NTRK];
    undo_level(t);
    fm1_irq_off();
    track_defaults_steps(t);
    t->nheld = 0;                                       /* and the latched arp chord */
    t->arp_phys = 0;
    fm1_irq_on();
#if FELUCCA_MOTION
    motion_clear(t);                                    /* (its recorded motion: the hold events, the patch back; the mark above keeps the list for undo) */
#endif
    ui_say(trk_tag(i), " CLEARED");
    ui.force = 1;
}
/* the REC ring on a picked drum lane (the user, 2026-10-16): only that lane's hits, and its locks and motion, go; the other lanes, the
 * step's own extras and the pattern stay (undo brings it back) */
static void op_clear_lane(uint32_t l)
{
    track_t *t = &trk[TRK_DRUM];
    uint32_t i;
    undo_level(t);
    fm1_irq_off();
    for (i = 0; i < NSTEP; i++) {
        dstep_clr(&t->dstep[i], l);
#if DLA_ON
        if (l < DRUM_LANES) {
            uint32_t v;
            (void)lane_step_drop(t, i, l);
            for (v = 0; v < DE_N; v++)
                (void)lane_hold_drop(t, i, l, v);
        }
#endif
#if FELUCCA_PLOCK
        if (l == DRUM_ACC)
            lock_drop(t, i, P_DACC);                    /* (the ACCENT hits gone: its amount's locks too) */
#endif
    }
#if FELUCCA_AUTO
    auto_touch(trk_index(t));
#endif
    fm1_irq_on();
    sync_reload = 1;
    ui_say(lane_name(l), " CLEARED");
    ui.force = 1;
}
/* the GO buttons that remain: INIT (op_combos.c) and PROJECT > NEW (op_cells.c page_yes, confirmed) */
static int op_global_go(uint32_t id)
{
    switch (id) {
    case G_INITSND:
        set_engine(TSEL->eng_req);                      /* the engine's defaults and its first preset */
        ed_done();
        ui_message("SOUND INIT");
        ui.force = 1;
        return 1;
    case G_NEWPRJ:
#if FELUCCA_PATTERNS
        if (song.playing || transport_req) {            /* (the open project's scenes, patterns and song go with it: stopped) */
            ui_message("STOP FIRST");
            return 1;
        }
        op_project_new();
        ui_message(project_clear(project_cur()) ? "NOT ALL CLEARED" : "NEW PROJECT");
        prj_cur = project_cur() < 16u ? (int8_t)project_cur() : -1;   /* (the open project, blank now) */
#else
        op_project_new();
        prj_cur = -1;                                   /* (a new project: no slot yet) */
        ui_message("NEW PROJECT");
#endif
        work_mark();                                    /* (the work as made: nothing to ask about) */
        return 1;
    default:
        return 0;
    }
}
/* another sound on the same screen (PRESETS, the SOUND row's KNOB 1): every band drawn again over itself, in place
 * (op_state.c op_repaint), never ui.force's clear to black: that flashed the whole screen on every detent (the user,
 * 2026-10-11: "the screen flashes in mixer when i select drum lane presets"). The rows may change (another engine):
 * they are fixed before the panel draws again */
static void op_rows_fix(void);                          /* op_input.c */
static void op_preset_shown(uint32_t was)               /* was: ui.force before the load (a clear asked already stays) */
{
    ui.force = (uint8_t)was;
    op_rows_fix();
    op_repaint();
}
/* list index n of the preset list (model.c BANK, the user presets) into the selected track */
static void op_preset_load(uint32_t e, uint32_t k)      /* list entry (e, k) of the whole list into the selected track */
{
    uint32_t was = ui.force;
    if (is_drum(TSEL))
        return;
    if (e == NENGINES)
        up_load(k);                                     /* (the stores ask for ui.force: the screen stays, repainted below) */
#if FELUCCA_NB_LIST
    else if (e == NB_LIST) {
        uint32_t es = nb_engine_slot(k >> 8);           /* (a collection of another engine: the track takes that engine first) */
        if (es < NENGINES && es != TSEL->eng_req)
            set_engine(es);
        nb_load(k & 255u);
    }
#endif
    else {
        if (e != TSEL->eng_req)
            set_engine(e);
        apply_preset(k);
    }
    op_preset_shown(was);
}
/* list index n of the preset list as browsed (the track's engine's sounds, or the marked ones) */
static void op_preset_go(uint32_t n)
{
    uint32_t k, e, total;
    (void)preset_pos(&total);
    if (n >= total)
        return;                                         /* (not in the list as browsed) */
    e = preset_at(n, &k);
    op_preset_load(e, k);
}
#if FELUCCA_FAVORITES
/* FAVORITES (docs/UI-OPTIMIST-DESIGN.md 13 Favorites): the selected track's sound is a favorite. The mark is a settings change: written once the
 * audio is quiet and the panel idle (settings_later; project.c sections_flush), never on a detent */
static int op_fav_here(void)
{
    uint32_t e, k;
    return fav_cur(&e, &k) && fav_entry(e, k);
}
static void op_fav_mark(int on)
{
    uint32_t e, k;
    int r;
    if (!fav_cur(&e, &k))
        return;
    r = e == NENGINES ? fav_user_set(k, on) : fav_set(eng_uid(e), preset_name(e, k), on);
    if (r < 0) {
        ui_message("FAVORITES FULL");
    } else if (r) {
        settings_later = 1;
        ui.force = 1;
    }
}
#endif
/* the preset list's filters this build has, in SHIFT2 + PRESETS' order (the user, 2026-10-31: "Factory, user, favorites/init
 * etc."): ALL, FACTORY, USER, FAVORITES (FELUCCA_FAVORITES), INIT */
static const uint8_t PLF_ORDER[] = {PLF_ALL, PLF_FACTORY, PLF_USER,
#if FELUCCA_FAVORITES
                                    PLF_FAV,
#endif
                                    PLF_INIT};
#define PLF_NORDER (sizeof PLF_ORDER / sizeof PLF_ORDER[0])
static uint32_t pl_filt_ms;                             /* fm1_ms when the filter last changed, 0 never: the popup's header lit a moment */
/* SHIFT2 + PRESETS: the next (right) / previous (left) filter, one a turn, round (a cycle, the user's word); the sound playing
 * stays (one not in the filtered list: PRESETS then goes to its first / last). The popup list shows it (op_preset.c) */
static void op_pl_filter_step(int32_t s)
{
    uint32_t i;
    for (i = 0; i < PLF_NORDER - 1u && PLF_ORDER[i] != pl_filt; i++)
        ;
    i = (i + PLF_NORDER + (s > 0 ? 1u : PLF_NORDER - 1u)) % PLF_NORDER;
    pl_filt = PLF_ORDER[i];
    pl_filt_ms = fm1_ms ? fm1_ms : 1u;
}
static void op_preset_step(int32_t s)                   /* the next / previous sound: one a detent */
{
    uint32_t total, cur;
    int32_t t;
    if (ed_ask(EK_PRESET, s))
        return;                                         /* (edited: "Discard T2 edits?" first, op_edits.c) */
    if (is_drum(TSEL)) {
        uint32_t was = ui.force;
        drum_kit_step(s);                               /* (the kits, then the user kits) */
        op_preset_shown(was);
        ed_done();
        return;
    }
    cur = preset_pos(&total);
    t = (int32_t)total;
#if PART_DROPS
    {
        uint32_t from;
        if (lst_take(0u, &from) && from < total)
            cur = from;                                 /* (a make-room question answered NO by this turn: on from the entry it asked for) */
    }
#endif
    if (!total) {
        ;                                               /* (a filter that holds nothing: the sound stays, the popup says so) */
    } else if (cur >= total) {                          /* (a filter, the sound playing not in it: the first / last it holds) */
        uint32_t to = s > 0 ? (uint32_t)((s - 1) % t) : (uint32_t)(t - 1 - (-s - 1) % t);
        op_preset_go(to);
        lst_note(0u, to);
    } else {
        int32_t to = ui_clamp((int32_t)cur + s, 0, t - 1);   /* (a list stops at its ends: no wrap round) */
        if ((uint32_t)to != cur) {
            op_preset_go((uint32_t)to);
            lst_note(0u, (uint32_t)to);
        }
    }
    ed_done();
}
/* SHIFT + PRESETS (the user, 2026-10-31: "Left shift plus preset should go to the next/prev engine"; before, SHIFT2) and
 * EDIT's ENGINE card: the next / previous instrument, its first sound (the user, 2026-10-12: "home held (shift) + preset
 * should navigate instruments, not presets"). The factory and INIT part of the whole list is grouped by engine
 * (bank_resolve), every engine this build has, so a step skips the selected engine's group, stopping at the first and last;
 * the filter does not narrow it (an engine with nothing in the filter is still reached). The drum track: its kits, as
 * PRESETS */
static uint32_t list_eng(uint32_t n)
{
    uint32_t k, e = preset_all_at(n, &k);
#if FELUCCA_NB_LIST
    if (e == NB_LIST)
        return nb_engine_slot(k >> 8);                  /* (FM6's collection, in FM6's group: model.c nb6_span) */
#endif
    return e;
}
static void op_engine_step(int32_t s)
{
    uint32_t total, i, j, e0 = TSEL->eng_req, et, n = preset_fixed_n(), k, e;
    if (ed_ask(EK_ENGINE, s))
        return;
    if (is_drum(TSEL) || n == 0u) {
        op_preset_step(s);
        return;
    }
#if PART_DROPS
    if (lst_take(1u, &i) && i < n) {
        e0 = list_eng(i);                               /* (a make-room question answered NO by this turn: on from the engine it asked for) */
    } else
#endif
    {
        i = preset_all_pos(&total);                     /* (the whole list: browsing keeps to one engine, this step is what leaves it) */
        if (i >= n)                                     /* (a user sound: from its engine's group, or the top) */
            for (i = 0; i < n - 1u && list_eng(i) != e0; i++)
                ;
    }
    for (j = 0; j < n && list_eng(i) == e0; j++) {      /* past the selected engine's group (no wrap: the first and last engines stop) */
        if ((s > 0 && i + 1u >= n) || (s < 0 && i == 0u)) {
            ed_done();
            return;
        }
        i = s > 0 ? i + 1u : i - 1u;
    }
    et = list_eng(i);
    for (j = 0; j < n && i > 0u && list_eng(i - 1u) == et; j++)
        i--;                                            /* (back to that group's first sound) */
    e = preset_all_at(i, &k);
    op_preset_load(e, k);
    lst_note(1u, i);
    ed_done();
}
/* a value of descriptor d at vp: a knob (accelerated), PRESETS (fine), or OP_RESET */
static void val_turn(const param_desc_t *d, int16_t *vp, uint32_t k, int32_t s, int fine)
{
    if (!d || !vp || PARAM_HIDDEN(d) || is_go(d) || d->max == d->min)
        return;
    *vp = (int16_t)(s == OP_RESET ? d->def : param_step(d, *vp, fine ? s : k_accel(k, s, d)));
}
static int val_toggle(const param_desc_t *d, int16_t *vp)   /* YES on an on / off value */
{
    if (!d || !vp || PARAM_HIDDEN(d) || !is_toggle(d) || is_go(d))
        return 0;
    *vp = *vp == d->max ? d->min : d->max;
    return 1;
}

/* ---- SOUND: the SOUND row, then the track's pages */
/* A page button tapped shows only its family's rows (the user, 2026-10-08: "why I see env2 and slicer on the lfo
 * screen?"): LFO the LFO and LFO DEST rows, ENV the envelopes and their DEST rows, FX the track's effects, EDIT the
 * engine's (the drum track: the lane's) rows... (params.c PAGES' fam). EDIT's rows start with the SOUND row (PRESET
 * ENGINE INIT SAVE AS; the drum track KIT LANE: the user, 2026-10-12, D7), as does the whole list (ALGORITHM back from
 * MASTER). snd_fam: the family shown, SND_ALL every row */
#define SND_ALL 0xFFu
static uint8_t snd_fam = SND_ALL;
static uint8_t snd_ix[OP_MAXROWS];
static int snd_row_page(const page_t *pg) { return sound_page(pg) && (snd_fam == SND_ALL || pg->fam == snd_fam); }
/* EDIT's first two rows (the user, 2026-10-18: "the 1st edit page would be the best 4 param for that synth ... There should
 * be a page engine/preset (and kit for drum lanes) ... page -1"): the SOUND row (a synth track: ENGINE PRESET INIT SAVE AS;
 * the drum track: the lane's SRC ACCENT INSTR and the KIT), then MAIN, the four values that matter most: a synth engine's
 * engine_t macro (SLOOP's HOME knobs: CUT RES first where it has a filter; none: no MAIN, FM6), a drum lane's TUNE DECAY
 * CUT LEVEL. EDIT opens on MAIN (snd_mem_row), SELECT back from it is the SOUND row */
static page_t main_pg = {"MAIN", FAM_EDIT, SC_TRACK, GR_NONE, {0xFF, 0xFF, 0xFF, 0xFF}};
/* an EDIT row of the sound's own (the engine's pages, ANALOG's OSC 2 .. FLT B, ACID GEN; a lane's SOUND and SOUND 2): not the
 * track's VOICE pages, not a lane's SOURCE or KIT */
static int edit_own_pg(const page_t *pg)
{
    return pg->fam == FAM_EDIT && sound_page(pg) && pg->id[0] != P_VOICE && pg->id[0] != P_ALLOC && (pg->scope != SC_DSND || pg->id[0] < 8u);
}
/* MAIN only over three pages of the sound's own or more (the user, 2026-11-09: "i dont think we need a main page on the edit
 * button if the engine has just two pages (or one!)"); counted again when the engine or the track's kind changes */
static int main_worth(void)
{
    static uint16_t key = 0xFFFFu;
    static uint8_t worth;
    uint8_t ix[OP_MAXROWS];
    uint16_t k = (uint16_t)(is_drum(TSEL) ? 0x100u + (uint32_t)lane_snd() : TSEL->eng_req);
    if (k != key) {
        key = k;
        worth = (uint8_t)(page_rows(edit_own_pg, ix) > 2u);
    }
    return worth;
}
static const page_t *main_page(void)                    /* the selected track's MAIN (0: none) */
{
    uint32_t k, any = 0;
    if (!main_worth())
        return 0;
#if DL_ANY
    if (is_drum(TSEL)) {
        static const page_t DR_MAIN = {"MAIN", FAM_EDIT, SC_DSND, GR_DSND, {0, 1, 5, 7}};   /* (dsnd_desc.c DSD) */
        return lane_snd() ? &DR_MAIN : 0;               /* (the ACCENT lane has no sound) */
    }
#else
    if (is_drum(TSEL))
        return 0;
#endif
    for (k = 0; k < 4u; k++) {
        uint32_t id = ENGINES[TSEL->eng_req % NENGINES]->macro[k];
        main_pg.id[k] = (uint8_t)(id && id < P_COUNT ? id : 0xFFu);   /* (0: an engine without its four, FM6) */
        any |= main_pg.id[k] != 0xFFu;
    }
    return any ? &main_pg : 0;
}
static int snd_edit_rows(void) { return snd_fam == SND_ALL || snd_fam == FAM_EDIT; }
static uint32_t snd_first(void) { return snd_edit_rows() ? 1u + (main_page() != 0) : 0u; }   /* the SOUND row, MAIN */
#define SND_MAIN_ROW 1u                                 /* (row 0 the SOUND row) */
/* (snd_fam SND_FM6: FM6's operator rows, op_fm6.c, on an FM6 track: ENV tapped) */
static uint32_t snd_rows(void) { return snd_fam == SND_FM6 ? fm6_rows() : snd_first() + page_rows(snd_row_page, snd_ix); }
static const page_t *snd_page(uint32_t r)
{
    if (snd_fam == SND_FM6)
        return 0;
    if (r < snd_first())
        return r == SND_MAIN_ROW ? main_page() : 0;    /* (MAIN: a page as any; the SOUND row: snd_cell's own) */
    return op_pg(snd_ix[(r - snd_first()) % OP_MAXROWS]);
}
/* a picked lane has its own INSERTS and SENDS (op_cells.c LANE_FX_PG): the drum track's of those names are "DR INSERT" and "DR SENDS" */
static const char *dr_title(const page_t *pg)
{
    return is_drum(TSEL) && pg->scope == SC_TRACK ? (pg->graph == GR_INS ? "DR INSERT" : pg->graph == GR_FX ? "DR SENDS" : pg->title) : pg->title;
}
static void snd_name_row(uint32_t r, char *b)
{
    if (snd_fam == SND_FM6)
        fm6_row_name(r, b);
    else
        str_cpy(b, snd_page(r) ? (lane_picked() ? dr_title(snd_page(r)) : snd_page(r)->title) : "SOUND", 12);
}
/* the drum track's pages as the list and the header title them (the audit's #19, #20): the shared names stay what the
 * help line keys on ("SOUND", "SOUND 2", "SENDS"), the titles say what each page holds: the SOUND row (KIT LANE SRC
 * ACCENT) "Lane", then "Body" (TUNE DECAY SNAP CLICK), "Tone" (BEND CUT DRIVE LEVEL), "Sends" (the lane's), "Kit"; FX's
 * send page "Kit sends" (the kit's send levels, every lane's sends scaled by them: "Lane sends" is past the titles' 9
 * letters; the drum bus has no send of its own since 2026-10-18), on a picked lane too (next to its own "Sends"). 0: no
 * alias */
static const char *dr_alias(const page_t *pg)
{
    if (!is_drum(TSEL) || !pg || str_eq(pg->title, "MAIN"))
        return 0;
    if (pg->scope == SC_DSND && pg->fam == FAM_EDIT)
        return pg->id[0] == 0u ? "BODY" : pg->id[0] == 4u ? "TONE" : 0;   /* (SOUND 3, the sends: not shown, op_cells.c sound_page) */
    return pg->scope == SC_TRACK && pg->graph == GR_FX ? "KIT SENDS" : 0;
}
static void snd_title_row(uint32_t r, char *b)          /* row r's name as titled (b holds 12): dr_alias, else the name */
{
    const char *a;
    snd_name_row(r, b);
    if (snd_fam == SND_FM6 || !is_drum(TSEL))
        return;
    a = snd_page(r) ? dr_alias(snd_page(r)) : "LANE";
    if (a)
        str_cpy(b, a, 12);
}
static void snd_family(uint32_t fam)                    /* the rows of family fam only (SND_ALL: every row) */
{
    if (fam == SND_FM6) {
        snd_fam = (uint8_t)(fm6_sel() ? SND_FM6 : SND_ALL);   /* (another engine: every row) */
        return;
    }
    snd_fam = (uint8_t)fam;
    if (fam != SND_ALL && !page_rows(snd_row_page, snd_ix))
        snd_fam = SND_ALL;                              /* (none on this track: every row) */
}
/* SOUND remembers its page (the user, 2026-10-13: "screen should remember its page"): per track, since the pages differ by
 * engine, and per family: the row a family showed last on this track, + 1 (snd_mem_tick, once a frame, while SOUND is up). A
 * page button entering the family reopens it there; a row the track no longer has (another engine) is the nearest, the
 * last. Zero is a family never shown on the track: EDIT opens on MAIN, the others on their first row. RAM only: power-on
 * clears it, no project holds it */
static uint8_t snd_mem[NTRK][8];                        /* (slot 0: a family no button opens) */
static uint32_t snd_slot(uint32_t fam)
{
    static const uint8_t SLOT[FAM_COUNT] = {[FAM_ENV] = 1, [FAM_LFO] = 2, [FAM_FX] = 3, [FAM_SCL] = 4, [FAM_EDIT] = 5, [FAM_ARP] = 6};
    return fam == SND_FM6 ? 7u : SLOT[fam % FAM_COUNT];
}
static void snd_mem_tick(void)
{
    if (ui.scr == SCR_SOUND && snd_fam != SND_ALL && ui.row[SCR_SOUND] < 0xFFu)
        snd_mem[song.sel % NTRK][snd_slot(snd_fam)] = (uint8_t)(ui.row[SCR_SOUND] + 1u);   /* (+ 1: 0 never shown) */
}
static uint32_t snd_mem_row(uint32_t fam)               /* the row of family fam to open on (snd_fam is fam already) */
{
    uint32_t r = snd_mem[song.sel % NTRK][snd_slot(fam)], n = snd_rows();
    if (!r)                                             /* never shown on this track: EDIT on MAIN (2026-10-18), else on its first page
                                                         * past the SOUND row (no MAIN: the engine's first, 2026-11-09), else the first */
        return fam == FAM_EDIT && snd_edit_rows() && n > 1u ? 1u : 0u;
    r--;
    return r < n ? r : n ? n - 1u : 0u;
}
static int snd_init_yes(uint32_t scr, uint32_t r, uint32_t k, uint32_t ok);
/* the synth SOUND row's card k: ENGINE (its colour, a gauge over the engines), PRESET (the sound's name), INIT, SAVE AS */
static void snd_synth_cell(uint32_t k, cell_t *c)
{
    uint32_t e = TSEL->eng_req % NENGINES;
    if (k == 0u) {
        c->label = "ENGINE";
        c->kind = CK_VAL;
        cell_val(c, ENGINES[e]->name);
        c->col = ENG_COL[e];
        cell_gauge(c, 1, 0, NENGINES - 1, (int32_t)eng_rank(e));   /* (the place in the list by name) */
    } else if (k == 1u) {
        c->label = "PRESET";
        c->kind = CK_VAL;
        snd_name(song.sel, c->val);
    } else {
        cell_act(c, "SOUND", k == 2u ? "INIT" : "SAVE AS", 0, k == 2u);
    }
}
static void snd_kit_cell(cell_t *c)                     /* the drum SOUND row's KIT (the track's kit, PRESETS' list) */
{
#if DL_ANY
    c->label = "KIT";
    c->kind = CK_VAL;
    cell_val(c, drum_kit_name());
    c->col = kit_col();
    c->dr = (uint8_t)lane_picked();                     /* (the kit is the track's) */
    cell_gauge(c, 1, 0, (int32_t)drum_kit_total() - 1, (int32_t)drum_kit_pos());
#else
    (void)c;
#endif
}
static void snd_step(int engine, int32_t s)             /* ENGINE: the next / previous engine's first sound; else the next sound or kit */
{
    pl_whole = 0;                                       /* (EDIT's cards: the engine's own sounds; the PRESETS knob browses them all) */
    if (engine)
        op_engine_step(s);
    else
        op_preset_step(s);
    if (!op_armed())
        engine ? pre_toast_engine() : pre_toast_edit();                                    /* (EDIT's SOUND row too: the popup list, as PRESETS shows it; asked "Discard edits?": none) */
}
static void snd_cell(uint32_t r, uint32_t k, cell_t *c)
{
    if (snd_fam == SND_FM6) {
        fm6_cell(r, k, c);
        return;
    }
    if (snd_page(r)) {
        page_cell(snd_page(r), k, c);
        return;
    }
    cell_clear(c);
    if (!is_drum(TSEL)) {                               /* a synth track's SOUND row (2026-10-18, back from 2026-10-14) */
        snd_synth_cell(k, c);
        return;
    }
    if (k == 3u) {                                      /* the KIT (the track's: PRESETS steps it too) */
        snd_kit_cell(c);
        return;
    }
    if (k == 0u) {                                      /* the drum track's lane row: the lane's SRC (the user, 2026-10-13); empty where a build has none */
        if (lane_snd())                                 /* (the ACCENT lane has no sound: no SRC) */
            page_cell(&LANE_SRC_PG, k, c);
    } else if (k == 1u && ACC_UI) {                     /* the ACCENT amount (every lane: the track's own) */
        acc_cell(c);
        c->dr = (uint8_t)(lane_picked() && lane_snd());   /* (the ACCENT lane's own amount: its lane's) */
    } else if (k == 2u && lane_snd()) {                 /* the lane's INSTRUMENT: what it plays, its name (2026-10-16) */
        page_cell(&LANE_SRC_PG, k, c);
    }
}
static void snd_turn(uint32_t r, uint32_t k, int32_t s, int fine)
{
    if (snd_fam == SND_FM6) {
        fm6_turn(r, k, s, fine);
        return;
    }
    if (snd_page(r)) {
        page_turn(snd_page(r), k, s, fine);
        return;
    }
    if (!is_drum(TSEL) || k == 3u) {                    /* a synth's ENGINE PRESET, the drum track's KIT: a step a detent */
        if (s != OP_RESET && (k == 3u || k < 2u))
            snd_step(k == 0u && !is_drum(TSEL), s);    /* (= SHIFT + PRESETS, PRESETS) */
        return;
    }
    if (k == 0u) {                                      /* the lane's SRC (page_turn: no reset to a default) */
        if (lane_snd())
            page_turn(&LANE_SRC_PG, k, s, fine);
    } else if (k == 1u && ACC_UI) {                     /* the ACCENT amount */
        acc_turn(k, s, fine);
    } else if (k == 2u && lane_snd()) {                 /* the lane's INSTRUMENT */
        page_turn(&LANE_SRC_PG, k, s, fine);
    }
}
static int snd_yes(uint32_t r, uint32_t k, uint32_t ok)
{
    if (snd_fam == SND_FM6)
        return fm6_yes(r, k, ok);
    if (snd_page(r))
        return page_yes(SCR_SOUND, r, snd_page(r), k, ok);
#if FELUCCA_SD_UI && FELUCCA_SD_LANES
    if (is_drum(TSEL) && k == 0u && lane_snd())
        return page_yes(SCR_SOUND, r, &LANE_SRC_PG, k, ok);   /* (the lane's SRC on SD: the card's samples, op_sdbrowse.c) */
#endif
    if (is_drum(TSEL) || k < 2u)
        return 0;
    if (k == 2u)                                        /* INIT: the engine's defaults (asks) */
        return snd_init_yes(SCR_SOUND, r, k, ok);
    if (!ok) {                                          /* SAVE AS: the first free user preset slot, NAME first (asks) */
        op_arm(SCR_SOUND, r, k, "SAVE AS", "PRESET", 0);
        return 1;
    }
    name_user_free();
    return 1;
}
/* INIT: the engine's defaults, the edits go; asked always (the user 2026-10-13). Its home is PROJECT > USER (op_prjflow.c) */
static int snd_init_yes(uint32_t scr, uint32_t r, uint32_t k, uint32_t ok)
{
    if (!ok) {
        op_arm(scr, r, k, "INIT", trk_tag(song.sel), 1);
        return 1;
    }
    return op_global_go(G_INITSND);
}

/* ---- MASTER (SCR_FX): the global effects' pages, in the signal's order (the user, 2026-10-14: "we should have inserts,
 * then send returns, then fx slots, then macro"): INSERTS (the master's two insert slots, fx-rework 2026-10-14: its FILT,
 * DUST and DYN are insert types now), INS DYN 1 INS DYN 2 (DYN's settings, while a master slot holds it: the compressor
 * THRS RATIO ATK REL, then GAIN CEIL and the reduction), DUCK (the kick ducking the parts: MASTER's page without its
 * DUST and FILT, now insert amounts), RETURNS RET REV RET DELAY (the return levels, then the effects they return, REV
 * first as A: fx_slots.c FXS_ORDER; REVERB's TYPE is RETURNS' fourth card), SLOTS, MACRO. PAGES keeps SLOOP's
 * order and titles (its UI draws them: ui/sloop/ui_draw.c); the order and names shown are this table's (FX_ORDER, a
 * title each; RETURNS, which PAGES has no page for, is fx_ix's FX_RET). TUNE, whose page (PAGES' GLOBAL) is gone, is
 * GLOBAL's Tempo list's fourth line (op_global.c; it sat on LIMIT's free card until fx-rework) */
static const char *const FX_ALIAS[][2] = {{"DLY", "RET DELAY"}, {"DLY F", "RET DLY F"}, {"REV/CHO", "RET REV"}, {"REVERB", "RET TYPE"},
                                          {"MST INS", "INSERTS"}, {"COMP", "INS DYN 1"}, {"LIMIT", "INS DYN 2"},
                                          {"MASTER", "DUCK"}, {"MST JUNO", "INS JUNO"},
                                          {"MST EQ3", "INS EQ3"}, {"MST EQ3 F", "INS EQ3 F"}, {"MST XDLY", "INS XDLY"}};
static const char *const FX_ORDER[] = {"MST INS", "COMP", "LIMIT", "MST JUNO", "MST EQ3", "MST EQ3 F", "MST XDLY", "MASTER", "RETURNS", "REV/CHO",
                                       "REVERB", "DLY", "DLY F", "SLOTS", "RET AMT", "RET EQ3", "RET EQ3 F", "MACRO"};
static const page_t FX_LIMIT = {"LIMIT", FAM_GLO, SC_GLOBAL, GR_NONE, {G_CGAIN, G_CCEIL, G_CGR, 0xFF}};
/* RETURNS: A B C's return levels (the one order, fx_slots.c fxs_card: fx_ret_sync writes the ids; an empty return:
 * none), REVERB's TYPE the fourth */
static page_t FX_RET = {"RETURNS", FAM_FX, SC_GLOBAL, GR_NONE, {G_RRET, G_DRET, G_CRET, 0xFF}};
static void fx_ret_sync(void)
{
    uint32_t k, t;
    for (k = 0; k < 3u; k++)
        FX_RET.id[k] = (uint8_t)((t = fxs_card(k)) != FXT_NONE ? G_CRET + FXS_LN(t) : 0xFFu);
}
#define FX_RET_IX 0xFEu                                 /* fx_ix's entry for FX_RET (past PAGES) */
static uint8_t fx_ix[OP_MAXROWS];
static const page_t *fx_pg_of(uint32_t ix)
{
    const page_t *pg = ix == FX_RET_IX ? &FX_RET : &PAGES[ix];
    return pg->scope == SC_GLOBAL && pg->id[0] == G_CGAIN ? &FX_LIMIT : pg;
}
static const page_t *fx_pg(uint32_t r) { return fx_pg_of(fx_ix[r % OP_MAXROWS]); }
static uint32_t fx_rank(uint32_t ix)
{
    const char *t = (ix == FX_RET_IX ? &FX_RET : &PAGES[ix])->title;
    uint32_t i;
    for (i = 0; i < sizeof FX_ORDER / sizeof FX_ORDER[0]; i++)
        if (str_eq(t, FX_ORDER[i]))
            break;
    return i;
}
/* REVERB's TYPE (REV_MULTI: the reverb's algorithm, its page's one card) is RETURNS' fourth card (the audit's #21: no page of
 * one card; the reverb's return beside the reverb's kind), never a row of its own */
static int fx_type_pg(const page_t *pg)
{
#if REV_MULTI
    return pg->scope == SC_BPSET && pg->id[0] == BPS_RTYPE;
#else
    (void)pg;
    return 0;
#endif
}
static const page_t *fx_type_page(void)
{
    uint32_t i;
    for (i = 0; i < NPAGES; i++)
        if (fx_type_pg(&PAGES[i]))
            return &PAGES[i];
    return 0;
}
static uint32_t rt_nrows(void);                          /* a return's own pages (ui.fxo: op_mixer.c) */
static void rt_name(uint32_t k, char *b);
static void rt_cell(uint32_t k, uint32_t c, cell_t *x);
static void rt_turn(uint32_t k, uint32_t c, int32_t s, int fine);
static int rt_yes(uint32_t k, uint32_t c, uint32_t ok);
/* the returns' pages (2026-10-30: "the return track stuff move out of the master track"): a return's own since, never MASTER's */
static int fx_ret_page(uint32_t ix)
{
    static const char *const T[] = {"REV/CHO", "REVERB", "DLY", "DLY F", "SLOTS", "RET AMT", "RET EQ3", "RET EQ3 F"};
    uint32_t i;
    if (ix == FX_RET_IX)
        return 1;
    for (i = 0; i < sizeof T / sizeof T[0]; i++)
        if (str_eq(PAGES[ix].title, T[i]))
            return 1;
    return 0;
}
static uint32_t fxs_rows(void)
{
    if (ui.fxo)
        return rt_nrows();
    uint32_t n = page_rows(fx_page, fx_ix), i, j;
    for (i = j = 0; i < n; i++)                         /* (REVERB's TYPE: on RETURNS) */
        if (!fx_type_pg(fx_pg_of(fx_ix[i])))
            fx_ix[j++] = fx_ix[i];
    n = j;
    for (i = j = 0; i < n; i++)                         /* (the returns' pages: theirs, not MASTER's) */
        if (!fx_ret_page(fx_ix[i]))
            fx_ix[j++] = fx_ix[i];
    n = j;
    for (i = 1; i < n; i++) {                           /* PAGES' order to this one's (stable insertion sort) */
        uint8_t v = fx_ix[i];
        for (j = i; j && fx_rank(fx_ix[j - 1u]) > fx_rank(v); j--)
            fx_ix[j] = fx_ix[j - 1u];
        fx_ix[j] = v;
    }
    return n;
}
static void fxs_name(uint32_t r, char *b)
{
    if (ui.fxo) {
        rt_name(r, b);
        return;
    }
    const char *t = fx_pg(r)->title;
    uint32_t i;
    for (i = 0; i < sizeof FX_ALIAS / sizeof FX_ALIAS[0]; i++)
        if (str_eq(t, FX_ALIAS[i][0])) {
            t = FX_ALIAS[i][1];
            break;
        }
    str_cpy(b, t, 12);
}
/* row r's card k as its knob: the page and its cell (*j), 0 none. The values this build has come first, in their order, a
 * value it lacks (INS TONE's DUST without FX_DUST) leaves its frame at the end (the audit's #22: no empty card at the head
 * of a page); RETURNS: the returns of the sends a slot holds (as the mixer's), then REVERB's TYPE where it is built and shown */
static const page_t *fxs_at(uint32_t r, uint32_t k, uint32_t *j)
{
    const page_t *pg = fx_pg(r), *ty = pg == &FX_RET ? fx_type_page() : 0;
    uint32_t n = 0;
    if (pg == &FX_RET)
        fx_ret_sync();
    for (*j = 0; *j < 4u; (*j)++) {
        uint32_t id = page_id(pg, *j);
        if (pg == &FX_RET && *j == 3u && ty && page_shown(ty)) {
            if (n == (k & 3u)) {
                *j = 0;
                return ty;
            }
            break;
        }
        if ((pg == &FX_RET && *j < 3u && id == 0xFFu) ||   /* (an empty return: no card) */
            (id != 0xFFu && pg->scope == SC_GLOBAL && (!cell_built(pg, id) || id == G_DUST || id == G_FILT)))   /* (DUST
                                                        * FILT: INSERTS' amounts) */
            continue;
        if (n++ == (k & 3u))
            return pg;
    }
    return 0;
}
static void fxs_cell(uint32_t r, uint32_t k, cell_t *c)
{
    if (ui.fxo) {
        rt_cell(r, k, c);
        return;
    }
    uint32_t j;
    const page_t *pg = fxs_at(r, k, &j);
    cell_clear(c);
    if (!pg)
        return;
    page_cell(pg, j, c);
    if (pg == &FX_RET && j < 3u && fxs_card(j) != FXT_NONE)
        c->label = fxs_ret_label(FXS_LN(fxs_card(j)));  /* (a return's other type by its name) */
}
static void fxs_turn(uint32_t r, uint32_t k, int32_t s, int fine)
{
    if (ui.fxo) {
        rt_turn(r, k, s, fine);
        return;
    }
    uint32_t j;
    const page_t *pg = fxs_at(r, k, &j);
    if (pg)
        page_turn(pg, j, s, fine);
}
static int fxs_yes(uint32_t r, uint32_t k, uint32_t ok)
{
    if (ui.fxo)
        return rt_yes(r, k, ok);
    uint32_t j;
    const page_t *pg = fxs_at(r, k, &j);
    return pg && page_yes(SCR_FX, r, pg, j, ok);
}
