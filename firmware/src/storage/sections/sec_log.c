/* SPDX-License-Identifier: GPL-3.0-only */
/* The song sections' log (FELUCCA_SECTIONS): records of sec_codec.c in one shared flash area, by section id
 * (0..SEC_IDS-1: A..P), the newest record of an id wins. User design (2026-10-06): an empty section costs
 * nothing; room for one raw worst-case record is always kept, so saving the playing section never fails; with
 * no room left for another section: MEM FULL. A song is a chain of section ids (later: several songs).
 *
 * Area: SEC_LOG_SECTORS sectors of 4 KiB from SEC_LOG_BASE (the old project slots, 0x97000..0x9EFFF). Each
 * sector: a 16-byte head ("SLG1", its sequence number, the head's CRC), then records, each a 16-byte head and
 * its bytes, 4-aligned. Writing a record: its head with state 0xFF, then its bytes, then the state byte to 0x00
 * (flash bits only clear): a record counts once its state is 0x00 and its CRC holds. A write cut anywhere leaves
 * the old record of that id the newest. A head whose own CRC fails seals the rest of its sector.
 * One sector is always kept erased: compaction copies the live records of the oldest sector into it (the same
 * sequence numbers: a copy and its original are the same record), then erases the oldest. A tombstone (length
 * 0) clears an id.
 * Format 2 (SLG_V2, the PATTERNS builds; docs/PROJECTS-DESIGN.md): every record carries its project (0..15, 0xFF
 * device-wide) and a dead byte (0xFF live, 0x00 once a newer record of its key is done); the index holds the open
 * project's and the device-wide records, slg_open_proj walks the area again for another project; the other
 * projects' live bytes are counted a sector (fliv) and their records copied as they are by a compaction. */
#ifndef SLG_V2
#define SLG_V2 FELUCCA_PATTERNS
#endif
#include "../../../hal/fm1_flash_map.h"
#if SLG_V2 && FELUCCA_LAYOUT != 0                     /* a relocated store (fm1_steps.h, tools/flash_layout.py STEPS) */
#ifndef SEC_LOG_BASE
#define SEC_LOG_BASE FL_LOG_LO                         /* L1 0xD0000, S0 0xB8000 */
#endif
#ifndef SEC_LOG_SECTORS
#define SEC_LOG_SECTORS FL_LOG_SECTORS                 /* L1 7 (28 KiB: the one project), S0 32 (128 KiB) */
#endif
#elif SLG_V2
#ifndef SEC_LOG_BASE
#define SEC_LOG_BASE 0xA0000u                          /* (user sample slot 1, which the samples lose: eng_sample.c) */
#endif
#ifndef SEC_LOG_SECTORS
#if FELUCCA_ENG_SAMPLE || FELUCCA_DRUM_USR
#define SEC_LOG_SECTORS 20u                            /* 80 KiB: slot 1 exactly */
#else
#define SEC_LOG_SECTORS 32u                            /* 128 KiB: no samples built, the slots' room is free */
#endif
#endif
#else
#ifndef SEC_LOG_BASE
#define SEC_LOG_BASE 0x97000u
#endif
#ifndef SEC_LOG_SECTORS
#define SEC_LOG_SECTORS 8u
#endif
#endif
#ifndef SEC_IDS
#define SEC_IDS 16u
#endif
#if SLG_V2 && FELUCCA_LAYOUT != 0
_Static_assert(SEC_LOG_BASE >= FL_APP_HI && SEC_LOG_BASE + SEC_LOG_SECTORS * 0x1000u <= FL_RELOC_HI &&
               !FL_HITS(SEC_LOG_BASE, SEC_LOG_SECTORS * 0x1000u, FL_AUTOSAVE_A, FL_AUTOSAVE_A + 0x1000u) &&
               !FL_HITS(SEC_LOG_BASE, SEC_LOG_SECTORS * 0x1000u, FL_UPF_LO, FL_UPF_HI),
               "the section log: in the step's relocated store, off autosave copy A and the FM6 voices (storage.c)");
#endif
_Static_assert(FL_IN(SEC_LOG_BASE, SEC_LOG_SECTORS * 0x1000u, FL_DATA_LO, FL_DATA_HI) &&
               !FL_NEVER(SEC_LOG_BASE, SEC_LOG_SECTORS * 0x1000u), "the section log: in the store, off the SDK's sectors");
/* the log's ids, the same in every build: 0..15 the sections A..P, 16..23 the songs (SEC_ID_SONG: the song chain
 * past the settings record's 16 parts; 17: kept for the patterns' state), 24..87 the per-track patterns
 * (docs/PATTERNS-DESIGN.md: 24 + 16 x track + slot). A build reads, counts and keeps (compaction copies them) the
 * records of every id here, whether it uses them or not: switching FELUCCA_SECTIONS 16 -> 8 -> 16, or a PATTERNS
 * build -> this one -> back, loses nothing (phase 0: this must ship long before patterns are written; a firmware
 * from before it seals a sector at an id past 23 and its compaction drops the rest). A record of an id past these
 * (a later firmware's) is not indexed: format 1 skips it and reads the sector on, its compaction drops it; format 2
 * keeps it (MIDI tracks' phase 0, docs/MIDI-TRACKS-DESIGN.md): counted with the other projects' records (fliv) and
 * copied through as it is by a compaction (its id, project, sequence number and bytes), cleared with its project
 * (proj_tomb) and copied by a save as (proj_copy). Before phase 0 (SLG_IDS 142) a build indexed 0..141 and dropped
 * the rest. */
#define SLG_IDS 226u                                   /* 88..103 the sections' step extras, 104 the autosave's (stepx_log.c,
                                                        * kept by every build); 105..120 the sections' FX records, 121 the
                                                        * autosave's (fx_rec_log.c); 122..137 the sections' drum lane LFO
                                                        * records, 138 the autosave's (dlfo_rec_log.c); format 2: 19 the
                                                        * project's state (sections.c SEC_ID_STATE), 139..141 its extras, FX
                                                        * and LFO records; 142..225 the MIDI tracks' (below: reserved, read,
                                                        * counted and kept, nothing writes them yet) */
/* the MIDI tracks M1..M4 (docs/MIDI-TRACKS-DESIGN.md 3; phase 0: the ids reserved and kept, nothing writes them): 16
 * pattern slots a track as the synth tracks' (142 + 16 x M + slot: 142..205), each scene's four MIDI pattern refs in a
 * record of their own (206 + scene: 206..221; the scene record's last 4 bytes stay the synth tracks' refs an older build
 * reads), the tracks' working copies for the autosave (222 + M: 222..225) */
#define SLG_MTRK 4u
#define SLG_MPAT_N 16u
#define SLG_ID_MPAT0 142u
#define SLG_ID_MSCN0 (SLG_ID_MPAT0 + SLG_MTRK * SLG_MPAT_N)
#define SLG_ID_MWORK0 (SLG_ID_MSCN0 + 16u)             /* (16: the scenes A..P in every build, whatever SEC_IDS is) */
_Static_assert(SLG_ID_MPAT0 == 142u && SLG_ID_MSCN0 == 206u && SLG_ID_MWORK0 == 222u &&
               SLG_ID_MWORK0 + SLG_MTRK == SLG_IDS && SLG_IDS < 0xFFu, "the MIDI tracks' log ids: 142..225, a u8");
