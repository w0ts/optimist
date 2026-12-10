/* SPDX-License-Identifier: GPL-3.0-only */
/* The Digitone II's own scales (owner 2026-11-24: the Launchpad's scale follows the Digitone's, so it uses ITS list, in ITS order): 36 of them, index 0 Chromatic ("no
 * scale") .. 35. The index is the one the Digitone's live control uses (SCALE 50 reads it, SCALE SET 55 writes it). The intervals are stock OS 1.12's table as the
 * Digitone session read it (12-bit masks, bit k = the note k semitones above the root; read from the firmware's data, not measured on the unit). Pure, host-tested
 * (tests/test_lpscales.c). Names of their own (jls_dn2_*): a unit with a list of its own and a Digitone too (JLAPP_UNIT_RT) links both; jank's unit header
 * jank_lpscales.h gives them the core's names. */
#ifndef JANK_LPSCALES_DN2_H
#define JANK_LPSCALES_DN2_H
#include "jank_lpnote.h"

#define JLS_DN2_COUNT 36u

/* the places the page's relative-scale pad needs (major <-> natural / harmonic / melodic minor, the two pentatonics) */
enum jls_dn2_index {
    JLS_DN2_CHROMATIC = 0,
    JLS_DN2_MAJOR = 1,                     /* Ionian (Maj) */
    JLS_DN2_MINOR = 6,                     /* Aeolian (Min) */
    JLS_DN2_MINOR_PENTATONIC = 8,
    JLS_DN2_MAJOR_PENTATONIC = 9,
    JLS_DN2_MELODIC_MINOR = 10,
    JLS_DN2_HARMONIC_MINOR = 11
};

unsigned jls_dn2_count(void);
const struct jln_scale *jls_dn2_get(unsigned i);               /* NULL past the end */
int jls_dn2_index_of(const struct jln_scale *s);               /* its place in the list, -1 if it is not one of them */
unsigned jls_dn2_mask(unsigned i);                             /* the 12-bit interval mask of scale i (0 past the end) */
#if JLAPP_UNIT_RT
extern const struct jls_table jls_dn2_table;               /* the list as the core's object (struct jls_table, jank_lpunit.h) */
extern const struct jlunit jlunit_dn2;                     /* the Digitone II as a run-time unit: 16 tracks, the patterns page, no UNDO, Jank's Record ring, chords of 8 */
#endif
#endif
