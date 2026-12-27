/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 w0ts */
/* The project as it is now, kept and put back by a computer (FELUCCA_PROJ_PC, the builder's PROJECT_PC; the user, 2026-12-27:
 * "The snapshot should just do like on dn2"): one more file of fm1-base's companion services, OPENPRJ. Reading it is the
 * snapshot, writing it the recall. No project slot is touched by either: a recall is the open project from then on, in none
 * of them (sec_log.c PROJ_HID); PROJECT > SAVE puts it into one. Included by ed_comp.c.
 *   the stream   records as PJ01..'s (u8 id, u16 length, the bytes):
 *                0xFE  a u8 version (1), then a u16 for each record that follows (0xFF apart): its bytes in the log
 *                the work now: 19 (its steps in it), 22 / PSTATE, 139, 140, 141 (ed_openprj's OPJ_G), the song, the BARS
 *                the open project's saved records (its scenes, its patterns), in id order
 *                0xFF  one byte: from here on, the live patterns (edits not saved), as PL01..'s
 *   read         playing too; nothing is written. A length of 0: not now (a record waits for flash, a restore runs, the song
 *                plays): asked again later. The work may change between two chunks: the client takes SUM first and compares
 *   write        BEGIN stops the transport (the DATA answers "busy" until it has stopped); the open project's edits are kept
 *                as its live patterns; the room is checked with 0xFE before anything goes: MEM FULL leaves all as it was. The
 *                records then go into the hidden project, and the commit opens it. Cut before the commit: a project of a slot
 *                is still the open one, whole; a recall that was open has lost its records (the client sends it again) */
#define ED_CP_OPJ (BK_N + 2u)
#define OPJ_HEAD 0xFEu
#define OPJ_LIVE 0xFFu
#define OPJ_VER 1u
enum { OPJ_NG = 7 };                                  /* the work's records */
/* the extras' ids (stepx_log.c, built with the automation store only): without it a record another build left in the log
 * is not in the stream (nothing here would load it: bk_pj_put) */
enum { OPJ_SX_AUTO = 104, OPJ_SX_STATE = 139 };
#if FELUCCA_AUTO
_Static_assert(OPJ_SX_AUTO == SX_ID_AUTO && OPJ_SX_STATE == SX_ID_STATE, "the extras' log ids");
#endif
static const uint8_t OPJ_G[OPJ_NG] = {SEC_ID_STATE, SEC_ID_PSTATE, OPJ_SX_STATE, FXR_ID_STATE, DLR_ID_STATE, SEC_ID_SONG, SEC_ID_SBARS};
static uint16_t opj_gl[OPJ_NG];                       /* their lengths, as encoded last (opj_len) */