#define SEC_ID_SONG 16u
#define SEC_ID_PAT0 24u                                /* the first pattern record (track 0, slot 0) */
/* format 2: the open project's live patterns (docs/PATTERNS-DESIGN.md 9, issue 142): every pattern keeps its edits not
 * saved as a record of its own, the pattern ids 24..87 again under the project tag SLG_LIVE | p (16..31; the record
 * format is the same). A build before them counts such a record with the other projects' (fliv), copies it through a
 * compaction as it is and never indexes it (its tag is no project of its). Indexed here past the ids: SLG_LV0 + id - 24
 * (SLG_IDS itself stays "none" for every caller). A live record's first 4 bytes: the sequence number of the saved
 * record it was made from (0: none; pat.c: a saved record written since makes it stale, dropped) */
#if SLG_V2
#define SLG_LIVE 0x10u
#define SLG_LV_N 64u
/* the hidden project (FELUCCA_PROJ_PC, io/editor/ed_openprj.c): a recall from the computer, open and in no slot; its tag 32, its
 * live patterns' SLG_LIVE | 32. A firmware without it keeps its records as a scope it does not know (slg_noix), none open */
#define PROJ_HID 32u
#if FELUCCA_PROJ_PC
#define SLG_HID(pr) (((pr) | SLG_LIVE) == (SLG_LIVE | PROJ_HID))
#else
#define SLG_HID(pr) 0
#endif
#define SLG_LV0 (SLG_IDS + 1u)
#define SLG_IX (SLG_LV0 + SLG_LV_N)                    /* the index's entries */
#define SLG_LV_ID(id) ((id) >= SEC_ID_PAT0 && (id) < SEC_ID_PAT0 + SLG_LV_N)   /* an id with a live scope */
#else
#define SLG_IX SLG_IDS
#endif
#define SLG_KNOWN(i) ((i) < SLG_IX && (i) != SLG_IDS)  /* an entry of the index */
_Static_assert(SEC_IDS <= SEC_ID_SONG, "the sections' ids come before the songs'");
#define SEC_SECT 4096u
_Static_assert(SEC_LOG_SECTORS <= 64u, "the index keeps where a record is as sector << 10 | offset / 4 (16 bits)");
/* format 2: the device-wide ids (proj 0xFF, in the index whatever project is open); every other id is the open
 * project's. 21 the project names, 20 a save as under way (sections.c). Which project is open is the settings record's
 * (project.c), not the log's: opening one must never need room in the log */
#define SEC_ID_PNAMES 21u
#define SEC_ID_SAVEAS 20u                              /* a save as under way (sections.c project_save_as: from, to) */
#if FELUCCA_SD_UI
#define SEC_ID_SDCARD 22u                              /* SD card mode's device record (storage/sd/sd_mode.c: the card's settings,
                                                        * a card save pending): device-wide as the names */
#define SEC_ID_SDSMP 23u                               /* the project's samples on the card (sd_mode.c: hash, size, name hint) */
#define SLG_GLOBAL(id) ((id) == SEC_ID_PNAMES || (id) == SEC_ID_SDCARD)
#define SLG_DEV(id) (((id) | 1u) == SEC_ID_PNAMES || (id) == SEC_ID_SDCARD)
#else
#define SLG_GLOBAL(id) ((id) == SEC_ID_PNAMES)         /* (the names: no project's record, never copied, cleared or streamed) */
#define SLG_DEV(id) (((id) | 1u) == SEC_ID_PNAMES)     /* the device-wide records, tagged 0xFF: the names and the marker (20) */
#endif
#define SLG_PROJ_GLOBAL 0xFFu
#define SLG_PROJ_NONE 0xFEu                            /* (slg.proj while booting: the device-wide ids alone) */
#define SLG_MINE(pr, id) ((pr) == SLG_PROJ_GLOBAL || (pr) == slg.proj)
#define SLG_UNK(id) ((id) >= SLG_IDS)                  /* a later firmware's id: never indexed (format 2: kept as it is) */
#if SLG_V2
#define SEC_MAGIC 0x32474C53u                          /* "SLG2" */
#else
#define SEC_MAGIC 0x31474C53u                          /* "SLG1" */
#endif
#define SEC_RMAGIC 0x5345u                             /* "SE" */
#define SEC_HEAD 16u
#define SEC_ALIGN(n) (((n) + 3u) & ~3u)
/* a sector the log never uses (sections.c: another firmware's project kept there, FELUCCA_SL24_SAFE): never opened,
 * erased or counted as room */
#ifndef SLG_KEPT
#define SLG_KEPT(s) 0
#endif

typedef struct { uint32_t magic, seq, rsv, hcrc; } sec_shead_t;
typedef struct {
    uint16_t magic;
    uint8_t id, state;                                 /* state: 0xFF written, 0x00 done */
    uint32_t seq;
    uint16_t len;
    uint8_t proj, dead;                                /* format 2: the project (0xFF device-wide), 0xFF live / 0x00 superseded; format 1: 0xFF both */
    uint32_t crc;                                      /* CRC-32 of id, seq, len (format 2: proj too) and the bytes; */
} sec_rhead_t;                                         /* (state and dead left out: they change) */
_Static_assert(sizeof(sec_shead_t) == SEC_HEAD && sizeof(sec_rhead_t) == SEC_HEAD, "16-byte heads");

static struct {
    uint32_t seq;                                      /* the next record's sequence number */
    uint32_t sseq;                                     /* the next sector's */
    uint32_t aseq[SLG_IX];                             /* the sequence number of id's newest record (format 2: the live */
    uint16_t at[SLG_IX];                               /* where it is, from SEC_LOG_BASE (0: none; slg_at)   patterns' */
    uint16_t alen[SLG_IX];                             /* its length                                         past) */
    uint32_t head;                                     /* the sector written now (index) */
    uint32_t fill;                                     /* where in it the next record goes */
    uint32_t sorder[SEC_LOG_SECTORS];                  /* each sector's sequence number, 0 = erased */
    uint32_t tomb[(SLG_IX + 31u) / 32u];              /* ids cleared while playing, the flash not written yet (slg_clear_pending) */
#if SLG_V2
    uint32_t fliv[SEC_LOG_SECTORS];                    /* each sector's live bytes of the other projects' records and of the ids
                                                        * past SLG_IDS (SLG_UNK; with heads) */
    uint16_t pused;                                    /* the projects with a live record (a bit each; sections.c project_slot_used;
                                                        * a live pattern counts) */
#endif
    uint8_t up;
    uint8_t proj;                                      /* the open project (format 2; SLG_PROJ_NONE while booting) */
} slg IN_POOL;
#define SLG_TOMB(id) ((slg.tomb[(id) >> 5] >> ((id) & 31u)) & 1u)

static uint32_t slg_off(uint32_t s) { return SEC_LOG_BASE + s * SEC_SECT; }
/* where id's newest record is in flash, 0 none (a record is never at offset 0: the first sector's head is); kept as
 * sector << 10 | offset in it / 4 */
