/* SPDX-License-Identifier: GPL-3.0-only */
/* What the work has that is not stored (docs/UI-OPTIMIST-DESIGN.md 2.5 Questions, toasts and what asks; the user, 2026-10-13: "always ask if the
 * sound/preset has edits"; a scene loaded stopped asks "only when the current work differs from what is stored").
 *   a track's sound   edited when its sound differs from what it was when it was loaded or saved: a signature of
 *                     the values a preset sets (model.c param_kept: not the pattern, not the mix) and, on the drum
 *                     track, the lanes' own sounds (dl: offsets, sources, samples; the sends), taken again whenever
 *                     the sound is another one (its engine, preset, user preset; the drum track's kit, user kit:
 *                     ed_tick, every frame, no hash) or the UI loads / saves it (snd_mark). Anything that replaces an
 *                     edited sound asks "Discard T2 edits?" first: PRESETS, SHIFT + PRESETS and the SOUND row's PRESET
 *                     and ENGINE (the same change as SHIFT + PRESETS), a lane's own sound, INIT, a user preset's LOAD. An unedited sound never asks, so
 *                     browsing a preset at a time goes on freely; after YES the new sound is unedited again
 *   the work          changed when the tracks, sounds, lanes and globals differ from when a scene or project was last
 *                     loaded, stored or made NEW (work_mark): a scene or project LOAD asks only then
 * Signatures: FNV-1a in the main loop, on demand (the work's only when a load asks); 4 words of RAM a track. */
enum { EK_NONE, EK_PRESET, EK_ENGINE, EK_LSOUND, EK_LKIND };
static struct {
    uint32_t id[NTRK], sig[NTRK];       /* the sound as loaded / saved: what it is, its signature */
    uint8_t ok;                         /* bit t: id / sig taken for track t */
    uint8_t kind, trk, go;              /* the change asked for (ED_*), its track; go: running it, confirmed */
    int8_t s;                           /* its direction */
    uint8_t work_ok;
    uint32_t work;                      /* the work's signature as last loaded / stored */
} edt;

static uint32_t ed_mix(uint32_t h, const void *p, uint32_t n)   /* FNV-1a over n bytes */
{
    const uint8_t *b = (const uint8_t *)p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}
static uint32_t snd_id(uint32_t i)                      /* which sound track i plays (not how it is edited) */
{
    const track_t *t = &trk[i % NTRK];
    if (is_drum(t))
        return 0x80000000u | (uint32_t)dl.ukit << 16 | (uint16_t)t->p[P_E0];
    return (uint32_t)t->eng_req | (uint32_t)t->preset << 8 | (uint32_t)t->user << 16;
}
static uint32_t snd_sig(uint32_t i)                     /* the sound as it is now */
{
    const track_t *t = &trk[i % NTRK];
    uint32_t h = 2166136261u, k;
    for (k = 0; k < P_COUNT; k++)
        if (!param_kept(k))
            h = ed_mix(h, &t->p[k], sizeof t->p[k]);
    if (is_drum(t)) {
        h = ed_mix(h, dl.ofs, sizeof dl.ofs);
        h = ed_mix(h, dl.src, sizeof dl.src);
        h = ed_mix(h, dl.ref, sizeof dl.ref);
        h = ed_mix(h, dsend, sizeof dsend);
    }
    return h;
}
static void snd_mark(uint32_t i)                        /* track i's sound is as loaded / saved now */
{
    i %= NTRK;
    edt.id[i] = snd_id(i);
    edt.sig[i] = snd_sig(i);
    edt.ok |= (uint8_t)(1u << i);
}
static void snd_mark_all(void)
{
    uint32_t i;
    for (i = 0; i < NTRK; i++)
        snd_mark(i);
}
static int snd_edited(uint32_t i)                       /* track i's sound edited since it was loaded / saved */
{
    i %= NTRK;
    if (!((edt.ok >> i) & 1u) || edt.id[i] != snd_id(i)) {
        snd_mark(i);                                    /* (another sound since: as loaded) */
        return 0;
    }
    return edt.sig[i] != snd_sig(i);
}
static uint32_t work_sig(void)                          /* the tracks, their sounds, the lanes, the globals */
{
    uint32_t h = 2166136261u, i;
    for (i = 0; i < NTRK; i++) {
        h = ed_mix(h, trk[i].p, sizeof trk[i].p);
        h = ed_mix(h, trk[i].step, sizeof trk[i].step);
        h = ed_mix(h, trk[i].dstep, sizeof trk[i].dstep);
        h = ed_mix(h, &trk[i].eng_req, 1);
        h = ed_mix(h, &trk[i].preset, 1);
    }
    h = ed_mix(h, &dl, sizeof dl);
    h = ed_mix(h, dsend, sizeof dsend);
    for (i = 0; i < G_COUNT; i++)
        if (i != G_MIDI && i != G_SLOT)                 /* (the clock followed now, the slot shown: not the work) */
            h = ed_mix(h, &song.g[i], sizeof song.g[i]);
    return h;
}
static void work_mark(void)                             /* the work is as stored now (a load, a store, NEW) */
{
    edt.work = work_sig();
    edt.work_ok = 1;
    snd_mark_all();
}
/* a project load / save asked while playing (the user, 2026-10-21: "just stop the transport and start it again"): the
 * transport stops, the operation runs once it has stopped (a flash write stops the audio), then PLAY again */
