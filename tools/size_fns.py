#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
# Ported from Felucca 1.0.1 (https://github.com/hugelton/Felucca, tools/size_fns.py at 20c275e,
# Leo Kuroshita) into SLOOP-plus: our file list, a definition finder for any return type, and a
# guard that never marks a function the sound code can reach (audio stays at -Os, in RAM where it is).
"""Build the main-loop code for size (build.py): the functions defined in SIZE_FILES get LLVM's
minsize (about -Oz) while everything else (the sound, render and ISR code, the flash and OTA code,
the main loop) keeps -Os. The JieLi clang 4 has no '#pragma clang attribute' and its minsize
attribute is an error on variables, so build.py compiles felucca.c to LLVM IR without the
optimizer, this script adds 'minsize' to those definitions, and the IR is then compiled at -Os
(without the edit, that round trip is byte-identical to compiling felucca.c directly).

Never marked, whatever file defines them: functions placed in RAM (a section attribute: HOT,
.ram_text; an engine's hot code, core.h FAST) and every function the audio side can reach through direct
calls, address references, or a global whose initializer holds the function (a function pointer table such as
an engine's, or seq_tick's pattern-switch hook). The audio side is the IRQ bodies (*_irq), the RAM code and every function defined in
AUDIO_FILES.

  size_fns.py IN.ll OUT.ll        mark and write OUT.ll
  size_fns.py --none IN.ll OUT.ll copy without marks (to check the round trip)
  size_fns.py --check             every firmware/src/*.c in one list (tests/run_tests.sh)"""
import re
import sys
from pathlib import Path

_ROOT = Path(__file__).resolve().parents[1]
SRC = _ROOT / "firmware" / "src"
# the UI, the stores, the editor and the console: main loop only
SIZE_FILES = ["ui/colors.c", "ui/splash.c", "storage/storage.c", "storage/upreset.c", "storage/project.c", "storage/autosave.c",
              "seq/arranger_scene.c", "drums/drum_kits.c", "engines/fm6/fm6_sysex.c", "io/editor/editor.c",
              "io/editor/ed_drums.c", "io/editor/ed_backup.c", "io/editor/ed_lite.c", "io/editor/ed_cz.c", "storage/nbank.c",
              "io/console.c", "io/console_run.c", "io/console_mem.c", "storage/sections/sec_log.c", "storage/sections/sections.c",
              "storage/sections/sec_codec.c", "io/editor/ed_dsend.c", "io/editor/ed_dsrc.c",
              "io/editor/ed_macro.c", "io/editor/ed_pages.c", "io/editor/ed_snap.c",
              "io/editor/ed_steps.c", "io/editor/ed_user.c", "core/bp_set.c",
              "ui/ph_blob.c", "ui/panel.c", "ui/lights.c", "storage/settings_word.c",
              "storage/miss.c", "seq/undo.c", "storage/drum_store.c", "storage/auto_proj.c",
              "storage/sections/stepx_log.c", "storage/sections/pat.c", "storage/snapshots/snapshots.c",
              "storage/snapshots/snap_store.c", "storage/sl24/sl24_guard.c", "storage/sl24/sl24_is.c",
              "io/editor/ed_sync9.c", "io/editor/ed_stepx.c", "io/editor/ed_pat.c", "io/editor/ed_fxs.c",
              "io/editor/ed_fxp.c", "io/editor/ed_dlan.c", "io/editor/ed_scrn.c", "io/editor/ed_song.c", "io/editor/ed_tools.c", "io/editor/ed_scrs.c",
              "io/editor/ed_fav.c", "io/editor/ed_scope.c", "io/editor/ed_mirror.c", "io/editor/ed_undo.c", "io/editor/ed_note.c", "io/editor/ed_solo.c", "io/editor/ed_steplane.c", "io/editor/ed_proj.c", "io/editor/ed_openprj.c", "io/editor/ed_uamx.c", "io/editor/ed_clip.c", "io/launchpad/lp_unit.c", "io/launchpad/launchpad.c", "io/editor/ed_comp.c",
              "fx/fx_slots.c", "fx/insfx/fxi.c", "fx/fx_arena.c", "core/arena_bufs.c", "core/feat_mem.c", "fx/rev_diag.c",
              "fx/fx_rec.c", "fx/fx_rec_log.c", "storage/dlfo_rec.c", "storage/sections/dlfo_rec_log.c", "seq/auto_lane.c", "core/model.c", "core/favorites.c", "storage/persist_rec.c", "storage/persist_ext.c", "drums/dsnd_desc.c",
              "ui/optimist/optimist.c", "ui/optimist/op_state.c", "ui/optimist/op_cells.c", "ui/optimist/op_screens.c",
              "ui/optimist/op_step.c", "ui/optimist/op_stepentry.c", "ui/optimist/op_project.c", "ui/optimist/op_bt.c", "ui/optimist/op_prjflow.c", "ui/optimist/op_sdcard.c", "ui/optimist/op_sdbrowse.c", "ui/optimist/op_speak.c", "ui/optimist/op_graph.c", "ui/optimist/op_chord.c", "ui/optimist/op_draw.c",
              "ui/optimist/op_stepdraw.c", "ui/optimist/op_input.c", "ui/optimist/op_keep.c", "ui/optimist/op_layers.c", "ui/optimist/op_nav.c",
              "ui/optimist/op_tempo.c", "ui/optimist/op_lanefx.c", "ui/optimist/op_song.c", "ui/optimist/op_combos.c", "ui/optimist/op_laydraw.c",
              "ui/optimist/op_mixer.c", "ui/optimist/op_mixdraw.c", "ui/optimist/op_scope.c",
              "ui/optimist/op_fm6.c", "ui/optimist/op_fm6draw.c", "ui/optimist/op_name.c", "ui/optimist/op_memlist.c", "ui/optimist/op_preset.c",
              "ui/optimist/op_global.c", "ui/optimist/op_walk.c", "ui/optimist/op_keys.c",
              "ui/optimist/op_effval.c", "ui/optimist/op_gldraw.c", "ui/optimist/op_credits.c", "ui/optimist/op_tools.c",
              "ui/optimist/op_help.c", "ui/optimist/op_fxmem.c", "ui/optimist/op_meters.c", "ui/optimist/op_top.c", "ui/optimist/op_edits.c", "ui/optimist/op_names.c", "ui/optimist/op_songtbl.c"]