static uint32_t slg_at(uint32_t i) { return slg.at[i] ? slg_off(slg.at[i] >> 10) + ((slg.at[i] & 1023u) << 2) : 0u; }
static int slg_at_in(uint32_t i, uint32_t s) { return slg.at[i] && (slg.at[i] >> 10) == s; }
static void slg_index(uint32_t i, uint32_t off, uint32_t seq, uint32_t len)
{
    uint32_t r = off - SEC_LOG_BASE;
    slg.at[i] = (uint16_t)((r / SEC_SECT) << 10 | (r % SEC_SECT) >> 2);
    slg.aseq[i] = seq;
    slg.alen[i] = (uint16_t)len;
}
static uint32_t slg_rcrc(const sec_rhead_t *h, const uint8_t *data)
{
    uint8_t b[8];
    uint32_t c;
    b[0] = h->id;
    memcpy(b + 1, &h->seq, 4);
    memcpy(b + 5, &h->len, 2);
    b[7] = h->proj;
    c = st_crc32(b, SLG_V2 ? 8u : 7u);
    return c ^ (h->len ? st_crc32(data, h->len) : 0x5A5A5A5Au);
}
/* index entry i's record: its id and project tag in the log */
static uint32_t slg_fid(uint32_t i)
{
#if SLG_V2
    if (i >= SLG_LV0)
        return SEC_ID_PAT0 + i - SLG_LV0;
#endif
    return i;
}
static uint32_t slg_fproj(uint32_t i)
{
#if SLG_V2
    if (i >= SLG_LV0)
        return SLG_LIVE | slg.proj;
    return SLG_DEV(i) ? SLG_PROJ_GLOBAL : slg.proj;
#else
    (void)i;
    return SLG_PROJ_GLOBAL;
#endif
}
/* the index entry of a record (its project tag, its id), SLG_IDS: not in the index (another project's, a later firmware's) */
static uint32_t slg_ix(uint32_t pr, uint32_t id)
{
    if (SLG_UNK(id))
        return SLG_IDS;
#if SLG_V2
    if (SLG_MINE(pr, id))
        return id;
    if ((slg.proj < 16u || SLG_HID(slg.proj)) && pr == (SLG_LIVE | slg.proj) && SLG_LV_ID(id))
        return SLG_LV0 + id - SEC_ID_PAT0;
    return SLG_IDS;
#else
    (void)pr;
    return id;
#endif
}
#if SLG_V2
/* a record no project's index of this build ever holds (a later firmware's id, or a tag / scope it does not know):
 * superseded only by a newer record of its key, found by walking (slg_copy_foreign) */
static int slg_noix(uint32_t pr, uint32_t id)
{
    if (SLG_HID(pr))
        return SLG_UNK(id) || (pr != PROJ_HID && !SLG_LV_ID(id));
    return SLG_UNK(id) || (pr >= 16u && pr < SLG_PROJ_NONE && !(pr < (SLG_LIVE + 16u) && SLG_LV_ID(id)));
}
static uint8_t slg_hid;                                /* the hidden project holds something (as pused) */
#define SLG_PUSED(pr) ((pr) < (SLG_LIVE + 16u))       /* a tag that counts its project used (its saved or live records) */
/* the record at off: superseded (its dead byte to 0x00; a failure is left alone: a compaction finds the newer one) */
static void slg_mark_dead(uint32_t off)
{
    uint8_t z = 0;
    if (off && slg.up && !st_read(off + 11u, &z, 1) && z == 0xFFu)
        z = 0, (void)st_prog(off + 11u, &z, 1);
}
#endif
static int slg_empty(uint32_t off, uint32_t n)          /* n bytes erased */
{
    uint8_t b[64];
    while (n) {
        uint32_t k = n < sizeof b ? n : (uint32_t)sizeof b, i;
        if (st_read(off, b, k))
            return 0;
        for (i = 0; i < k; i++)
            if (b[i] != 0xFFu)
                return 0;
        off += k, n -= k;
    }
    return 1;
}
#ifndef SLG_BUF_ATTR
#define SLG_BUF_ATTR                                   /* (the firmware: the pool, sections.c) */
#endif
static uint8_t slg_buf[SEC_REC_MAX + 3u] SLG_BUF_ATTR __attribute__((aligned(4)));

/* walk sector s: (ix) its records into slg.at (the newest per id), -> where the next record would go (SEC_SECT: full
 * or sealed); a sector without its head: 0 (erased, or erased while being written: erased again before use) */
static uint32_t slg_walk(uint32_t s, int ix)
{
    sec_shead_t sh;
    uint32_t p = SEC_HEAD;
    if (st_read(slg_off(s), &sh, sizeof sh) || sh.magic != SEC_MAGIC || sh.hcrc != st_crc32(&sh, 12)) {
        slg.sorder[s] = 0;
        return 0;
    }
    slg.sorder[s] = sh.seq;
    if (sh.seq >= slg.sseq)
        slg.sseq = sh.seq + 1u;
    while (p + SEC_HEAD <= SEC_SECT) {
        sec_rhead_t h;
        if (st_read(slg_off(s) + p, &h, sizeof h))
            return SEC_SECT;
        if (h.magic == 0xFFFFu && h.id == 0xFFu && h.len == 0xFFFFu && slg_empty(slg_off(s) + p, SEC_HEAD))
            return p;                                  /* the end: erased from here */
        if (h.magic != SEC_RMAGIC || h.len > SEC_REC_MAX || p + SEC_HEAD + h.len > SEC_SECT)
            return SEC_SECT;                           /* a torn head: the rest of the sector is sealed */
        if (ix && h.state == 0x00u && (!h.len || !st_read(slg_off(s) + p + SEC_HEAD, slg_buf, h.len)) &&
            slg_rcrc(&h, slg_buf) == h.crc) {
            if (h.seq >= slg.seq)
                slg.seq = h.seq + 1u;              /* (an id past SLG_IDS too: its number stays used) */
            uint32_t x = slg_ix(h.proj, h.id);
#if SLG_V2
            if (h.len && h.dead == 0xFFu && SLG_HID(h.proj))
                slg_hid = 1;
            if (h.len && h.dead == 0xFFu && SLG_PUSED(h.proj))
                slg.pused |= (uint16_t)(1u << (h.proj & 15u));
            if (x == SLG_IDS) {                   /* another project's, or a later firmware's id: counted where it is */
                if (h.dead == 0xFFu && h.len)      /* (its tombstones not: the index counts none either), never indexed */
                    slg.fliv[s] += SEC_ALIGN(SEC_HEAD + h.len);
            } else
#endif
            if (x != SLG_IDS) {
                if (!slg.at[x] || h.seq >= slg.aseq[x]) {   /* (a compaction copy has its original's */
#if SLG_V2                                             /*  number: the same record) */
                    if (slg.at[x] && h.seq > slg.aseq[x])
                        slg_mark_dead(slg_at(x));     /* (the one indexed before: older) */
#endif
                    slg_index(x, slg_off(s) + p, h.seq, h.len);
                }
#if SLG_V2
                else if (h.seq < slg.aseq[x])
                    slg_mark_dead(slg_off(s) + p);     /* (older than the one indexed: its mark was cut) */
#endif
            }
        }
        p += SEC_ALIGN(SEC_HEAD + h.len);
    }
    return SEC_SECT;
}
static uint32_t slg_scan(uint32_t s) { return slg_walk(s, 1); }