static int8_t prj_cur = -1;                             /* the project slot loaded or saved last (-1: none, NEW or power-on): the PROJECT page
                                                         * opens on it, so that a SAVE asks for that slot (the user, 2026-10-21) */
static uint8_t pj_op, pj_slot;                          /* 1 load, 2 save (the slot), 3 the card's project load
                                                         * (sd_mode.c sdm_load_later), 4 a new project in a free slot; 0 none */
#if FELUCCA_SD_UI
static void sdm_load_now(void);                        /* storage/sd/sd_mode.c */
#endif
static void pj_defer(uint32_t op, uint32_t slot)
{
    pj_op = (uint8_t)op;
    pj_slot = (uint8_t)slot;
    transport_req = 2;
}
static void op_project_new(void);                       /* op_screens.c */
#if FELUCCA_PATTERNS
static int project_open(uint32_t p);                    /* storage/sections/sections.c: the projects (docs/PROJECTS-DESIGN.md) */
static int project_save_as(uint32_t t);
static int project_save_all(uint32_t s);
static uint32_t pat_live_count(void);
static int state_save(void);
static int project_clear(uint32_t p);
static int project_slot_used(uint32_t p);
static uint32_t project_cur(void);
#if FELUCCA_PROJ_PC
static void proj_hid_drop(void);
#endif
#endif
/* PROJECT page LOAD of slot s, stopped: FELUCCA_PATTERNS, the project opened and its state into the work (none yet: a
 * blank work in that project); else the section loaded. The slot remembered, the work as loaded */
static void prj_load_go(uint32_t s)
{
#if FELUCCA_PATTERNS
    int rc = project_open(s);                           /* sections.c */
    if (rc < 0) {
        if (rc != -2)                                   /* (-2: refused, said: MEM FULL) */
            ui_message("LOAD ERROR");
        return;
    }
    if (!rc)
        op_project_new();
    ui_message(rc ? "LOADED" : "NEW PROJECT");
#else
    project_load(s);
#endif
    prj_cur = (int8_t)s;
    work_mark();
#if FELUCCA_PROJ_PC
    proj_hid_drop();
#endif
}
#if FELUCCA_PROJ_PC
/* a recall from the computer is the open project (ed_openprj.c), in no slot: SAVE asks for one */
static void prj_recalled(void)
{
    prj_cur = -1;
    work_mark();
    settings_save();                                    /* (which project is open) */
    ui_message("LOADED");
    ui.force = 1;
}
#endif
/* PROJECT page SAVE into slot s, stopped: FELUCCA_PATTERNS, the work as that project's state (another slot than the open
 * one: a save as, the open project's scenes, patterns and song copied there over what it held, and it is the open one
 * from now on); else the section stored. -> 0 saved */