# kept at -Os on purpose: boot and main loop, flash / OTA / USB, drawing primitives, libc, sound-side helpers,
# optional engines and effects (a new main-loop-only file goes in SIZE_FILES: --check, docs SLIM-CODE.md)
# (boot and the main loop stay at -Os: at minsize the main loop got slower and the emulator boot check saw a late
# half, the BLE start-up a link stop over its bound, perf/flash-survey 2026-10-15)
OS_FILES = ["system/main.c", "system/supply.c", "io/usb/usb.c", "io/midi/midi_rings.c", "io/usb/usb_audio_route.c",
            "io/usb/usb_audio.c", "storage/motion_flash.c", "display/lcd.c",
            "display/gfx.c", "system/libc.c", "system/bench.c", "system/bench_plaits.c", "system/simd_probe.c",
            "system/cpuguard.c",
            "ui/meters.c", "seq/motion.c", "core/macro.c", "fx/master_comp/master_comp.c",
            "seq/seq_midi.c", "drums/drum_sends.c", "drums/drum_mix.c", "seq/chance.c", "seq/qnt_seq.c", "fx/bassplus/bassplus.c", "fx/outcorr.c",
            "fx/spring/spring.c", "fx/reverb/reverb_alt.c", "fx/reverb/rev_type.c", "engines/acid/eng_acid.c",
            "engines/cz/eng_cz.c", "engines/cz/cz_native.c", "engines/phys/eng_phys.c", "engines/phys/phys_dsp.c",
            "engines/phys/phys_symp.c", "fx/reverb/rev_math.c", "fx/reverb/reverb_airwin.c",
            # BLE (FELUCCA_BLE): runs in the BLE interrupts, at -Os
            "ble/ble_prim.c", "ble/ble_aes.c", "ble/ble_ll.c",
            "ble/ble_stack.c", "ble/ble_hw_stub.c", "ble/ble_smp.c",
            # the DEVICES list (FELUCCA_BLE): the main loop's (the scan table, the one-device store, the menu's glue)
            "ble/ble_scan.c", "ble/ble_store.c", "io/midi/ble_none.c",
            # connecting out (BLE_CENTRAL): the BLE interrupts' (the central LL, driver, GATT client, SMP initiator) and the
            # main loop's (a pick, LAST and its search), at -Os as the rest of BLE
            "ble/ble_ll_central.c", "ble/ble_hw_wl82_central.c", "ble/ble_gattc.c", "ble/ble_central.c",
            "ble/ble_smp_init.c", "io/midi/ble_connect.c",
            # EXPERIMENTAL: the Bluetooth Classic stack (BT_AUDIO): its interrupts and the main loop's side
            "bt/bt_inq_con.c", "bt/bt_avrcp.c"]        # (bt/bt_afh.c: SIZE_FILES since round 6, measured)