/* open sector s as the head: erase it (it may hold the rest of an erase cut short), write its head */
static int slg_open(uint32_t s)
{
    sec_shead_t sh;
    if (st_erase(slg_off(s)))
        return -1;
    sh.magic = SEC_MAGIC;
    sh.seq = slg.sseq++;
    sh.rsv = 0xFFFFFFFFu;
    sh.hcrc = st_crc32(&sh, 12);
    if (st_prog(slg_off(s), &sh, sizeof sh))
        return -1;
    slg.sorder[s] = sh.seq;
    slg.head = s;
    slg.fill = SEC_HEAD;
    return 0;
}

static int slg_heal(void);
static uint32_t slg_erased(void);
#if SLG_V2
static int slg_open_proj(uint32_t p);
#endif
/* boot: the area scanned, the newest record of each id found; an area never used: its first sector opened. Format
 * 2: the device-wide ids first, then project 0's (the caller opens the project the settings say) */
static void slg_boot(void)
{
    uint32_t s, best = 0, bseq = 0, fill[SEC_LOG_SECTORS];
    memset(&slg, 0, sizeof slg);
    slg.seq = slg.sseq = 1;
#if SLG_V2
    slg.proj = SLG_PROJ_NONE;
#endif
    for (s = 0; s < SEC_LOG_SECTORS; s++)
        fill[s] = slg_scan(s);
    for (s = 0; s < SEC_LOG_SECTORS; s++)              /* the head: the sector opened last */
        if (slg.sorder[s] && slg.sorder[s] >= bseq)
            bseq = slg.sorder[s], best = s;
    if (!bseq) {
#if FELUCCA_SL24_SAFE
        for (s = 0; s < SEC_LOG_SECTORS && SLG_KEPT(s); s++)
            ;
        slg.up = s < SEC_LOG_SECTORS && !slg_open(s);
#else
        slg.up = !slg_open(0);
#endif
    } else {
        slg.head = best;
        slg.fill = fill[best];
        slg.up = 1;
        if (slg_erased() >= SEC_LOG_SECTORS)
            slg_heal();                                /* (a compaction cut short: finish it now) */
    }
#if SLG_V2
    if (slg.up)
        (void)slg_open_proj(0);
    else
        slg.proj = 0;
#endif
}

static uint32_t slg_free_in_head(void) { return slg.fill >= SEC_SECT ? 0u : SEC_SECT - slg.fill; }
static uint32_t slg_live_bytes(void)                    /* the newest records, with their heads (every project's) */
{
    uint32_t i, n = 0;
    for (i = 0; i < SLG_IX; i++)
        if (slg.at[i] && slg.alen[i])
            n += SEC_ALIGN(SEC_HEAD + slg.alen[i]);
#if SLG_V2
    for (i = 0; i < SEC_LOG_SECTORS; i++)
        n += slg.fliv[i];
#endif
    return n;
}
/* the room for records once compacted: every sector but the spare, less the sector heads and an allowance for
 * the end of each sector a record did not fit (records do not span sectors) */
#define SEC_WASTE 512u
#if FELUCCA_SL24_SAFE
static uint32_t slg_nsect(void)                         /* the sectors the log may use */
{
    uint32_t s, n = 0;
    for (s = 0; s < SEC_LOG_SECTORS; s++)
        n += !SLG_KEPT(s);
    return n > 1u ? n : 2u;                            /* (none kept but one: at least no underflow) */
}
#define SEC_ROOM ((slg_nsect() - 1u) * (SEC_SECT - SEC_HEAD - SEC_WASTE))
#else
#define SEC_ROOM ((SEC_LOG_SECTORS - 1u) * (SEC_SECT - SEC_HEAD - SEC_WASTE))
#endif

/* a record of (proj, id) appended to the head: its head with state 0xFF, its bytes, the state byte; format 2: the
 * older record of the key (the index's, when this one is newer) is marked dead after. 0 ok, -1 flash */
static int slg_append_rawp(uint32_t id, uint32_t proj, uint32_t seq, const uint8_t *data, uint32_t len)
{
    sec_rhead_t h;
    uint32_t off = slg_off(slg.head) + slg.fill;
    uint8_t done = 0;
    uint32_t ix;
    h.magic = SEC_RMAGIC;
    h.id = (uint8_t)id;
    h.state = 0xFFu;
    h.seq = seq;
    h.len = (uint16_t)len;
    h.proj = (uint8_t)proj;
    h.dead = 0xFFu;
    h.crc = slg_rcrc(&h, data);
    if (st_prog(off, &h, sizeof h) || (len && st_prog(off + SEC_HEAD, data, len)) ||
        st_prog(off + 3u, &done, 1))              /* (the state byte: the record counts from here) */
        return -1;
    slg.fill += SEC_ALIGN(SEC_HEAD + len);
    ix = slg_ix(proj, id);
#if SLG_V2
    if (len && SLG_HID(proj))
        slg_hid = 1;
    if (len && SLG_PUSED(proj))
        slg.pused |= (uint16_t)(1u << (proj & 15u));
    if (ix == SLG_IDS) {                               /* (a compaction's copy of another project's record, or of a later
                                                        * firmware's id; such an id's clear, proj_tomb) */
        if (len)
            slg.fliv[slg.head] += SEC_ALIGN(SEC_HEAD + len);
        return 0;
    }
#else
    if (ix == SLG_IDS)
        return 0;                                      /* (format 1: never written; not indexed) */
#endif
    if (!slg.at[ix] || seq >= slg.aseq[ix]) {
#if SLG_V2
        if (slg.at[ix] && seq > slg.aseq[ix])
            slg_mark_dead(slg_at(ix));
#endif
        slg_index(ix, off, seq, len);
    }
    return 0;
}
static int slg_append_raw(uint32_t i, uint32_t seq, const uint8_t *data, uint32_t len)   /* (i: an entry of the index) */
{
    return slg_append_rawp(slg_fid(i), slg_fproj(i), seq, data, len);
}

/* the oldest sector (not the head) */
static uint32_t slg_oldest(void)
{
    uint32_t s, best = SEC_LOG_SECTORS, bseq = 0xFFFFFFFFu;
    for (s = 0; s < SEC_LOG_SECTORS; s++)
        if (s != slg.head && slg.sorder[s] && slg.sorder[s] < bseq)
            bseq = slg.sorder[s], best = s;
    return best;
}
static uint32_t slg_erased(void)                        /* an erased sector other than the head, SEC_LOG_SECTORS none */
{
    uint32_t s;
    for (s = 0; s < SEC_LOG_SECTORS; s++)
        if (s != slg.head && !slg.sorder[s] && !SLG_KEPT(s))
            return s;
    return SEC_LOG_SECTORS;
}