static int prj_save_go(uint32_t s)
{
#if FELUCCA_PATTERNS
    int rc = project_save_all(s);                       /* (everything: the state and every live pattern as saved, issue 142) */
    if (rc != -2)                                       /* (-2: refused, said) */
        ui_message(rc == 1 ? "MEM FULL" : rc ? "SAVE ERROR" : "SAVED");
    if (rc)
        return rc;
#else
    project_save(s);
#endif
    prj_cur = (int8_t)s;
    work_mark();
#if FELUCCA_PROJ_PC
    proj_hid_drop();
#endif
    return 0;
}
/* LOAD of a free slot s, YES to "NEW PROJECT s?" (the user, 2026-11-01): a clean project (as NEW) is the open one in slot s and
 * stored there, so that the slot is no longer free */
static void prj_new_here(uint32_t s)
{
    char m[20], n[8];
#if FELUCCA_PATTERNS
    prj_load_go(s);                                     /* (a free project opens as a blank work in that slot) */
    if (project_cur() != s)
        return;
#else
    op_project_new();
#endif
    if (prj_save_go(s))
        return;
    fmt_int(n, (int32_t)s + 1);
    str_cpy(m, "NEW PROJECT ", sizeof m);
    str_app(m, n, sizeof m);
    ui_message(m);
}
static void pj_tick(void)                               /* once a frame (lay_frame) */
{
    uint32_t op = pj_op;
    if (!op || song.playing || transport_req)
        return;
    pj_op = 0;
    if (op == 1u)
        prj_load_go(pj_slot);
    else if (op == 4u)
        prj_new_here(pj_slot);
#if FELUCCA_SD_UI
    else if (op == 3u)
        sdm_load_now();
#endif
    else
        (void)prj_save_go(pj_slot);
    transport_req = 1;
}
static int work_changed(void) { return edt.work_ok && edt.work != work_sig(); }
/* the open project has edits not saved: the work changed, or a pattern keeps live edits (issue 142: PROJECT SAVE saves them) */
static int prj_unsaved(void)
{
#if FELUCCA_PATTERNS
    if (project_cur() >= 16u || pat_live_count())       /* (a recall from the computer: in no slot) */
        return 1;
#endif
    return work_changed();
}
static void ed_tick(void)                               /* once a frame: another sound is a fresh one (no hash) */
{
    uint32_t i;
    if (!edt.work_ok)
        work_mark();                                    /* (power-on: the work as loaded) */
    for (i = 0; i < NTRK; i++)
        if (edt.id[i] != snd_id(i))
            snd_mark(i);
}

static void op_preset_step(int32_t s);                  /* op_screens.c, op_walk.c: what may replace the sound */
static void op_engine_step(int32_t s);
static void lane_sound_step(int32_t s);
static void lane_kind_step(int32_t s);
/* The engine / sound list's NO (the user, 2026-11-01: "when I go to a slot that needs more RAM and it asks me a question, using
 * the same encoder again means 'no, go to the next item'"). A list step (op_screens.c op_preset_step, op_engine_step) whose change
 * the arena refused notes the list entry it stopped on (lst_note); the make-room question that follows (SHRINK, OFF, DROP:
 * op_input.c mem_tick) is answered NO by the next turn of the encoder that moves that list (PRESETS, SHIFT + PRESETS, EDIT's
 * ENGINE and PRESET knobs: ed_ask): the refusal is let go (nothing taken, nothing dropped, the part never left its sound) and
 * the step goes on from the entry it stopped on, in the turn's direction (lst_take); that entry may be refused and asked again.
 * YES, HOME and every other encoder are as before. lno.on: entry idx of list kind (0 PRESETS' list, 1 the engines') was
 * refused for track trk; lno.go: the question was just answered NO by a turn, the step in hand starts from it */