# the pairing's arithmetic (P-192, SAFER+, SHA-256: bt_ssp.c, once per pairing, milliseconds either way): minsize
# (2026-10-22, measured on synth: see the flash-gains report)
SIZE_FILES += ["bt/bt_safer.c", "bt/bt_sha256.c", "bt/uECC.c", "bt/bt_ssp.c"]
# the firmware update session and the USB rescue (ota.c, recovery.c): a transfer's bytes and the rescue's loop, never the
# sound or the boot's timing (2026-10-23, -272 B on mots.config; usb.c measured too: -48 B, left at -Os)
SIZE_FILES += ["system/ota.c", "system/recovery.c", "system/devname.c"]   # (cpuguard.c measured too: 0 B, the sound side reaches all of it)
# the main-loop side of the BLE and Bluetooth Classic files (the DEVICES list, the scan, bond and connect glue, the
# radio's start-up, the A2DP stream's main-loop half: bti_poll, bp_print_rx, ble_midi_init, mir_blit ...): minsize;
# what their interrupts reach (the *_irq roots: the LL, the LMP, the baseband drivers) stays at -Os by the guard below
# (2026-10-23, -668 B on mots.config; ble_ll.c, ble_hw_wl82_central.c, ble_scan.c, ble_store.c and the rest stay listed above)
SIZE_FILES += ["bt/bt_afh.c", "bt/bta_mem.c", "ble/ble_hw_wl82.c", "bt/bt_inq.c", "io/midi/midi_ble.c", "ble/ble_vm.c", "felucca.c",
               "bt/bt_acl.c", "bt/bt_ltx.c", "bt/bt_l2cap.c", "bt/bt_audio.c", "bt/bt_page.c",
               "bt/bt_inq_core.c", "bt/bt_lmp.c", "bt/bt_sdps.c", "ble/ble_att.c", "ble/ble_host.c", "bt/bt_avdtp.c",
               "ble/ble_midi.c", "io/midi/ble_devices.c"]
# the SD card (SDCARD: storage/sd/; pff.c and fatfs/ their own units, listed so every source is)
SIZE_FILES += ["storage/sd/sdcard.c", "storage/sd/sd_mmc.c", "storage/sd/pff.c", "io/console_sd.c",
               "storage/sd/sd_diskio.c", "storage/sd/fatfs/ff.c", "storage/sd/fatfs/ffunicode.c",
               "storage/sd/sd_layout.c", "storage/sd/sd_hash.c", "storage/sd/sd_alloc.c", "storage/sd/sd_index.c",
               "storage/sd/sd_stream.c", "storage/sd/sd_stream_rc.c", "storage/sd/sd_slice.c", "storage/sd/sd_stream_plan.c",
               "storage/sd/sd_browse.c", "storage/sd/sd_save.c", "storage/sd/sd_rec.c", "storage/sd/sd_mode.c", "storage/sd/sd_mon.c", "storage/sd/sd_pvw.c", "ui/optimist/op_sdmon.c"]
# Wi-Fi + Link (WIFI_LINK, WIFI_AP)
# the Launchpad's core, jank's (third_party/jank, included by io/launchpad/launchpad.c): main loop only
SIZE_FILES += ["../../third_party/jank/" + f for f in ("jank_lpx.c", "jank_lpnote.c", "jank_lpscales.c", "jank_lpmix.c", "jank_lpstep.c",
                                                      "jank_lpclips.c", "jank_lpapp.c")]