/* where a valid record of (proj, id) with sequence seq (exactly, or, newer, any past it) is in sector t (0: none) */
static uint32_t slg_findp(uint32_t t, uint32_t proj, uint32_t id, uint32_t seq, int newer)
{
    uint32_t p = SEC_HEAD;
    if (!slg.sorder[t])
        return 0;
    while (p + SEC_HEAD <= SEC_SECT) {
        sec_rhead_t h;
        if (st_read(slg_off(t) + p, &h, sizeof h) || h.magic != SEC_RMAGIC || h.len > SEC_REC_MAX)
            return 0;
        if (h.id == id && (newer ? h.seq > seq : h.seq == seq) && h.state == 0x00u && (!SLG_V2 || h.proj == proj) &&
            (!h.len || !st_read(slg_off(t) + p + SEC_HEAD, slg_buf, h.len)) && slg_rcrc(&h, slg_buf) == h.crc)
            return slg_off(t) + p;
        p += SEC_ALIGN(SEC_HEAD + h.len);
    }
    return 0;
}
static uint32_t slg_find(uint32_t t, uint32_t i, uint32_t seq)   /* (i: an entry of the index) */
{
    return slg_findp(t, slg_fproj(i), slg_fid(i), seq, 0);
}
/* id i's newest record (in sector s) as a valid copy in another sector: where (0: none) */
static uint32_t slg_copy_of(uint32_t s, uint32_t i)
{
    uint32_t t, c;
    for (t = 0; t < SEC_LOG_SECTORS; t++)
        if (t != s && (c = slg_find(t, i, slg.aseq[i])) != 0)
            return c;
    return 0;
}
#if SLG_V2
/* sector s's live records of the other projects (done, not dead, their CRC) that must move before s is erased:
 * not those copied already into another sector, nor those a newer record of their key in s supersedes (the dead
 * mark cut), nor, in the oldest sector, its tombstones (nothing older is left to clear). dry: their bytes with
 * heads (nothing written); else copied into the head: 0 ok, -1 flash, -2 no room there */
static int slg_copy_foreign(uint32_t s, int oldest, int dry)
{
    uint32_t p = SEC_HEAD, t, n = 0;
    int unk;
    if (!slg.sorder[s] || (!slg.fliv[s] && oldest))   /* (not the oldest: its tombstones, uncounted, move too) */
        return 0;
    while (p + SEC_HEAD <= SEC_SECT) {
        sec_rhead_t h;
        if (st_read(slg_off(s) + p, &h, sizeof h))
            return -1;
        if (h.magic != SEC_RMAGIC || h.len > SEC_REC_MAX || p + SEC_HEAD + h.len > SEC_SECT)
            break;
        unk = slg_noix(h.proj, h.id);                  /* (a later firmware's id or scope, any project's: never indexed here,
                                                        * so never marked dead here; one a newer record of its key anywhere
                                                        * supersedes is not copied, so a clear dropped later cannot bring
                                                        * it back) */
        if (h.state == 0x00u && h.dead == 0xFFu && slg_ix(h.proj, h.id) == SLG_IDS && (unk || h.proj < SLG_PROJ_NONE) &&
            !(oldest && !h.len) && !slg_findp(s, h.proj, h.id, h.seq, 1)) {
            for (t = 0; t < SEC_LOG_SECTORS && (t == s || (!slg_findp(t, h.proj, h.id, h.seq, 0) &&
                                                             !(unk && slg_findp(t, h.proj, h.id, h.seq, 1)))); t++)
                ;
            if (t >= SEC_LOG_SECTORS && (!h.len || !st_read(slg_off(s) + p + SEC_HEAD, slg_buf, h.len)) &&
                slg_rcrc(&h, slg_buf) == h.crc) {
                if (dry)
                    n += SEC_ALIGN(SEC_HEAD + h.len);
                else if (SEC_ALIGN(SEC_HEAD + h.len) > slg_free_in_head())
                    return -2;
                else if (slg_append_rawp(h.id, h.proj, h.seq, slg_buf, h.len))
                    return -1;
            }
        }
        p += SEC_ALIGN(SEC_HEAD + h.len);
    }
    return dry ? (int)n : 0;
}
#else
#define slg_copy_foreign(s, oldest, dry) 0
#endif
/* the head's bytes it takes to empty sector s: its live records found nowhere else, its tombstones too when it is
 * not the oldest (an older record of that section may sit in a sector older than the head) */
static uint32_t slg_heal_need(uint32_t s, int tombs)
{
    uint32_t i, n = 0;
    for (i = 0; i < SLG_IX; i++)
        if (slg_at_in(i, s))
            n += !slg.alen[i] ? (tombs ? SEC_HEAD : 0u) : slg_copy_of(s, i) ? 0u : SEC_ALIGN(SEC_HEAD + slg.alen[i]);
    return n + (uint32_t)slg_copy_foreign(s, !tombs, 1);
}
/* no sector can be emptied into the head (below): when every record the index finds in the head has a valid copy
 * elsewhere (the head was opened by a compaction cut before it erased the oldest: it holds copies only, their
 * originals still there), the head is erased: the log is as it was before that compaction, the next write
 * compacts again. Else -2 (nothing done) */
static int slg_unopen(void)
{
    uint32_t h = slg.head, i, s, best = SEC_LOG_SECTORS;
    for (i = 0; i < SLG_IX; i++)
        if (slg_at_in(i, h) && !slg_copy_of(h, i))
            return -2;
    if (slg_copy_foreign(h, 0, 1))                     /* (another project's record only there) */
        return -2;
    for (s = 0; s < SEC_LOG_SECTORS; s++)              /* the sector opened before it: the head again */
        if (s != h && slg.sorder[s] && (best >= SEC_LOG_SECTORS || slg.sorder[s] > slg.sorder[best]))
            best = s;
    if (best >= SEC_LOG_SECTORS)
        return -2;
    for (i = 0; i < SLG_IX; i++)
        if (slg_at_in(i, h))
            slg_index(i, slg_copy_of(h, i), slg.aseq[i], slg.alen[i]);
    if (st_erase(slg_off(h)))
        return -1;
    slg.sorder[h] = 0;
    slg.head = best;
    slg.fill = slg_walk(best, 0);                      /* (where its records end; the index left as it is) */
    return 0;
}
/* no erased sector left (a compaction cut between opening the spare and erasing the oldest): a sector's live
 * records that exist nowhere else are copied into the head, then that sector is erased: the one that needs the
 * fewest bytes, the oldest on a tie (a cut copy may have left a record half written in the head, taking its room:
 * the oldest's records may not fit there any more). None fits (the oldest was nearly full of live records, the
 * torn copy took the room the rest needed, every other sector live too: likelier with the patterns' records):
 * slg_unopen */