/* the log's records that go as they are: id's bytes in the stream, 0 none; live: its live pattern */
static uint32_t opj_rec(uint32_t id, int live)
{
    uint32_t i;
    if (live)
        return SLG_LV_ID(id) && slg_live_ok(id) && slg.alen[SLG_LVX(id)] > 4u ? slg.alen[SLG_LVX(id)] - 4u : 0u;
    if (SLG_DEV(id) || id == OPJ_SX_AUTO || id == FXR_ID_AUTO || id == DLR_ID_AUTO || !slg_has(id))
        return 0;
    for (i = 0; i < OPJ_NG; i++)
        if (OPJ_G[i] == id)
            return 0;
    return slg.alen[id];
}
/* the chunk being filled: bytes off..off + n of the stream */
typedef struct { uint8_t *b; uint32_t off, n, pos; } opj_t;
static void opj_bytes(opj_t *o, const uint8_t *s, uint32_t n)
{
    uint32_t a = o->off > o->pos ? o->off - o->pos : 0u, e = o->off + o->n > o->pos ? o->off + o->n - o->pos : 0u;
    if (e > n)
        e = n;
    if (a < e)
        memcpy(o->b + (o->pos + a - o->off), s + a, e - a);
    o->pos += n;
}
static void opj_head(opj_t *o, uint32_t id, uint32_t n)
{
    uint8_t h[3] = {(uint8_t)id, (uint8_t)n, (uint8_t)(n >> 8)};
    opj_bytes(o, h, 3);
}
/* the work's records encoded: their lengths kept, and (o) their bytes into the chunk */
static void opj_work(opj_t *o)
{
    uint32_t i, n, key = 0;
    for (i = 0; i < OPJ_NG; i++) {
        const uint8_t *b = sec_rbuf;
        switch (i) {
        case 0:
            n = sec_capture();
            key = proj_hash(sec_rbuf, n);
            break;
        case 1:
            b = pat_cur, n = NTRK;
            break;
        case 2: {
#if FELUCCA_AUTO
            const auto_store_t *m = auto_of(&proj_tmp.cur);
            b = sx_rbuf, n = m ? sx_rec(key, m) : 0u;
#else
            n = 0;
#endif
            break;
        }
        case 3:
            b = fxr_rbuf, n = fxr_rec(key, &proj_tmp.cur, fxr_rbuf);
            break;
        case 4:
            b = dlr_rbuf, n = dlr_rec(key, &proj_tmp.cur, dlr_rbuf);
            break;
#if FELUCCA_ARRANGER
        case 5:
            n = arrangement.count ? sec_song_bytes(&arrangement, sec_rbuf) : 0u;
            break;
        case 6: {
            uint32_t k, any = 0;
            for (k = 0; k < 16u; k++)
                any |= scene_bars[k];
            b = scene_bars, n = any ? 16u : 0u;
            break;
        }
#endif
        default:
            n = 0;
        }
        if (!o)
            opj_gl[i] = (uint16_t)n;
        else if (n)
            opj_head(o, OPJ_G[i], n), opj_bytes(o, b, n);
    }
}
/* bytes off..off + n of the stream -> b; its length (the work's records as opj_len encoded them last) */
static uint32_t opj_walk(uint32_t off, uint8_t *b, uint32_t n)
{
    opj_t o = {b, off, n, 0};
    uint32_t i, id, len, live, cnt = 0, g = 0;
    uint8_t z[2] = {OPJ_VER, 0};
    for (i = 0; i < OPJ_NG; i++)
        cnt += opj_gl[i] != 0u, g += opj_gl[i] ? 3u + opj_gl[i] : 0u;
    for (id = 0; id < SLG_IDS; id++)
        cnt += (opj_rec(id, 0) != 0u) + (opj_rec(id, 1) != 0u);
    opj_head(&o, OPJ_HEAD, 1u + 2u * cnt);
    opj_bytes(&o, z, 1);
    for (i = 0; i < OPJ_NG; i++)
        if (opj_gl[i])
            z[0] = (uint8_t)opj_gl[i], z[1] = (uint8_t)(opj_gl[i] >> 8), opj_bytes(&o, z, 2);
    for (live = 0; live < 2u; live++)
        for (id = 0; id < SLG_IDS; id++)
            if ((len = opj_rec(id, (int)live)) != 0u) {
                len += 4u * live;                      /* (a live pattern's stamp) */
                z[0] = (uint8_t)len, z[1] = (uint8_t)(len >> 8), opj_bytes(&o, z, 2);
            }
    if (o.pos < off + n && o.pos + g > off) {          /* (encoded again only for a chunk that holds some of it) */
        uint32_t p = o.pos;
        opj_work(&o);
        o.pos = p + g;                                 /* (it changed meanwhile: the client's SUM says so) */
    } else
        o.pos += g;
    for (live = 0; live < 2u; live++) {
        if (live)
            opj_head(&o, OPJ_LIVE, 1), z[0] = 0, opj_bytes(&o, z, 1);
        for (id = 0; id < SLG_IDS; id++) {
            if (!(len = opj_rec(id, (int)live)))
                continue;
            opj_head(&o, id, len);
            if (o.pos < off + n && o.pos + len > off) {
                i = live ? SLG_LVX(id) : id;
                if (slg_get(i, sec_rbuf) <= 0)
                    memset(sec_rbuf, 0, SEC_REC_MAX);  /* (unreadable: never the bytes of the record before) */
                opj_bytes(&o, sec_rbuf + 4u * live, len);
            } else
                o.pos += len;
        }
    }
    return o.pos;
}
/* its length now; 0: not now */
static uint32_t opj_len(void)
{
    if (!flash_ok || !slg.up || proj_tmp_busy() || bk.obj >= 0 || slg.proj != open_proj || sec_dirty || slg_tombs_any()
#if FELUCCA_ARRANGER
        || arrangement_clock.running
#endif
    )
        return 0;
    opj_work(0);
    return opj_walk(0, 0, 0);
}

/* ---- the recall. The log's index is the hidden project's only inside a frame, never between two: whatever runs meanwhile (a
 * file listed, a pattern stored, PROJECT > LOAD) finds the open project's. What it writes, or takes from proj_tmp, ends the recall */