SIZE_FILES += ["wifi/wifi_crypto.c", "wifi/wifi_sta.c", "wifi/wifi_ip.c", "wifi/wifi_link.c", "../../fm1base/link/link.c",   # (the Link peer is fm1-base's, included by io/console.c)
               "wifi/wifi_conn.c", "wifi/wifi_nets.c", "wifi/wifi_saved.c", "wifi/wifi_ap.c", "wifi/wifi_ap_dhcp.c", "wifi/wifi_apd.c",
               "io/editor/ed_wifi.c", "ui/optimist/op_wifi.c"]
# the sound side: what the audio ISR, the second core and the voices run (never minsize)
AUDIO_FILES = [  # (the A2DP stream's SBC encoder runs in the audio interrupt: bt_audio_feed, bt/bt_sbc.c and AOSP's bt/sbc/)
               "bt/bt_sbc.c", "bt/sbc/sbc_analysis.c", "bt/sbc/sbc_dct.c", "bt/sbc/sbc_dct_coeffs.c",
               "bt/sbc/sbc_enc_bit_alloc_mono.c", "bt/sbc/sbc_enc_bit_alloc_ste.c", "bt/sbc/sbc_enc_coeffs.c",
               "bt/sbc/sbc_encoder.c", "bt/sbc/sbc_packing.c",
               "engines/engines.c", "core/arena.c", "dsp/dsp.c", "engines/analog/eng_analog.c", "engines/analog/eng_analog2.c",
               "engines/digital/eng_digital.c", "engines/phase/eng_phase.c", "engines/lofi/eng_lofi.c",
               "engines/sample/eng_sample.c", "engines/formant/eng_formant.c", "engines/trio/eng_trio.c",
               "engines/drawbar/eng_drawbar.c", "engines/grain/eng_grain.c", "engines/grain/grain_card.c", "engines/super/eng_super.c",
               "engines/fm6/eng_fm6.c", "engines/slice/eng_slice.c", "engines/slice/slc_card.c", "drums/drums.c", "drums/drum_halves.c", "drums/lane_card.c", "drums/kit_card.c", "drums/x0x/x0x_card.c", "drums/synth/drum_synth.c", "drums/synth/drum_plaits.c",
               "drums/drum_edit.c", "drums/x0x/drum_x0x.c", "core/params.c", "core/voice.c", "fx/slicer/slicer.c", "fx/insfx/insfx.c", "fx/insfx/fxi_kern.c", "fx/insfx/gater.c", "fx/insfx/eq3.c", "fx/insfx/tapespit.c", "fx/insfx/xdly.c", "fx/insfx/fxi_send.c",
               "engines/juno/eng_juno.c", "engines/noise/eng_noise.c", "engines/drone/eng_drone.c", "engines/plaits/eng_plaits.c", "engines/clipper/eng_strings.c", "engines/clipper/eng_vps.c",
               "engines/clipper/eng_terrain.c", "engines/clipper/eng_wseq.c", "engines/clipper/eng_vector.c", "engines/sid/eng_sid.c", "engines/prophet/eng_prophet.c", "engines/clipper/eng_wave.c", "engines/cs80/eng_cs80.c", "engines/stretch/eng_stretch.c",
               "fx/fx.c", "fx/punch/punch.c", "system/dual.c", "core/audio.c", "seq/seq.c", "seq/arranger.c",
               "io/midi/midi_control.c", "io/midi/clock_sync.c", "io/midi/clock_out.c", "io/midi/midi_uart.c",
               "io/usb/usb_audio_stream.c", "seq/seq24.c", "seq/ednote.c", "seq/auto.c", "seq/auto_slot.c", "seq/auto_base.c", "drums/lane_play.c", "seq/seq_mute.c", "seq/lane_fx.c",
               "seq/gen.c",
               # the examples of CONTRIBUTING.md (EX_SQUARE, EX_GAIN, EX_NOTEGEN): the sound side, as what they show how to add
               "engines/square/eng_square.c", "fx/insfx/exgain.c", "seq/gen_ex.c"]
# X0X's float units: units of their own (tools/build.py), outside the unity build and these lists
FLOAT_UNITS = ("drums/x0x/drum808.c", "drums/x0x/drum909.c", "drums/x0x/x0x_drums.c", "engines/acid/acid_dsp.c",
               "engines/acid/bass303.c",
               # ANALOG 2's filter models and PROPHET's voice: float units of their own too (tools/build.py a2m.o, p5.o)
               "engines/analog/a2_models.c", "engines/prophet/p5_dsp.c")