static int slg_heal(void)
{
    uint32_t o = slg_oldest(), s = SEC_LOG_SECTORS, t, i, best = 0xFFFFFFFFu, n;
    for (t = 0; t < SEC_LOG_SECTORS; t++)              /* (the oldest first: it wins a tie) */
        if (t != slg.head && slg.sorder[t] && (n = slg_heal_need(t, t != o) + (t != o)) <= slg_free_in_head() &&
            n < best)
            best = n, s = t;
    if (s >= SEC_LOG_SECTORS)
        return slg_unopen();
    for (i = 0; i < SLG_IX; i++) {
        uint32_t c;
        if (!slg_at_in(i, s))
            continue;
        if (!slg.alen[i]) {                            /* a tombstone: dropped from the oldest (nothing older left), */
            if (s == o)                                /* else kept */
                slg.at[i] = 0;
            else if (slg_append_raw(i, slg.aseq[i], slg_buf, 0))
                return -1;
        } else if ((c = slg_copy_of(s, i)) != 0)
            slg_index(i, c, slg.aseq[i], slg.alen[i]); /* (copied before the cut: point at the copy) */
        else if (st_read(slg_at(i) + SEC_HEAD, slg_buf, slg.alen[i]) || slg_append_raw(i, slg.aseq[i], slg_buf, slg.alen[i]))
            return -1;
    }
    {
        int rc = slg_copy_foreign(s, s == o, 0);       /* (the other projects' live records with them) */
        if (rc)
            return rc;
    }
    if (st_erase(slg_off(s)))
        return -1;
    slg.sorder[s] = 0;
#if SLG_V2
    slg.fliv[s] = 0;
#endif
    return 0;
}

/* need bytes in the head: a fresh sector, compacting the oldest into it when only the spare is left. drop: an id
 * whose record a compaction drops instead of copying (SLG_IDS none): the tombstone about to be written clears it
 * anyway, so a dense log (every sector a live record) still takes a clear; a cut leaves the id cleared */
static int slg_make_room(uint32_t need, uint32_t drop)
{
    uint32_t guard;
    if (slg_erased() >= SEC_LOG_SECTORS) {             /* (heal first: the head's room is what heals) */
        int rc = slg_heal();
        if (rc)
            return rc;
    }
    for (guard = 0; guard < 2u * SEC_LOG_SECTORS && slg_free_in_head() < need; guard++) {
        uint32_t e = slg_erased(), n = 0, i;
        if (e >= SEC_LOG_SECTORS) {                    /* (no spare: finish what a cut compaction left) */
            int rc = slg_heal();
            if (rc)
                return rc;
            continue;
        }
        for (i = 0; i < SEC_LOG_SECTORS; i++)
            n += !slg.sorder[i] && i != slg.head && !SLG_KEPT(i);
        if (e < SEC_LOG_SECTORS && n >= 2u) {          /* (one stays the spare) */
            if (slg_open(e))
                return -1;
            continue;
        }
        {   /* compaction: the oldest sector's live records into the spare, then the oldest erased */
            uint32_t o = slg_oldest();
            if (o >= SEC_LOG_SECTORS || e >= SEC_LOG_SECTORS)
                return -2;                             /* (no room: every sector holds live records) */
            if (slg_open(e))
                return -1;
            for (i = 0; i < SLG_IX; i++)
                if (slg_at_in(i, o)) {
                    uint32_t len = slg.alen[i];
                    if (i == drop) {
                        slg.at[i] = 0;                  /* (cleared: as its tombstone will say) */
                        continue;
                    }
                    if (len && st_read(slg_at(i) + SEC_HEAD, slg_buf, len))
                        return -1;
                    if (SEC_ALIGN(SEC_HEAD + len) > slg_free_in_head())
                        return -2;                     /* (cannot happen: a sector's live records fit a sector) */
                    if (len && slg_append_raw(i, slg.aseq[i], slg_buf, len))
                        return -1;
                    if (!len)
                        slg.at[i] = 0;                  /* (a tombstone in the oldest sector: nothing older left) */
                }
            {
                int rc = slg_copy_foreign(o, 1, 0);    /* (the other projects' live records with them) */
                if (rc)
                    return rc;
            }
            if (st_erase(slg_off(o)))
                return -1;
            slg.sorder[o] = 0;
#if SLG_V2
            slg.fliv[o] = 0;
#endif
        }
    }
    return slg_free_in_head() >= need ? 0 : -2;
}

/* The reserve, exactly. A byte count (SEC_ROOM) does not tell whether a record fits: records do not span sectors,
 * so sectors holding one ~3 KB record each are full at 3 KB. slg_make_room is modelled instead (where each id's
 * newest record is, the sectors' order, the head): the same decisions on the same state, nothing read or written.
 * A store that is not the playing section's is taken only when, after it, a record of the longest size
 * (SEC_REC_MAX: raw, a full motion chunk, a drum record) for a new id would still go in. Fewer live bytes never
 * make room harder (a compaction copies less, the decisions are the same), so the playing section, whose old
 * record is copied like any other until the new one is in, can then always be saved. */
typedef struct {                                       /* (on the stack, two on sm_more's path: kept narrow) */
    uint8_t in[SLG_IX];                                /* the sector of id's newest record with bytes, 0xFF none */
    uint16_t sz[SLG_IX];                               /* its bytes in the log, with its head */
    uint32_t live[SEC_LOG_SECTORS];                    /* each sector's live records, with their heads (bytes) */
    uint32_t sorder[SEC_LOG_SECTORS], head, fill, sseq;
} slg_model_t;
_Static_assert(SEC_LOG_SECTORS < 0xFFu && SEC_ALIGN(SEC_HEAD + SEC_REC_MAX) <= 0xFFFFu, "the model's narrow fields");
static void sm_init(slg_model_t *m)
{
    uint32_t i;
    memset(m->live, 0, sizeof m->live);
    for (i = 0; i < SLG_IX; i++) {
        m->in[i] = 0xFFu;
        if (slg.at[i] && slg.alen[i]) {                /* (a tombstone is not copied: nothing to model) */
            m->in[i] = (uint8_t)(slg.at[i] >> 10);
            m->sz[i] = (uint16_t)SEC_ALIGN(SEC_HEAD + slg.alen[i]);
            m->live[m->in[i]] += m->sz[i];
        }
    }
    memcpy(m->sorder, slg.sorder, sizeof m->sorder);
    m->head = slg.head, m->fill = slg.fill, m->sseq = slg.sseq;
#if SLG_V2
    for (i = 0; i < SEC_LOG_SECTORS; i++)
        m->live[i] += slg.fliv[i];                     /* (the other projects' records: copied by a compaction too) */
#endif
}
static uint32_t sm_free(const slg_model_t *m) { return m->fill >= SEC_SECT ? 0u : SEC_SECT - m->fill; }
static void sm_open(slg_model_t *m, uint32_t s) { m->sorder[s] = m->sseq++, m->head = s, m->fill = SEC_HEAD, m->live[s] = 0; }
/* slg_make_room on the model: 1 the head has need bytes (a state that needs healing: 0) */
static int sm_room(slg_model_t *m, uint32_t need)
{
    uint32_t guard, s, e, o, n, i;
    for (n = 0, s = 0; s < SEC_LOG_SECTORS; s++)
        n += s != m->head && !m->sorder[s] && !SLG_KEPT(s);
    if (!n)
        return 0;                                      /* (slg_make_room heals first: not modelled) */
    for (guard = 0; guard < 2u * SEC_LOG_SECTORS && sm_free(m) < need; guard++) {
        for (e = SEC_LOG_SECTORS, o = SEC_LOG_SECTORS, n = 0, s = 0; s < SEC_LOG_SECTORS; s++) {
            if (s == m->head || SLG_KEPT(s))
                continue;
            if (!m->sorder[s]) {
                n++;
                if (e == SEC_LOG_SECTORS)
                    e = s;
            } else if (o == SEC_LOG_SECTORS || m->sorder[s] < m->sorder[o])
                o = s;
        }
        if (e == SEC_LOG_SECTORS)
            return 0;
        if (n >= 2u) {
            sm_open(m, e);
            continue;
        }
        if (o == SEC_LOG_SECTORS)
            return 0;
        sm_open(m, e);                                 /* compaction: the oldest's live records into the spare */
        m->fill += m->live[o];
        m->live[e] = m->live[o];
        m->live[o] = 0;
        for (i = 0; i < SLG_IX; i++)
            if (m->in[i] == o)
                m->in[i] = (uint8_t)e;
        m->sorder[o] = 0;
    }
    return sm_free(m) >= need;
}
/* a record of len bytes (0: a tombstone) for id (SLG_IDS: a new one) on the model: 1 it went in */
static int sm_put(slg_model_t *m, uint32_t id, uint32_t len)
{
    uint32_t need = SEC_ALIGN(SEC_HEAD + len);
    if (!len && SLG_KNOWN(id) && m->in[id] != 0xFFu) {  /* (a clear: its record dropped by a compaction, slg_make_room) */
        m->live[m->in[id]] -= m->sz[id];
        m->in[id] = 0xFFu;
    }
    if (!sm_room(m, need))
        return 0;
    if (SLG_KNOWN(id) && m->in[id] != 0xFFu) {         /* (its old record: dead now) */
        m->live[m->in[id]] -= m->sz[id];
        m->in[id] = 0xFFu;
    }
    if (SLG_KNOWN(id) && len)
        m->in[id] = (uint8_t)m->head, m->sz[id] = (uint16_t)need;
    if (len)
        m->live[m->head] += need;
    m->fill += need;
    return 1;
}
/* the reserve on the model: a record of the longest size for a new id (FELUCCA_PATTERNS: the playing scene stored
 * with four new patterns, each its own record); 1 it goes in */
