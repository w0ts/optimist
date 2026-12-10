/* SPDX-License-Identifier: GPL-3.0-only */
/* The Digitone II's scale list (jank_lpscales_dn2.h). */
#include "jank_lpscales_dn2.h"
#if JLAPP_UNIT_RT
#include "jank_lpapp.h"                   /* (JLAPP_TRACK_ROWS, JDL_CHORD_NOTES) */
#endif

struct jls_dn2_entry {
    const char *name;
    uint16_t mask;                     /* bit k: the note k semitones above the root */
};

/* names and masks as the Digitone session sent them (live-control SCALE, stock OS 1.12) */
static const struct jls_dn2_entry DN2_ENTRIES[JLS_DN2_COUNT] = {
    {"Chromatic", 0xFFF},      {"Ionian (Maj)", 0xAB5},    {"Dorian", 0x6AD},         {"Phrygian", 0x5AB},     {"Lydian", 0xAD5},         {"Mixolydian", 0x6B5},
    {"Aeolian (Min)", 0x5AD},  {"Locrian", 0x56B},         {"Pentaton. Min", 0x4A9},  {"Pentaton. Maj", 0x295}, {"Melodic Minor", 0xAAD},  {"Harmonic Min", 0x9AD},
    {"Whole Tone", 0x555},     {"Blues", 0x4E9},           {"Combo Minor", 0xDAD},    {"Persian", 0x973},      {"Iwato", 0x463},          {"In-Sen", 0x4A3},
    {"Hirajoshi", 0x18D},      {"Pelog", 0x18B},           {"Phrygian Dom", 0x5B3},   {"Whole-Half Dim", 0xB6D}, {"Half-Whole Dim", 0x6DB}, {"Spanish", 0x57B},
    {"Major Locrian", 0x575},  {"Super Locrian", 0x55B},   {"Dorian B2", 0x6AB},      {"Lydian Aug", 0xB55},   {"Lydian Dom", 0x6D5},     {"Dbl Harm Maj", 0x9B3},
    {"Lydian #2 #6", 0xCD9},   {"Ultraphrygian", 0x39B},   {"Hungarian Min", 0x9CD},  {"Oriental", 0x673},     {"Ionian #2 #5", 0xB39},   {"Locr. bb3 bb7", 0x367},
};

/* the layout code wants the intervals as a list: built from the masks the first time one is asked for (one task uses the list) */
static struct jln_scale DN2_LIST[JLS_DN2_COUNT];
static uint8_t s_dn2_built;

static void dn2_build(void)
{
    for (unsigned i = 0; i < JLS_DN2_COUNT; i++) {
        struct jln_scale *s = &DN2_LIST[i];
        s->name = DN2_ENTRIES[i].name;
        s->n = 0;
        for (unsigned k = 0; k < 12u; k++)
            if ((DN2_ENTRIES[i].mask >> k) & 1u)
                s->iv[s->n++] = (uint8_t)k;
    }
    s_dn2_built = 1;
}

unsigned jls_dn2_count(void) { return JLS_DN2_COUNT; }

const struct jln_scale *jls_dn2_get(unsigned i)
{
    if (!s_dn2_built)
        dn2_build();
    return i < JLS_DN2_COUNT ? &DN2_LIST[i] : (const struct jln_scale *)0;
}

int jls_dn2_index_of(const struct jln_scale *s)
{
    if (!s_dn2_built)
        dn2_build();
    if (s >= DN2_LIST && s < DN2_LIST + JLS_DN2_COUNT)
        return (int)(s - DN2_LIST);
    return -1;
}

unsigned jls_dn2_mask(unsigned i) { return i < JLS_DN2_COUNT ? DN2_ENTRIES[i].mask : 0u; }

#if JLAPP_UNIT_RT
const struct jls_table jls_dn2_table = {jls_dn2_get, jls_dn2_index_of, JLS_DN2_COUNT, JLS_DN2_MAJOR, JLS_DN2_MINOR, JLS_DN2_MINOR_PENTATONIC, JLS_DN2_MAJOR_PENTATONIC,
                                        JLS_DN2_MELODIC_MINOR, JLS_DN2_HARMONIC_MINOR};

#define DN2_TRACKS 16u
#define DN2_CHORD_MAX 8u
_Static_assert((DN2_TRACKS + 7u) / 8u == JLAPP_TRACK_ROWS && DN2_TRACKS <= JLN_TRACKS, "the Digitone's tracks: two rows of track pads");
_Static_assert(DN2_CHORD_MAX <= JDL_CHORD_NOTES, "the Digitone's chords: at most JDL_CHORD_NOTES");
const struct jlunit jlunit_dn2 = {DN2_TRACKS, 0, 0, 0, DN2_CHORD_MAX, &jls_dn2_table};
#endif