SKIP = {"if", "for", "while", "switch", "return", "sizeof", "typedef", "else", "do", "case"}
DEF = re.compile(r"^(?!#)[A-Za-z_][\w \t*]*?\b([A-Za-z_]\w*)\s*\(", re.M)
IR_DEF = re.compile(r"^(define [^\n]*?@\"?([\w.]+)\"?\([^\n]*\)(?: unnamed_addr| local_unnamed_addr)?)( #\d+[^\n]*\{)$",
                    re.M)
IR_REF = re.compile(r"@\"?([\w.]+)\"?")


def definitions(text):
    """names of the functions text defines (a signature at column 0 whose ')' is followed by '{')"""
    names = []
    text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)        # comments (none hold code)
    text = re.sub(r"\b__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)", " ", text)   # 'static __attribute__((noinline)) int f('
    for m in DEF.finditer(text):
        if m.group(1) in SKIP or re.match(r"(typedef|return)\b", m.group(0)):
            continue
        i, depth = m.end() - 1, 0
        while i < len(text):
            depth += {"(": 1, ")": -1}.get(text[i], 0)
            i += 1
            if depth == 0:
                break
        rest = re.sub(r"^(__attribute__\s*\(\(.*?\)\)\s*)+", "", text[i:i + 200].lstrip())
        if rest.startswith("{"):
            names.append(m.group(1))
    return names


def names_in(files):
    names = set()
    for f in files:
        p = SRC / f
        if p.exists():
            names.update(definitions(p.read_text()))
    return names


def ir_functions(ir):
    """{name: (define line, body text)} for every function the IR defines"""
    funcs = {}
    for m in re.finditer(r"^define [^\n]*?@\"?([\w.]+)\"?\([^\n]*\{\n(.*?)^\}", ir, re.M | re.S):
        funcs[m.group(1)] = (m.group(0).split("\n", 1)[0], m.group(2))
    return funcs


IR_GLOBAL = re.compile(r"^@\"?([\w.]+)\"? = [^\n]*$", re.M)


def ir_globals(ir):
    """{name: initializer text} for every global variable the IR defines (one line each)"""
    return {m.group(1): m.group(0).split("=", 1)[1] for m in IR_GLOBAL.finditer(ir)}


# main-loop code the sound side reaches only at a transport event or from a UI helper that lives in an audio file
# (2026-10-23): a song step (arrangement_apply: the project's FX and automation stores decoded), PLAY (song_backup:
# the project captured), a note recorded (undo_mark), a pattern switch (pat_switch_isr), the pairing's hashes in the
# BT RX interrupt (the user chose minsize for bt_ssp.c), and the descriptor helpers page_desc / dsnd_desc_fn (params.c,
# drums) call. None runs per sample: they and what only they reach are built for size (the reach stops here);
# measured on mots.config 2026-10-23 (see the flash-gains report). A per-sample path must never be cut.
MAIN_CUT = {"arrangement_apply", "song_backup", "undo_mark", "pat_switch_isr", "bt_sha256_add", "bt_sha256_done",
            "bt_sha256_init", "fxs_desc", "op_dsnd_desc", "lin_desc", "fxs_send_d", "ui_say", "ins_amt", "fxs_card",
            "bps_desc",
            "song_restore"}   # (STOP in song mode: the loop you were making back, proj_apply and the stores' decoders with it:
                              #  -480 B on mots.config 2026-10-23; song_backup's mirror)


def audio_reach(funcs, audio_names, globs=None):
    """every IR function the sound side can reach: direct calls, address references, and the functions a
    reached global's initializer holds (an engine's table of render / note functions, a dispatch table); the
    reach stops at MAIN_CUT (those are not reached)"""
    globs = globs or {}
    roots = {n for n, (head, _) in funcs.items()
             if n.endswith("_irq") or n in audio_names or re.search(r'section "\.(?:ram|ovl\.|ovx\.)', head)}
    seen, todo = set(roots), list(roots)
    while todo:
        n = todo.pop()
        for ref in IR_REF.findall(funcs[n][1] if n in funcs else globs[n]):
            if (ref in funcs or ref in globs) and ref not in seen and ref not in MAIN_CUT:
                seen.add(ref)
                todo.append(ref)
    return seen