static int sm_keep(slg_model_t *m)
{
#if FELUCCA_PATTERNS
    uint32_t k;
    for (k = 0; k < 4u; k++)
        if (!sm_put(m, SLG_IDS, PAT_REC_MAX))
            return 0;
    return sm_put(m, SLG_IDS, SCN_REC_MAX);
#else
    return sm_put(m, SLG_IDS, SEC_REC_MAX);
#endif
}
/* id := len bytes on the model, then the reserve: 1 both go in */
static int sm_reserve(slg_model_t *m, uint32_t id, uint32_t len) { return sm_put(m, id, len) && sm_keep(m); }

/* how full the area is, 0..100 % (the MEM gauge), and how many more sections of n bytes fit */
static uint32_t slg_used_pct(void) { return slg_live_bytes() * 100u / SEC_ROOM; }
/* how many more new records of n bytes the model m takes, the reserve kept after each, live bytes stored (and
 * waiting); counted on the model up to 64 (past that the byte count: room is not what runs out). m is used up (the
 * records put on it; its callers drop it after): one model of its own on the stack, the reserve's (the main stack's
 * deepest path, prj_mem > sec_mem > sm_more: sm_more held three copies of its own before, 6,876 B of 6,656 on synths, 2026-11-02) */
static uint32_t sm_more(slg_model_t *m, uint32_t n, uint32_t live)
{
    slg_model_t r;
    uint32_t room = SEC_ROOM - SEC_ALIGN(SEC_HEAD + SEC_REC_MAX), bytes, k, cap;   /* (the reserve) */
    n = n ? n : 1u;
    bytes = live >= room ? 0u : (room - live) / SEC_ALIGN(SEC_HEAD + n);
    cap = bytes < 64u ? bytes : 64u;
    for (k = 0; k < cap; k++) {
        if (!sm_put(m, SLG_IDS, n))                    /* (a put that fails ends the count: m is not read again) */
            break;
        r = *m;
        if (!sm_keep(&r))
            break;
    }
    return k == 64u ? bytes : k;
}
static uint32_t slg_more(uint32_t n)
{
    slg_model_t m;
    sm_init(&m);
    return sm_more(&m, n, slg_live_bytes());
}

/* section id := the record (len bytes; 0: cleared). 0 ok, 1 MEM FULL (another section would not leave the
 * reserve; the playing one, playing != 0, may use it), -1 flash */
static int slg_put(uint32_t id, const uint8_t *data, uint32_t len, int playing)
{
    uint32_t need = SEC_ALIGN(SEC_HEAD + len);
    if (!slg.up || !SLG_KNOWN(id))
        return -1;
    if (!len && !slg.at[id])
        return 0;                                      /* (empty and nothing stored: nothing to write) */
    if (len && !playing) {                             /* (the reserve, exactly: the longest record still goes in; */
        slg_model_t m;                                 /* clearing a section is always allowed) */
        sm_init(&m);
        if (!sm_reserve(&m, id, len))
            return 1;
    }
    {
        int rc = slg_make_room(need, len ? SLG_IDS : id);
        if (rc)
            return rc == -2 ? 1 : -1;                  /* (-2: the sectors' ends: MEM FULL as well) */
    }
    if (slg_append_raw(id, slg.seq++, data, len))
        return -1;
    slg.tomb[id >> 5] &= ~(1u << (id & 31u));          /* (written: no clear is pending any more) */
    return 0;
}
/* id cleared while playing (the user, 2026-10-20): it reads as none at once (slg_has, slg_get), the tombstone is
 * written when quiet (slg_tombs_write). A record put again meanwhile is written, and the clear is gone. 1: pending */
static int slg_clear_pending(uint32_t id)
{
    if (!slg.up || !SLG_KNOWN(id) || !slg.at[id] || !slg.alen[id])
        return 0;
    slg.tomb[id >> 5] |= 1u << (id & 31u);
    return 1;
}
static int slg_tombs_any(void)
{
    uint32_t i;
    for (i = 0; i < sizeof slg.tomb / sizeof slg.tomb[0]; i++)
        if (slg.tomb[i])
            return 1;
    return 0;
}
/* quiet: the pending clears into the log (a failed one stays pending, tried again) -> 0 all written */
static int slg_tombs_write(void)
{
    uint32_t id;
    int left = 0;
    for (id = 0; id < SLG_IX; id++)
        if (SLG_TOMB(id) && slg_put(id, 0, 0, 1))
            left = 1;
    return left;
}
/* section id -> buf (SEC_REC_MAX), -> its length; 0 none (empty), -1 unreadable */
static int slg_get(uint32_t id, uint8_t *buf)
{
    if (!SLG_KNOWN(id) || !slg.at[id] || !slg.alen[id] || SLG_TOMB(id))
        return 0;
    return st_read(slg_at(id) + SEC_HEAD, buf, slg.alen[id]) ? -1 : (int)slg.alen[id];
}
static int slg_has(uint32_t id) { return SLG_KNOWN(id) && slg.at[id] && slg.alen[id] && !SLG_TOMB(id); }
#if SLG_V2
/* the live pattern of saved id (24..87): its entry; it stands when it was made from the saved record there now (its base
 * stamp: the saved record's sequence number, 0 none), else it is stale (that record was saved, cleared or replaced since,
 * here or by another firmware) */