#if PART_DROPS
static struct { uint8_t on, go, kind, trk; uint16_t idx; } lno;
static int lst_q(void)                                  /* an engine list's make-room question is up for the selected track */
{
    return op_armed() && ui.arm_scr == ARM_OP && (ui.arm_row == OA_FXZ || ui.arm_row == OA_FMOFF || ui.arm_row == OA_DROP) &&
           lno.on && lno.trk == song.sel && part_mem_refused.on && part_mem_refused.part == song.sel;
}
static void lst_note(uint32_t kind, uint32_t idx)       /* the step went to list entry idx: refused (the question follows) or not */
{
    lno.on = (uint8_t)(part_mem_refused.on && part_mem_refused.part == song.sel);
    lno.kind = (uint8_t)kind, lno.trk = (uint8_t)song.sel, lno.idx = (uint16_t)idx;
}
static int lst_take(uint32_t kind, uint32_t *idx)       /* the step in hand starts from the entry a NO left: 1, its index */
{
    int ok = lno.go && lno.on && lno.kind == kind && lno.trk == song.sel;
    *idx = lno.idx;
    lno.go = lno.on = 0;
    return ok;
}
static void fxz_asked_reset(void);                      /* op_fxmem.c */
static void lst_no(void)                                /* the refusal let go: the question gone, no size taken, nothing dropped */
{
    op_disarm();
    part_mem_refused.on = part_mem_refused.asked = part_mem_refused.waiting = 0;
    fxz_asked_reset();                                  /* (the next refusal, a frame away, is offered everything again) */
#if FMEM_ANY
    fmem_offer_reset();
#endif
    lno.go = 1;
}
#else
static int lst_q(void) { return 0; }
static void lst_note(uint32_t kind, uint32_t idx) { (void)kind, (void)idx; }
#endif
/* before a change of kind on the selected track's sound: 1 = asked ("Discard T2 edits?"), the caller does nothing now
 * (YES runs it: ed_run). 0: go on (unedited, or confirmed) */
static int ed_ask(uint32_t kind, int32_t s)
{
    char a[10];
    if (edt.go)
        return 0;
#if PART_DROPS
    lno.go = 0;
    if (lst_q() && (kind == EK_PRESET || kind == EK_ENGINE))
        lst_no();                                       /* (the list's own turn under its make-room question: NO, on) */
#endif
    if (op_armed())
        return 1;                                       /* (a question up: the turn is drained) */
    if (!snd_edited(song.sel))
        return 0;
    edt.kind = (uint8_t)kind;
    edt.trk = song.sel;
    edt.s = (int8_t)(s < 0 ? -1 : 1);
    str_cpy(a, trk_tag(song.sel), sizeof a);
    str_cpy(a + 2, " EDITS", sizeof a - 2u);
    op_arm(ARM_OP, OA_DISCARD, song.sel, "DISCARD", a, 1);   /* ("Discard T2 edits?") */
    return 1;
}
static void ed_done(void) { snd_mark(song.sel); }       /* a change made: the new sound is unedited */
static void ed_run(uint32_t trk_i)                      /* YES on "Discard T2 edits?": the change asked for */
{
    if (trk_i != song.sel)
        return;                                         /* (another track since: nothing) */
    edt.go = 1;
    switch (edt.kind) {
    case EK_PRESET:
        op_preset_step(edt.s);
        break;
    case EK_ENGINE:
        op_engine_step(edt.s);
        break;
    case EK_LSOUND:
        lane_sound_step(edt.s);
        break;
    case EK_LKIND:
        lane_kind_step(edt.s);
        break;
    default:
        break;
    }
    edt.go = 0;
    edt.kind = EK_NONE;
    ed_done();
}