static uint32_t opj_seq, opj_crc;                     /* the log's next number, the record so far, as the last frame left them */
static uint32_t opj_part(void) { return st_crc32(BK_BUF, bk_ps.hn == 3u ? bk_ps.got : 0u); }
static void opj_end(void)                             /* over, done or not: the open project's index again */
{
    if (proj_rx)
        proj_tmp_lent = 0;
    proj_rx = 0;
    bk_ps.opj = bk_ps.hn = bk_ps.live = 0;
    bk_scope_back();
    bk_pj.ok = 0;
    bk.obj = -1;
    sec_gen++;                                         /* (a scene staged meanwhile: read again) */
    sec_stage_id = -1;
}
static int opj_begin(void)
{
    if (!flash_ok || !slg.up || proj_tmp_busy())
        return -1;
    bk.got = 0;
    proj_tmp_t0 = fm1_ms;
    if (song.playing || transport_req)
        transport_req = 2;                             /* (the DATA waits for the stop: ed_cp_file's flags) */
    return 0;
}
static int opj_start(void)                            /* stopped, the first bytes: what is open left as a LOAD leaves it */
{
    if (proj_tmp_busy() || (open_proj != PROJ_HID && (pat_leave_all() || proj_quiet(open_proj))))
        return -1;
    proj_tmp_lent = 1;
    proj_rx = 1;
    bk_ps.hn = bk_ps.live = 0;
    bk_ps.opj = 1;
    return 0;
}
static int opj_same(void) { return proj_rx && proj_tmp_busy() && slg.seq == opj_seq && opj_part() == opj_crc; }
/* the 0xFE record (n bytes in BK_BUF): room for the records it lists, those of the recall before gone: that project emptied */
static int opj_room(uint32_t n)
{
    slg_model_t m;
    uint32_t i;
    if (n < 3u || !(n & 1u) || BK_BUF[0] != OPJ_VER)
        return -1;
    sm_init(&m);
    for (i = 0; i < SLG_IX; i++)
        if (!SLG_DEV(i) && slg_has(i) && !sm_put(&m, i, 0))
            break;
    if (i == SLG_IX)
        for (i = 1; i < n && sm_put(&m, SLG_IDS, (uint32_t)BK_BUF[i] | (uint32_t)BK_BUF[i + 1u] << 8); i += 2u)
            ;
    else
        i = 0;
    if (i < n || !sm_keep(&m)) {
        ui_message("MEM FULL");
        return -1;
    }
    if (open_proj == PROJ_HID)
        proj_slots_drop();                             /* (another recall was open: what it had not written goes too) */
    return proj_tomb(PROJ_HID);
}
/* a record of the stream (bk_pj_record): 0 taken, 7 the recall ends */
static uint32_t opj_record(uint32_t id, uint32_t n)
{
    if ((id == OPJ_HEAD) != (bk_ps.opj == 1u))
        return 7;                                      /* (0xFE first, and once) */
    if (id == OPJ_HEAD) {
        bk_ps.opj = 2;
        return opj_room(n) ? 7u : 0u;
    }
    if (id == OPJ_LIVE) {
        bk_ps.live = 1;
        return 0;
    }
    return SLG_DEV(id) || bk_pj_put(id, n) ? 7u : 0u;  /* (one this firmware would not load: no half recall) */
}
static int opj_write(uint32_t off, const uint8_t *src, uint32_t n)
{
    if (off != bk.got || n > bk.len - off || (off ? !opj_same() : opj_start()) || bk_scope(PROJ_HID) || bk_pj_feed(src, n)) {
        opj_end();
        return -1;
    }
    bk_scope_back();
    bk_pj.ok = 0;
    proj_tmp_t0 = fm1_ms;
    bk.got += n;
    opj_seq = slg.seq;
    opj_crc = opj_part();
    return 0;
}
static int opj_commit(void)
{
    int ok = opj_same() && bk_ps.opj == 2u && !bk_ps.hn && bk.got == bk.len && !bk_scope(PROJ_HID) && slg_has(SEC_ID_STATE);
    if (ok)
        open_proj = PROJ_HID;
    opj_end();
    if (!ok)
        return -1;
    proj_scope_read();
    ok = state_load();
    prj_recalled();                                    /* (op_edits.c: in no slot, the settings saved) */
    return ok ? 0 : -1;
}
static void opj_poll(void)                            /* (each pass: a recall left for 10 s, or ended by a LOAD) */
{
    if (bk.obj == (int8_t)ED_CP_OPJ && (fm1_ms - proj_tmp_t0 > 10000u || (bk.got && !proj_rx)))
        opj_end();
}