#define SLG_LVX(id) (SLG_LV0 + (id) - SEC_ID_PAT0)
static uint32_t slg_base_of(uint32_t id) { return slg_has(id) ? slg.aseq[id] : 0u; }
static int slg_live_ok(uint32_t id)
{
    uint32_t j = SLG_LVX(id), b;
    return slg_has(j) && slg.alen[j] >= 4u && !st_read(slg_at(j) + SEC_HEAD, &b, 4) && b == slg_base_of(id);
}
/* stopped, the open project: its stale live patterns cleared (a tombstone each; a failure is tried at the next open). The
 * live entries that stand stay; skip: a mask of slots whose saved record waits elsewhere (the arena: pat.c) */
static void slg_live_sweep(const uint8_t *skip)
{
    uint32_t i;
    for (i = 0; i < SLG_LV_N; i++)
        if (slg_has(SLG_LV0 + i) && !(skip && skip[i]) && !slg_live_ok(SEC_ID_PAT0 + i))
            (void)slg_put(SLG_LV0 + i, slg_buf, 0, 1);
}
#endif
#if SLG_V2
/* project p opened: the pending clears of the one before written, then the index holds p's records and the
 * device-wide ones (the area walked again; the sectors' order, the head and the sequence numbers stay). Stopped,
 * the arena written or dropped (sections.c); nothing is written for the opening itself. 0 ok, -1 flash */
static int slg_open_proj(uint32_t p)
{
    uint32_t s;
    if (p >= 16u && !(p == PROJ_HID && SLG_HID(p)))
        return -1;
    if (slg.up && slg.proj != SLG_PROJ_NONE && slg_tombs_write())
        return -1;
    slg.proj = (uint8_t)p;
    memset(slg.at, 0, sizeof slg.at);
    memset(slg.aseq, 0, sizeof slg.aseq);
    memset(slg.alen, 0, sizeof slg.alen);
    memset(slg.tomb, 0, sizeof slg.tomb);
    memset(slg.fliv, 0, sizeof slg.fliv);
    for (s = 0; s < SEC_LOG_SECTORS; s++)
        if (slg.sorder[s])
            (void)slg_walk(s, 1);
    return 0;
}

/* ---- a later firmware's ids (SLG_UNK: SLG_IDS..255) of a project: never indexed, so found by walking the area. A
 * project's DELETE clears them and its save as copies them (sections.c proj_tomb, proj_copy) as it does the ids it
 * knows; a compaction keeps them (slg_copy_foreign) */
#define SLG_NUNK (256u - SLG_IDS)
typedef struct {                                       /* (on the stack: kept narrow) */
    uint32_t at[SLG_NUNK];                             /* where (p, SLG_IDS + i)'s newest valid record is, 0 none */
    uint32_t seq[SLG_NUNK];                            /* its sequence number */
    uint16_t len[SLG_NUNK];                            /* its length (0: a clear) */
} slg_unk_t;
/* fn on every done record of project p with a later firmware's id (its offset, its head) */
static void slg_unk_walk(uint32_t p, void (*fn)(uint32_t off, const sec_rhead_t *h, void *c), void *c)
{
    uint32_t s, q;
    sec_rhead_t h;
    for (s = 0; s < SEC_LOG_SECTORS; s++) {
        if (!slg.sorder[s])
            continue;
        for (q = SEC_HEAD; q + SEC_HEAD <= SEC_SECT; q += SEC_ALIGN(SEC_HEAD + h.len)) {
            if (st_read(slg_off(s) + q, &h, sizeof h) || h.magic != SEC_RMAGIC || h.len > SEC_REC_MAX ||
                q + SEC_HEAD + h.len > SEC_SECT)
                break;                                 /* (the end, or a torn head: as slg_walk) */
            if (SLG_UNK(h.id) && h.proj == p && h.state == 0x00u)
                fn(slg_off(s) + q, &h, c);
        }
    }
}
static void slg_unk_newer(uint32_t off, const sec_rhead_t *h, void *c)
{
    slg_unk_t *u = (slg_unk_t *)c;
    uint32_t i = h->id - SLG_IDS;
    if ((!u->at[i] || h->seq > u->seq[i]) && (!h->len || !st_read(off + SEC_HEAD, slg_buf, h->len)) &&
        slg_rcrc(h, slg_buf) == h->crc)
        u->at[i] = off, u->seq[i] = h->seq, u->len[i] = h->len;
}
static void slg_unk_scan(uint32_t p, slg_unk_t *u)     /* project p's newest record of each later firmware's id */
{
    memset(u, 0, sizeof *u);
    slg_unk_walk(p, slg_unk_newer, u);
}
static void slg_unk_bury(uint32_t off, const sec_rhead_t *h, void *c)
{
    const slg_unk_t *u = (const slg_unk_t *)c;         /* (u: the clears just written) */
    uint32_t i = h->id - SLG_IDS;
    if (u->at[i] && h->len && h->dead == 0xFFu && h->seq < u->seq[i])
        slg_mark_dead(off);
}
/* every later firmware's id of project p cleared: a tombstone each, then each older record of its marked dead (a
 * compaction copies none of them again). 0 ok, -1 not all (MEM FULL, flash: the next clear tries again) */
static int slg_unk_clear(uint32_t p)
{
    slg_unk_t u, t;
    uint32_t i;
    int rc = 0;
    slg_unk_scan(p, &u);
    memset(&t, 0, sizeof t);
    for (i = 0; i < SLG_NUNK; i++) {
        if (!u.at[i] || !u.len[i])
            continue;
        if (slg_make_room(SEC_HEAD, SLG_IDS)) {
            rc = -1;
            continue;
        }
        t.at[i] = slg_off(slg.head) + slg.fill, t.seq[i] = slg.seq;
        if (slg_append_rawp(SLG_IDS + i, p, slg.seq++, slg_buf, 0))
            t.at[i] = 0, rc = -1;
    }
    slg_unk_walk(p, slg_unk_bury, &t);
    return rc;
}
/* project f's later firmware's records copied into project t (cleared before: slg_unk_clear), as they are but their
 * project and sequence number. 0 ok, 1 MEM FULL, -1 flash */
static int slg_unk_copy(uint32_t f, uint32_t t)
{
    slg_unk_t u;
    uint32_t i;
    int rc;
    slg_unk_scan(f, &u);
    for (i = 0; i < SLG_NUNK; i++) {
        if (!u.at[i] || !u.len[i])
            continue;
        if ((rc = slg_make_room(SEC_ALIGN(SEC_HEAD + u.len[i]), SLG_IDS)) != 0)
            return rc == -2 ? 1 : -1;
        slg_unk_scan(f, &u);                           /* (where it is now: a compaction moves records) */
        if (!u.at[i] || !u.len[i] || st_read(u.at[i] + SEC_HEAD, slg_buf, u.len[i]) ||
            slg_append_rawp(SLG_IDS + i, t, slg.seq++, slg_buf, u.len[i]))
            return -1;
    }
    return 0;
}
#endif