# the sound side's files hold main-loop code too: params.c's page descriptors and value formatting, seq.c's step edits,
# auto.c's clears, the drums' and engines' UI helpers. A function of theirs that no interrupt root (the *_irq bodies, the
# RAM code: the ISRs, the second core) reaches through the static graph above runs in the main loop only: built for size
# as if it were in SIZE_FILES, and it is no root of the reach (what only it reaches follows). The files whose speed
# matters whole stay out: boot and the main loop, flash, USB, MIDI, the display, the stores, the radios
SIDE_OUT = ("system/", "io/usb/", "io/midi/", "storage/", "display/", "ble/", "bt/")


def main_loop_side(funcs, globs):
    """the functions of AUDIO_FILES / OS_FILES (but SIDE_OUT's) that no interrupt / RAM root reaches"""
    roots = {n for n, (head, _) in funcs.items() if n.endswith("_irq") or re.search(r'section "\.(?:ram|ovl\.|ovx\.)', head)}
    seen, todo = set(roots), list(roots)
    while todo:
        n = todo.pop()
        for ref in IR_REF.findall(funcs[n][1] if n in funcs else globs[n]):
            if (ref in funcs or ref in globs) and ref not in seen:
                seen.add(ref)
                todo.append(ref)
    names = names_in([f for f in AUDIO_FILES + OS_FILES if not f.startswith(SIDE_OUT)])
    return {n for n in names if n in funcs and n not in seen}


def check():
    """every firmware/src/*.c in exactly one list: a new main-loop file left out costs flash unseen"""
    lists = SIZE_FILES + AUDIO_FILES + OS_FILES
    have = sorted(p.relative_to(SRC).as_posix() for p in SRC.rglob("*.c")
                  if p.relative_to(SRC).as_posix() not in FLOAT_UNITS)
    bad = [f"{f}: in no list (SIZE_FILES for main-loop code)" for f in have if f not in lists]
    bad += [f"{f}: in two lists" for f in sorted(set(lists)) if lists.count(f) > 1]
    bad += [f"{f}: listed, not in firmware/src" for f in sorted(set(lists)) if f not in have and not (f.startswith("../") and (SRC / f).exists())]
    print("\n".join(bad) or f"size: {len(have)} sources, each in one list")
    return 1 if bad else 0


def main(argv):
    if argv == ["--check"]:
        return check()
    none = argv[:1] == ["--none"]
    src, dst = argv[1:3] if none else argv[0:2]
    ir = Path(src).read_text()
    if none:
        Path(dst).write_text(ir)
        print("size: IR round trip only (no function marked)")
        return 0
    funcs = ir_functions(ir)
    globs = ir_globals(ir)
    side = main_loop_side(funcs, globs)
    want = names_in(SIZE_FILES) | side
    keep = audio_reach(funcs, names_in(AUDIO_FILES) - side, globs)
    held = sorted(n for n in want if n in keep and n in funcs)
    hit = set()

    # a function built for size that -Os code calls (the main loop, the boot, USB) is noinline too: inlined there it is
    # built at -Os as its caller (-2.1 KB of flash on the synth profile, -2.6 KB on user-default, 2026-10-17)
    minsz = {n for n in want if n in funcs and n not in keep}
    bound = set()
    for n, (_, body) in funcs.items():
        if n not in minsz:
            bound.update(r for r in IR_REF.findall(body) if r in minsz)

    def mark(m):
        name = m.group(2)
        if name not in want or name in keep:
            return m.group(0)
        hit.add(name)
        return m.group(1) + (" minsize noinline" if name in bound else " minsize") + m.group(3)
    Path(dst).write_text(IR_DEF.sub(mark, ir))
    print(f"size: {len(hit)} main-loop functions built for size "
          f"({len(held)} kept at -Os: the sound side reaches them; {len(want - set(funcs))} not in this build; "
          f"{len(bound & hit)} noinline: -Os code calls them; {len(side & hit)} the sound side's files' main-loop functions)")
    if held:
        print("size: kept at -Os: " + " ".join(held))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
