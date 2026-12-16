// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments

// The web pages' JavaScript checked in Node alone: no browser and no FM-1. From the repo root run
//     node site/test_web.mjs
// What it covers:
//   editor.html  the code between wire-section:begin and wire-section:end driven against the page's own mock device: the v1
//                commands, the user bank and the librarian, library files, live pushes, the fallback for older
//                firmware, the v3 tracks and the mixer; then the tab layout and the (English) strings,
//                plus the user-sample path compared byte for byte with tools/sampleio.py
//   fm1pkg.js    productOf and logicalImage on build/felucca.fwsc (only when that build exists)
//   fm1ota.js    one whole install, and a cable pulled mid-write, against a simulated FM-1
import vm from "node:vm";
import * as os from "node:os";
import * as nodeUrl from "node:url";
import * as nodePath from "node:path";
import * as crypto from "node:crypto";
import * as cp from "node:child_process";
import * as fs from "node:fs";
import { logicalImage, productOf } from "./fm1base/fm1pkg.js";
import { OPT_FAST_HELLO, optParseFast, optSectorTable } from "./fm1ota_optimist.js";
import { pack7 as otaPack7 } from "./fm1base/fm1ota.js";
import { OFFICIAL_LOADER, OUR_LOADER, OptimistUpdater, STOCK_BANKS_SIZE, STOCK_V15_SHA256, stockBanks, validateStockPackage } from "./fm1ota_optimist.js";
import { FakeFM1, fakePackage } from "./installer/mock_fm1.js";
import * as INST from "./installer/installer.js";
import { findButton } from "./sim/buttons.js";

const { join } = nodePath, { tmpdir } = os, { createHash } = crypto, { execFileSync } = cp, { existsSync, mkdtempSync, readFileSync, writeFileSync } = fs;
const HERE = nodeUrl.fileURLToPath(new URL("./", import.meta.url));   /* site/, with its trailing slash */
const PYTHON = process.env.PYTHON || (process.platform !== "win32" ? "python3" : "python");
/* run a Python snippet with arguments; its stdout as a Buffer (big enough for a firmware image) */
const py = (code, ...args) => execFileSync(PYTHON, ["-c", code, ...args], { maxBuffer: 64 * 1024 * 1024 });
/* element-wise equality of two arrays (or typed arrays) */
const eq = (x, y) => x.length === y.length && x.every((item, k) => item === y[k]);
let failed = 0;   /* how many checks failed: the exit code */
/* one check: its text padded to a column, then ok / FAIL; a FAIL counts */
function ok(pass, label) {
  console.log(`${label.padEnd(64)} ${pass ? "ok" : "FAIL"}`);
  if (!pass) failed += 1;
}

/* ===== the editor's protocol code, lifted out of the page and run in a sandbox ===== */
const html = readFileSync(HERE + "editor.html", "utf8");
const PROTO_FROM = html.indexOf("/*wire-section:begin*/"), PROTO_TO = html.indexOf("/*wire-section:end*/");
const proto = html.slice(PROTO_FROM, PROTO_TO);
const E = vm.runInNewContext(`${proto}
;({ CMD, SMP, frame, unframe, parse, req, FrameLink, makeMockDevice, buildSlot, parseWav, resample, normalize, rootFromName,
   CHOP, chopNovelty, chopHits, chopSnap, chopGrid, chopEqual, chopList, chopPick, chopFit, chopZones, wavFile, zipStore, crc32,
   UP, bank, capturePatch, auditionPatch, startWatch, libraryFile, readLibraryFile, paramKeys, remapParams, lfoSlotsFromDepths, patternFromSteps, stepsFromPattern, upName, GEN_TYPES,
   mixer, GM_DRUM, drumName, parseNotes, formatValue, F, lratePos, lrateVal, DRUM_LANES, LV_NAMES, emptyDrum,
   readDX7File, parseDX7Sysex, dx7Checksum, dx7Message, cleanPatch, dx7ForDevice, dx7Init, dx7Name, FM6, CZ, czSyx, czRead, packDX7, unpackDX7, upfm6,
   DL, refBytes, refFrom, laneFrom, laneBytes, lanesFrom, lanesBytes, kitFrom, kitBytes, kitFile, readKitFile, kitSlots, emptyLane,
   emptySnd, sndBytes, sndFrom, BK, bkListAll, bkCheckAll, backupFile, readBackupFile, bkPlan, bkReport, bkSlotParts, crc32,
   SN, snInfo, snapFile, readSnapFile, snAreaStreams, snReadAll, snWriteAll, snSections, b64dec, b64enc,
   DRUM_KIT_NAMES, SRC_KIND, KIND_TAG, srcFallback, readDrumSources, srcGroups, laneKind, laneShowGuess, readDrumShow, laneEdited,
   auditionChannel, auditionMsgs, kitStartFactory, knobValue, readDevicePages, soundLayout, FAM, X0X_VOICES, REV_ALGOS, revTypes, revName, readReverbType, readMidiSettings,
   WATCH, watchCaps, PARAMS_GLOBAL,
   openMidi, findPorts, fm1Units, unitKey, wantsReconnect, isFM1Name, syncState, ROLL, rollRest, rollNotes, noteSpan, rollAdd, rollRemove, rollToggle, rollSetLength, rollSetNote, rollSetStep, rollChanged, rollGrid, rollLen, DRUM_PAGE, drumPages, drumPageRange, COLORS, engineColor, kindColor, contrast, textOn, MASTER_FX, MASTER_BUS, fxInline, FX_INLINE_MAX, NAV, SCREENS, navOpen, navClose, navKey, navScreen, navDepth, KEYS, KEY_FIXED, LANE_KEYS, keyFor, keyLabel, keyPlan, stepxBuilt, PAT, patSlotView, patUsers,
   PATREC, patRecParse, patRecBuild, patRawEmpty, patStepFrom, patStepRaw, patDrumFrom, patDrumRaw, patReadAll, patWriteAll,
   FXT, FXT_NAMES, fxsLoad, fxType, fxSlotAmt, readFx, keptIds, sectionsShown, AUTO, autoLane, SetGate,
   FXP, FXP_TABLE, SCRN_TABLE, SCRS_TABLE, EQ_FL_HZ, EQ_FH_HZ, fxpClass, fxpName, fxpTypeName, fxpAllows, fxpFmt, readFxpOwner, readFxpSlot, panelKey, panelKeyName, navParse, navTracksParse, navBar, navKnobs, navKnobAt, MNAV, PJF, pjfPack, pjfUnpack, pjLibMake, pjLibMem, pjSwap, WIFI, wifiCheck, wifiApCheck, wifiApDefaultKey, wifiIsAp, wifiBusy, wifiText, pack7, unpack7, btInfoOk })`,
{ setTimeout, clearTimeout, setInterval, clearInterval, console, TextEncoder, TextDecoder });

const editorMock = async () => {
  const dev = E.makeMockDevice();
  const port = { in: dev.access.inputs.values().next().value, out: dev.access.outputs.values().next().value };
  const link = new E.FrameLink((bytes) => port.out.send(bytes), { timeout: 300 });
  port.in.onmidimessage = (msg) => link.receive(msg.data);
  const rq = (req, opts) => link.request(req, opts);
  const C = E.CMD, P = E.parse, R = E.req;
  const info = P[C.INFO](await rq(R.info()));
  ok(info.nengines === 10 && info.engines[9] === "FM6" && info.engines[5] === "VOICE" && info.engines[6] === "TRIO" && info.engines[7] === "WHEEL" && info.engines[8] === "GRAIN" && !info.engines.includes("SUPER") && info.pcount === 75 && info.pe0 === 67 && info.engines[4] === "SAMPLE",
    "editor: INFO lists the 10 engines and the parameter counts");
  const descOf = async (id) => P[C.DESC](await rq(R.desc(0, id)));
  let labelled = 0;
  for (let id = 0; id < info.pcount; id++) labelled += (await descOf(id)).label ? 1 : 0;
  ok(labelled === info.pcount, "editor: DESC for every parameter");
  {
    /* SLICER = ids 45..48 (core.h P_SLCR..P_SLDEPTH, right before P_E0). The mock must describe them as params.c
       does, and loading a factory preset switches the slicer off (ui.c apply_preset_to) */
    const pc = readFileSync(join(HERE, "../firmware/src/core/params.c"), "utf8");
    const sd = [];   /* DESC of the four ids, in order */
    for (const id of [45, 46, 47, 48]) sd.push(await descOf(id));
    ok([sd[0].label, sd[1].label, sd[2].label, sd[3].label].join() === "SLCR,PAT,RATE,DEPTH" && String(sd[0].names) === "OFF,GATE,STUT"
      && sd[2].names.join() === (pc.match(/N_DUR\[DUR_N\] = \{([^}]*)\}/) || ["", ""])[1].replace(/[\s"]/g, "") && sd[2].def === 16 && sd[1].min === 1 && sd[1].max === 16 && sd[3].def === 127
      && [/\[P_SLCR\] = PE\("SLCR", N_SLCR, 0\)/, /\[P_SLPAT\] = PD\("PAT", F_INT, 1, 16, 1\)/].every((re) => re.test(pc))
      && /\[P_SLRATE\] = PE\("RATE", N_SLDIV, DUR_DEF_16\)/.test(pc) && /\[P_SLDEPTH\] = PD\("DEPTH", F_PCT, 0, 127, 127\)/.test(pc)
      && /#define N_SLDIV N_DUR/.test(pc),   /* (the note values, 03b676ad) */
      "editor: SLICER ids 45..48 as params.c describes them (mock == params.c)");
    const dumpNow = async () => P[C.DUMP](await rq(R.dump()), info);
    for (const [id, v] of [[45, 2], [46, 7]]) await rq(R.set(0, id, v));
    const before = await dumpNow();
    await rq(R.preset(0, 1));
    const after = await dumpNow();
    ok([before.p[45], before.p[46], after.p[45], after.p[46]].join() === "2,7,0,1", "editor: a factory preset turns the SLICER off");
  }
  const scl = await descOf(26);
  const SCALES = "CHR MAJ MIN DOR MIX PEN MPEN HARM PHRY LYD LOC MEL BLUES WHOLE DIMHW DIMWH".split(" ");
  ok(scl.label === "SCL" && scl.max === SCALES.length - 1 && eq(scl.names, SCALES), "editor: all 16 scale names exposed");
  ok(P[C.SET](await rq(R.set(0, scl.id, 15))).value === 15, "editor: new scale selection is not clamped to the old range");
  const all = P[C.DUMP](await rq(R.dump()), info);
  ok(all.p.length === info.pcount && all.g.length === info.gcount, "editor: DUMP");
  ok(P[C.SET](await rq(R.set(0, 3, 500))).value === 127, "editor: SET clamps to the range");
  const step = P[C.STEP_SET](await rq(R.stepSet(5, { n: 2, notes: [60, 64], time: 0, flags: 1, vel: 100 })));
  ok(step.n === 2 && step.notes[1] === 64 && step.vel === 100, "editor: STEP_SET");
  ok(P[C.PROJECT](await rq(R.project(1, 2), { timeout: 4000, retries: 0 })).used === 1, "editor: PROJECT save");
  /* the user-sample upload, the same frames sampleUpload() sends: BEGIN, WRITE x n (256 B each), END */
  const tone = new Int16Array(3000).map((_, k) => Math.round(8000 * Math.sin(k / 7)));
  const slot = E.buildSlot("test", [{ s: tone, root: 60 }]);
  let rc = P[C.SMP_BEGIN](await rq(R.smpBegin(1), { timeout: 1000, retries: 0 })).rc;
  for (let at = 0; !rc && at < slot.data.length; at += 256) {
    const chunk = slot.data.subarray(at, at + 256);
    rc = P[C.SMP_WRITE](await rq(R.smpWrite(1, E.SMP.DATA_OFF + at, chunk), { timeout: 1000 })).rc;
  }
  if (!rc) rc = P[C.SMP_END](await rq(R.smpEnd(1, slot.hdr), { timeout: 2000, retries: 0 })).rc;
  const slots = P[C.SMP_INFO](await rq(R.smpInfo())).slots;
  ok(rc === 0 && slots[1].zones === 1 && slots[1].name === "TEST", "editor: sample upload (CRC checked by the mock)");
  /* a silent device: every try times out, then the request rejects */
  const mute = new E.FrameLink(() => {}, { timeout: 30 });
  const why = await mute.request(R.info(), { retries: 1 }).then(() => "", (e) => e.message);
  ok(why.startsWith("timeout"), "editor: no reply -> timeout after the retries");
  link.close();   /* the mock's timers stop with it */
  dev.stop();
};

/* ============ protocol v2: the librarian and the live pushes ============ */
const sleep = (ms) => new Promise((wake) => setTimeout(wake, ms));
const settle = () => sleep(10);   /* long enough for the mock's pushes to arrive */
const js = JSON.stringify;
/* a mock device wired to a FrameLink; `sent` counts the frames per command byte, `ev` collects timeouts, unknown frames, pushes */
function attachMock(opt, linkOpt = {}) {   /* opt: the mock's options, linkOpt: the Link's */
  const m = E.makeMockDevice(Object.assign({ auto: false }, opt));
  const toDev = m.access.outputs.values().next().value, fromDev = m.access.inputs.values().next().value;
  const sent = {};
  const ev = { timeouts: 0, unknown: [], pushes: [] };
  const send = (frame) => { sent[frame[4]] = 1 + (sent[frame[4]] ?? 0); toDev.send(frame); };
  const link = new E.FrameLink(send, {
    timeout: 300,
    onTimeout: () => { ev.timeouts += 1; },
    onUnknown: (f) => { ev.unknown.push(f); },
    onPush: (f) => { ev.pushes.push({ ...f, pending: link.cur?.cmd ?? 0 }); },
    ...linkOpt,
  });
  fromDev.onmidimessage = (msg) => link.receive(msg.data);
  const teardown = () => { link.close(); m.stop(); };
  return { m, link, rq: (r, o) => link.request(r, o), sent, ev, teardown };
}
/* INFO through a request function: the parsed reply */
const infoOf = async (request) => E.parse[E.CMD.INFO](await request(E.req.info()));
const emptyStep = { vel: 0, flags: 0, time: 2, notes: [0, 0, 0, 0], n: 0 };

const editorLibrarian = async () => {
  const { m, rq, teardown } = attachMock();
  const C = E.CMD, P = E.parse, R = E.req, B = E.bank;
  const info = P[C.INFO](await rq(R.info()));
  const pdesc = await (async () => { const all = []; for (let id = 0; id < info.pcount; id++) all.push(P[C.DESC](await rq(R.desc(0, id)))); return all; })();
  const keys = E.paramKeys(pdesc, info.pe0, info.pcount);   /* one unique key per parameter */
  ok(keys[6] === "PIT" && keys[13] === "DST A" && keys[14] === "AMT A" && keys[info.pe0] === "E0" && new Set(keys).size === keys.length, "librarian: parameter keys unique (label#n, E0..E7)");
  {   /* firmware 2026-10-14: ENV DEST PIT is DROP: the same key */
    const pd2 = pdesc.map((d, i) => (i === 6 && d ? { ...d, label: "DROP" } : d));
    const k2 = E.paramKeys(pd2, info.pe0, info.pcount);
    ok(k2.every((k, i) => k === keys[i]), "librarian: DROP (ENV DEST PIT renamed) keeps the key PIT, every key the same");
  }
  {   /* LFO DEST's depths of before (a file from before 2026-10: PIT#2 FLT#2 SHP#2 AMP) -> its two slots */
    const old = keys.slice();
    old[13] = "PIT#2", old[14] = "FLT#2", old[15] = "SHP#2", old[16] = "AMP";
    const vals = old.map((k, i) => ({ "PIT#2": 10, "FLT#2": -30, "SHP#2": 20, "AMP": 50 })[k] ?? 0);
    const p = E.remapParams(vals, old, keys);
    ok(p[13] === 2 && p[14] === -60 && p[15] === 4 && p[16] === 50 && E.lfoSlotsFromDepths([0, 0, 0, 0]).join() === "0,0,0,0" &&
       E.lfoSlotsFromDepths([5, 5, 5, 5]).join() === "1,10,2,10",
      "library: a file of before's LFO depths -> DEST A FLT -60, DEST B AMP 50 (the two of the most weight, AMP's at half)");
  }

  const dumpNow = async () => P[C.DUMP](await rq(R.dump()), info);
  const stepsNow = async (n) => { const out = []; for (let k = 0; k < n; k++) out.push(P[C.STEP_GET](await rq(R.stepGet(k)))); return out; };
  const clearSeq = async () => { for (let k = 0; k < info.nstep; k++) await rq(R.stepSet(k, emptyStep)); };

  const list = await B.list(rq);
  ok(list.total === 32 && list.slots.length === 32 && list.slots[1].used && list.slots[1].name === "GLASS BELL"
    && !list.slots[3].used && list.slots[31].slot === 31, "librarian: UP_LIST, 32 slots in 2 frames");

  const { patch: cap } = await E.capturePatch(rq, info, "acid test");
  const firstStep = cap.pattern?.[0] ?? [];
  ok(cap.engine === 0 && cap.p.length === info.pcount && !!cap.pattern && firstStep[0] === 45 && firstStep[1] === 1,
    "librarian: a capture is the DUMP plus the first 16 steps");
  let rc = await B.put(rq, 10, cap);
  const g = await B.get(rq, info, 10);
  const sameSound = (x, y) => x.engine === y.engine && eq(x.p, y.p);
  ok(rc === 0 && g.used && g.name === "acid test" && sameSound(g, cap) && g.engine === 0 && js(g.pattern) === js(cap.pattern),
    "librarian: UP_PUT then UP_GET gives the same patch back");
  const pastEnd = await rq(R.upPut(60, cap), { timeout: 2500, retries: 0 });
  ok(P[C.UP_PUT](pastEnd).rc === 1, "librarian: UP_PUT to a slot past the bank -> rc 1");
  ok([["", "PATCH"], ["abcdefghijklmnop", "abcdefghijkl"], ["Bäss", "Bss"]].every(([raw, want]) => E.upName(raw) === want),
    "librarian: device names (ASCII, 1..12)");

  await rq(R.set(0, 1, 33));
  rc = await B.store(rq, 11, "STORED");
  const stored = await B.get(rq, info, 11), live = await dumpNow();
  ok(rc === 0 && stored.name === "STORED" && sameSound(stored, live) && stored.p[1] === 33, "librarian: UP_STORE keeps the current sound");

  /* switch engine and clear the sequencer; UP_LOAD must restore the sound and leave the steps alone (LIVE) */
  await rq(R.preset(2, 0));
  await clearSeq();
  rc = await B.load(rq, 10);
  const d2 = await dumpNow();
  const after = await stepsNow(16);
  ok(rc === 0 && d2.engine === 0 && eq(d2.p, cap.p) && !after.some((x) => x.n), "librarian: UP_LOAD applies the sound, the sequencer stays empty (LIVE)");

  rc = await B.erase(rq, 11);
  const list2 = await B.list(rq);
  const rcEmpty = await B.load(rq, 11);
  ok(rc === 0 && list2.slots[10].used && !list2.slots[11].used && rcEmpty === 1, "librarian: UP_ERASE, UP_LOAD of an empty slot -> rc 1");

  /* audition of a PHASE patch that carries a pattern, sequencer empty: only the sound arrives (SLOOP's UP_LOAD);
     the pattern never does, and the mix / pattern / key ids keep their values (ui.c param_kept) */
  const bass = await B.get(rq, info, 2);   /* PHASE RESO, its pattern ACID */
  await clearSeq();
  const KEPT = new Set([0, 25, 26, 27, 29, 30, 31, 32, 39, 40, 49]);
  const mixVals = { 0: 77, 25: 5, 29: 12, 39: -10, 49: 2 };
  for (const id of Object.keys(mixVals)) await rq(R.set(0, +id, mixVals[id]));
  const ref = await dumpNow();
  const bankBefore = js(m.state.bank);
  const audition = (pt) => E.auditionPatch(rq, info, pt, { gEng: 20 });
  let a = await audition(bass);
  const d3 = await dumpNow();
  const steps3 = await stepsNow(16);
  const soundOk = (d, pt) => d.p.every((v, id) => v === (KEPT.has(id) ? ref.p : pt.p)[id]);
  ok(!a.wrote && d3.engine === bass.engine && soundOk(d3, bass) && steps3.every((x) => !x.n) && js(m.state.bank) === bankBefore
    && [0, 25, 29, 49].every((id) => d3.p[id] === mixVals[id]),
    "librarian: audition sends G_ENGSEL and the sound's SETs only: no pattern, mix, LEN or key, nothing written to flash");
  /* and a note already in the sequencer survives an audition */
  await rq(R.stepSet(20, { n: 1, notes: [50, 0, 0, 0], time: 0, flags: 0, vel: 90 }));
  const bell = await B.get(rq, info, 1);
  a = await audition({ ...bell, pattern: [[72, 0], [74, 0]] });
  const at0 = P[C.STEP_GET](await rq(R.stepGet(0)));
  const at20 = P[C.STEP_GET](await rq(R.stepGet(20)));
  const d4 = await dumpNow();
  ok(!a.wrote && !at0.n && at20.notes[0] === 50 && d4.engine === 1 && soundOk(d4, bell), "librarian: audition keeps the sequencer as it is");

  /* the firmware's view of ties and rests: a tie holds no note, a rest no flags */
  const tied = [60, 61, 0, 0, 64].map((note, k) => [note, [1, 4, 4, 3, 2][k]]);
  const norm = E.patternFromSteps(E.stepsFromPattern(tied));   /* through the step form and back */
  rc = await B.put(rq, 12, { ...cap, name: "TIES", pattern: tied });
  const tiesBack = await B.get(rq, info, 12);
  ok(rc === 0 && js(norm.slice(0, 5)) === "[[60,1],[0,4],[0,4],[0,0],[64,2]]" && js(tiesBack.pattern) === js(norm),
    "librarian: ties and rests come back normalised as the firmware keeps them");
  rc = await B.store(rq, 13, "");
  const autoName = (await B.get(rq, info, 13)).name;
  ok(rc === 0 && autoName === info.engines[d4.engine] + " 14", "librarian: UP_STORE with no name -> automatic name");

  /* the library's files */
  const ctx = { pe0: info.pe0, firmware: info.version, engines: info.engines, keys };
  const tagged = { ...bass, engineName: info.engines[bass.engine], tags: ["bass", "device"] };
  const file = JSON.parse(js(E.libraryFile("library", [cap, tagged], ctx)));   /* as saved, then read back */
  ok(file.format === "felucca-library" && file.version === 1 && file.pCount === 75 && file.paramLabels.length === 75 && file.engines.length === 10,
    "library file: has a version, P_COUNT, the labels and the engines");
  const back = E.readLibraryFile(file, ctx);   /* in the context it was written with */
  const [r0, r1] = back.patches;
  ok(back.patches.length === 2 && !back.skipped && eq(r0.p, cap.p) && eq(r1.p, bass.p) && js(r1.pattern) === js(bass.pattern)
    && String(r1.tags) === "bass,device" && r1.engineName === "PHASE",
    "library file: what is written reads back the same");
  {   /* ANALOG 2's older keys (firmware 72 / 64: AMT2 + DST2; 69 / 61: FATK FDEC FENV) -> ENV2 DEST's amounts, the same sound */
    ok(keys[58] === "FLT#3" && keys[63] === "PIT#3" && keys[64] === "SHP#3" && keys[65] === "OSC2" && keys[66] === "ENV2" &&
      keys[61] === "SUS2" && keys[67] === "E0", "library: ENV2 DEST's amounts keyed FLT#3 PIT#3 SHP#3 OSC2 ENV2 (SWARM)");
    const k72 = [...keys.slice(0, 63), "DST2", ...keys.slice(67)];
    k72[58] = "AMT2";
    const k69 = [...keys.slice(0, 61), ...keys.slice(67)];
    k69[56] = "FATK", k69[57] = "FDEC", k69[58] = "FENV";
    const at = (ks, vals) => ks.map((k, i) => vals[k] ?? (i % 50));
    const mk = (ks, vals) => ({ format: "felucca-library", version: 1, kind: "library", pCount: ks.length, paramLabels: ks,
      engines: info.engines, patches: [{ name: "OLD", engine: 0, engineName: "ANALOG", params: at(ks, vals) }] });
    const amts = (p) => ["FLT#3", "PIT#3", "SHP#3", "OSC2", "ENV2"].map((k) => p[keys.indexOf(k)]).join();
    let good = true;
    for (let d = 0; d < 5; d++) {
      const p = E.readLibraryFile(mk(k72, { AMT2: -40, DST2: d, SUS2: 70, REL2: 9, E0: 3 }), ctx).patches[0].p;
      good &&= amts(p) === [0, 1, 2, 3, 4].map((i) => (i === d ? -40 : 0)).join() && p[61] === 70 && p[62] === 9 && p[67] === 3 && p[0] === 0;
    }
    const p69 = E.readLibraryFile(mk(k69, { FATK: 11, FDEC: 22, FENV: 33 }), ctx).patches[0].p;
    ok(good && amts(p69) === "33,0,0,0,0" && p69[56] === 11 && p69[57] === 22 && p69[61] === null,
      "library: a 72 / 64 file's AMT2 with DST2 -> that destination's amount (the others 0); a 69 / 61 file's FATK FDEC FENV -> ATK2 DEC2 FLT");
  }
  /* a newer firmware: a parameter inserted at id 5, the engines reordered and one dropped */
  const keys2 = keys.flatMap((k, i) => (i === 5 ? ["NEW", k] : [k]));
  const eng2 = "PHASE ANALOG SAMPLE".split(" ");
  const fut = E.readLibraryFile(file, { engines: eng2, keys: keys2 });
  const [{ p: p0 }] = fut.patches;
  ok(fut.patches.length === 2 && p0.length === info.pcount + 1 && p0[5] === null && p0[6] === cap.p[5] && p0[info.pcount] === cap.p[info.pcount - 1]
    && fut.patches.map((x) => x.engine).join() === "1,0", "library file: ids and engine order matched by label and by name");
  const unknownEngine = { ...file, patches: [{ ...file.patches[0], engineName: "WAVETABLE" }] };
  const lost = E.readLibraryFile(unknownEngine, ctx);
  ok(!lost.patches.length && lost.skipped === 1, "library file: a patch of an engine the device lacks is skipped");
  const bankFile = E.libraryFile("bank", [Object.assign({}, g, { slot: 10, engineName: "ANALOG" })], ctx);
  const slotBack = E.readLibraryFile(bankFile, ctx).patches[0].slot;
  ok(bankFile.kind === "bank" && bankFile.patches[0].slot === 10 && slotBack === 10, "library file: a bank export keeps the slot numbers");
  const oldFmt = { format: "felucca-patch", version: 1, engine: 0, engineName: "ANALOG", preset: 4, presetName: "ACID", p: d2.p };
  const old = E.readLibraryFile({ ...oldFmt, steps: E.stepsFromPattern(cap.pattern) }, ctx);
  const [o0] = old.patches;
  ok(old.patches.length === 1 && eq(o0.p, d2.p) && js(o0.pattern) === js(cap.pattern), 'library file: still reads the old "Save to file" format');
  const threw = (() => {
    try { E.readLibraryFile({ format: "something" }, ctx); return false; } catch { return true; }
  })();
  ok(threw, "library file: a format it does not know throws");
  teardown();   /* mock and link closed */
};

/* ------------------------------------------- FM6 engine, DX7 voices / bank --- */
/* DX7 import tests: ported from Melodee (Kerem Kilic, github.com/keremimo/melodee), GPL-3.0-only;
   SLOOP: engine 10; the device keeps no bank any more, it only receives DX7 SysEx (fm6_sysex.c) */
async function editorFM6Engine() {
  /* the mock's FM6 engine == firmware/src/engines/fm6/eng_fm6.c ENG_FM6 (DESC, titles, presets) */
  const src0 = readFileSync(join(HERE, "../firmware/src/engines/fm6/eng_fm6.c"), "utf8");
  const src = src0;
  /* N_FM6V = INIT VOICE (FM6_INIT.name), then the packs the build has (FM6_PKN, 16 names each): a build with no pack is INIT VOICE alone */
  const nv = /N_FM6V\[FM6_NVOICE\] = \{\s*FM6_INIT\.name,([^;]*)\};/.exec(src);
  const initName = /"([^"]*)"\);/.exec(readFileSync(join(HERE, "../firmware/src/engines/fm6/eng_fm6_rom.h"), "utf8").split("\n").filter((l) => /INIT VOICE/.test(l) && /LFO\(/.test(l)).join(" "));
  const packs = [...(nv ? nv[1] : "").matchAll(/FIF\((\w+)\)\(FM6_PKN\((\w+)\),\)/g)].map((x) => x[1]);
  const fm6v = [initName ? initName[1] : "?"], fm6eng = null;
  const eb = src.slice(src.indexOf("static const engine_t ENG_FM6"), src.indexOf("};", src.indexOf("static const engine_t ENG_FM6")));
  const edit = [...eb.matchAll(/P[NU]\("([^"]*)", F_(\w+), (-?\d+), ([^,]+), (-?\d+), (\w+)\)/g)].map((x) => ({ label: x[1], fmt: E.F[x[2]],
    min: +x[3], max: x[4].trim() === "FM6_NVOICE - 1" ? fm6v.length - 1 : +x[4], def: +x[5], names: x[6] === "N_FM6V" ? fm6v : null }));
  const titles = [...(/"FM6", \{([^}]*)\}/.exec(eb) || [])[1].matchAll(/"([^"]*)"/g)].map((x) => x[1]);
  const pb = src.slice(src.indexOf("FM6_PRESETS[] = {"), src.indexOf("};", src.indexOf("FM6_PRESETS[] = {")));
  const presets = [...pb.matchAll(/\{"([^"]+)", \{([^}]*)\}, \{([^}]*)\}, (-?\d+), (\d), FX/g)].map((x) => ({ name: x[1],
    e: x[2].split(",").map(Number), env: x[3].split(",").map(Number), mono: +x[5] }));
  ok(nv && packs.length === 5 && eq(fm6v, ["INIT VOICE"]) && edit.length === 8 && edit.slice(1, 5).every((x) => x.label === "-" && x.min === 0 && x.max === 0)
    && eq(edit.slice(5).map((x) => x.label), ["LPF", "RES", "HPF"]) && edit.slice(5).every((x) => x.min === 0 && x.max === 127)
    && presets.length === 3 && !/N_FM6ENG/.test(src) && !/"ENGINE"/.test(eb),
    "FM6: eng_fm6.c parsed (VOICE = INIT VOICE + 5 packs when built, 4 \"-\" parameters, LPF RES HPF, 3 presets, no ENGINE modes)");

  const { rq, teardown } = attachMock({});
  const C = E.CMD, info = await infoOf(rq);
  const fm6 = info.engines.indexOf("FM6");
  await rq(E.req.set(1, 20, fm6));
  const md = [];
  for (let i = 0; i < 8; i++) md.push(E.parse[C.DESC](await rq(E.req.desc(0, info.pe0 + i))));
  ok(fm6 === 9 && !info.engines.includes("DX7") && md.every((d, i) => d.label === edit[i].label && d.fmt === edit[i].fmt && d.min === edit[i].min
    && d.max === edit[i].max && d.def === edit[i].def && (edit[i].names ? eq(d.names, edit[i].names) : true)),
    "FM6: engine 10, the mock's DESC == ENG_FM6 (a build with no packs: VOICE INIT VOICE, 0..0)");
  const nm = E.parse[C.NAMES](await rq(E.req.names(fm6)));
  ok(eq(nm.names, presets.map((p) => p.name)) && eq(nm.titles, titles) && eq(titles, ["PATCH", "FILT"]), "FM6: preset names and page titles == eng_fm6.c");
  ok(eq(E.parse[C.NAMES]([4, 0]).names, ["INIT"]) && /ed_str\("INIT", 12\)/.test(readFileSync(new URL("../firmware/src/io/editor/editor.c", import.meta.url), "utf8")),
    "an engine without a playable preset: the Load preset list shows INIT (the device sends it; an empty list too)");
  let same = true;
  for (let i = 0; i < presets.length; i++) {
    await rq(E.req.preset(fm6, i));
    const d = E.parse[C.DUMP](await rq(E.req.dump()), info), pr = presets[i];
    same &&= eq(d.p.slice(info.pe0, info.pe0 + 8), pr.e) && eq(d.p.slice(1, 5), pr.env) && (d.p[37] === 2) === !!pr.mono;
  }
  ok(same, "FM6: every preset's VOICE / ADSR / MONO == FM6_PRESETS");
  teardown();
}

async function editorDX7() {
  const voice = Array(155).fill(0);
  for (let op = 0; op < 6; op++) {
    const o = op * 21;
    for (let i = 0; i < 11; i++) voice[o + i] = (op * 13 + i) % 100;
    voice.splice(o + 11, 10, op % 4, (op + 1) % 4, op + 1, op % 4, 7 - op, 90 - op, op % 2, 31 - op, 42 + op, 14 - op);
  }
  voice.splice(126, 19, 91, 82, 73, 64, 55, 46, 37, 28, 31, 7, 1, 66, 55, 44, 33, 1, 5, 7, 24);
  voice.splice(145, 10, ...Array.from("TEST VOICE", (c) => c.charCodeAt(0)));
  const wrap = (data, bank = false, ch = 0) => [240, 67, ch, ...(bank ? [9, 32, 0] : [0, 1, 27]), ...data,
    (128 - data.reduce((a, b) => a + b, 0) % 128) % 128, 247];
  const single = wrap(voice, false, 15);
  const p = E.readDX7File(single).patches[0];
  ok(p.name === "TEST VOICE" && p.engineName === "FM6" && p.engine === -1 && eq(p.dx7, voice), "DX7: single voice, channel 16, offline import");
  ok(eq(E.dx7Message(p.dx7), wrap(voice)), "DX7: outgoing single-voice data and checksum");
  /* independently pack VCED parameters into Yamaha VMEM bit fields */
  const packed = Array(128).fill(0);
  for (let op = 0; op < 6; op++) {
    const v = voice.slice(op * 21, op * 21 + 21), o = op * 17;
    packed.splice(o, 17, ...v.slice(0, 11), v[11] | v[12] << 2, v[13] | v[20] << 3,
      v[14] | v[15] << 2, v[16], v[17] | v[18] << 1, v[19]);
  }
  packed.splice(102, 26, ...voice.slice(126, 135), voice[135] | voice[136] << 3,
    ...voice.slice(137, 141), voice[141] | voice[142] << 1 | voice[143] << 4, ...voice.slice(144));
  const data = Array.from({ length: 32 }, (_, i) => {
    const v = packed.slice(); v[127] = 65 + i % 26; return v;
  }).flat();
  const ps = E.readDX7File(wrap(data, true), { engines: ["ANALOG", "FM6"] }).patches;
  ok(ps.length === 32 && ps.every((x, i) => x.engine === 1 && eq(x.dx7.slice(0, 154), voice.slice(0, 154))
    && x.dx7[154] === 65 + i % 26), "DX7: all 32 voices unpack every operator and global field");
  ok(E.readDX7File([...single, ...wrap(data, true)]).patches.length === 33, "DX7: concatenated voice and bank dumps");
  const badCheck = single.slice(); badCheck[50] ^= 1;
  const highBit = single.slice(); highBit[50] |= 128;
  const other = single.slice(); other[1] = 66;
  const parameter = single.slice(); parameter[2] = 16;
  ok([[], highBit, other, parameter]
    .every((bytes) => { try { E.readDX7File(bytes); return false; } catch { return true; } }),
    "DX7: reject empty, cut before the name, foreign and parameter dumps");
  const rb = E.readDX7File(badCheck), rt = E.readDX7File(single.slice(0, -1)), rs = E.readDX7File([...single, 0]);
  ok(rb.patches.length === 1 && rb.badSum === 1 && rt.patches.length === 1 && !rt.badSum && rs.patches.length === 1
    && E.readDX7File([...single, ...badCheck]).patches.length === 2,
    "DX7: tolerant (Felucca 1.0.3): a wrong checksum read and reported, no F7, a stray byte, two voices");
  dx7Tolerant(wrap, voice, data);
  const ctx = { engines: ["ANALOG"], keys: null };
  const file = JSON.parse(JSON.stringify(E.libraryFile("library", [p, ...ps], ctx)));
  const restored = E.readLibraryFile(file, ctx);
  ok(restored.patches.length === 33 && restored.skipped === 0 && eq(restored.patches[0].dx7, voice)
    && eq(E.cleanPatch(p).dx7, voice), "DX7: library export / import keeps dx7 (offline, firmware without FM6)");
  file.patches[0].dx7[0] = 128;
  let badJSON = false;
  try { E.readLibraryFile(file, ctx); } catch { badJSON = true; }
  ok(badJSON, "DX7: invalid voice payload in JSON rejected");
  let writes = 0;
  const err = await E.bank.put(() => { writes++; }, 0, p).then(() => null, (e) => e.message);
  ok(err && !writes, "DX7: regular preset slot cannot silently discard voice data");
  /* issue #133: an FM6 user slot keeps its own voice (UP_FM6); UP_GET / UP_PUT carry it as 128 packed bytes after the pattern
     (opti_upfm6_1), the library keeps it as dx7 */
  ok(eq(E.packDX7(voice), packed) && eq(E.unpackDX7(E.packDX7(voice)), voice), "DX7: packDX7 == Yamaha VMEM packing, unpackDX7's inverse");
  const up6 = { opti: { opti_upfm6: 1 }, pcount: 3 };
  let frameArgs = null;
  const rc6 = await E.bank.put(async ([c, a]) => { frameArgs = a; return [0, 0]; }, 0, { ...p, engine: 9, p: [1, 2, 3], pattern: null }, up6);
  ok(rc6 === 0 && !E.upfm6({ opti: { opti_library: 1 } }) && E.upfm6(up6)
    && eq(frameArgs.slice(-128), E.packDX7(E.dx7ForDevice(voice))) && frameArgs.length === 2 + 11 + 6 + 32 + 128,
    "DX7: UP_PUT to a firmware with opti_upfm6_1 ends with the packed voice");
  const reply = [0, 1, 9, ...Array.from("TEST VOICE", (ch) => ch.charCodeAt(0)), 0, ...[1, 2, 3].flatMap((x) => [(x + 8192) & 127, (x + 8192) >> 7]),
    ...Array(32).fill(0)];
  const g0 = E.parse[E.CMD.UP_GET](reply, up6), g6 = E.parse[E.CMD.UP_GET]([...reply, ...packed], up6);
  ok(g0.dx7 === null && eq(g0.p, [1, 2, 3]) && eq(g6.dx7, voice) && eq(g6.p, [1, 2, 3]),
    "DX7: UP_GET reads the slot's voice after the pattern (none: null, an older firmware's reply)");

  /* audition against the mock: FM6 (engine 10) selected first, then the voice, confirmed by its echo */
  const { m, link, rq, sent, teardown } = attachMock({});
  const info = await infoOf(rq);
  const fm6 = info.engines.indexOf("FM6");
  const flash = js(m.state.bank), pattern = js(m.state.step);
  let outgoing;
  await E.auditionPatch(rq, info, p, { sendDX7: (message) => {
    ok(m.state.engine === fm6, "DX7: FM6 selected before sending the voice"); outgoing = message;
    return link.transferDX7(message);
  } });
  ok(eq(outgoing, wrap(voice)) && js(m.state.bank) === flash && js(m.state.step) === pattern
    && eq(m.state.tracks[m.state.sel].fm6ed, E.dx7ForDevice(voice)),
    "DX7: audition loads one voice into the FM6 part, keeps the bank and the sequence");
  await rq(E.req.track(3));
  const sets = sent[E.CMD.SET];
  const drum = await E.auditionPatch(rq, info, p, { sendDX7: () => { writes++; } }).then(() => null, (e) => e.message);
  ok(drum && sent[E.CMD.SET] === sets && !writes, "DX7: drum track rejected before any changes or voice send");
  const old = { ...info, engines: info.engines.map((e) => (e === "FM6" ? "DX7" : e)) };
  const missing = await E.auditionPatch(rq, old, p, { sendDX7: () => { writes++; } }).then(() => null, (e) => e.message);
  ok(missing && !writes, "DX7: firmware without FM6 cannot audition voices");
  teardown();

  /* the real import handler with browser File-shaped inputs, a mixed selection */
  let onChange, added = [], status;
  const input = { files: [
    { name: "voice.SYX", arrayBuffer: async () => Uint8Array.from(single).buffer },
    { name: "bank.syx", arrayBuffer: async () => Uint8Array.from(wrap(data, true)).buffer },
    { name: "library.json", text: async () => JSON.stringify(E.libraryFile("library", [p], ctx)) },
  ], addEventListener: (_event, fn) => { onChange = fn; } };
  const handler = html.slice(html.indexOf('$("libfile").addEventListener("change"'), html.indexOf("/* ---- device library section ---- */"));
  vm.runInNewContext(handler, {
    $: () => input, libCtx: () => ctx, readDX7File: E.readDX7File, readLibraryFile: E.readLibraryFile,
    libAdd: async (patches) => { added.push(...patches.map(E.cleanPatch)); },
    setStatusKey: (...args) => { status = args; }, t: () => " patches", console,
    dx7Notes: (r) => (r.badSum ? "wrong checksum" : ""),
  });
  await onChange();
  ok(added.length === 34 && added.every((x) => x.dx7.length === 155) && status[0] === "imported",
    "DX7: Import handler reads mixed .SYX / bank / JSON file selection");
  added = [];
  input.files = [{ name: "broken.syx", arrayBuffer: async () => Uint8Array.from(highBit).buffer }];
  await onChange();
  ok(!added.length && status[0] === "badfile" && status[1].includes("broken.syx"),
    "DX7: Import handler reports filename and leaves library unchanged for unreadable files");
  input.files = [{ name: "sum.syx", arrayBuffer: async () => Uint8Array.from(badCheck).buffer }];
  await onChange();
  ok(added.length === 1 && status[0] === "imported" && /sum\.syx: wrong checksum/.test(status[1]),
    "DX7: Import handler reads a wrong checksum and says so");
}

/* the variants real DX7 voice files have (parseDX7Sysex; after Felucca 1.0.3 test_web.mjs fm6Tolerant, by Leo
   Kuroshita, GPL-3.0-only), every one built here byte by byte. single(v): a single-voice dump; bank: 32 voices */
function dx7Tolerant(wrap, voice, data) {
  const U = (...xs) => xs.flatMap((x) => Array.from(x));
  const one = wrap(voice), bank = wrap(data, true), P = (b) => E.parseDX7Sysex(b);
  const bankOk = (r, n = 32) => r.voices.length === n && r.voices.slice(0, n).every((v, i) => eq(v.slice(0, 154), voice.slice(0, 154))
    && v[154] === 65 + i % 26);
  const msg = (hdr, n) => { const d = new Array(n).fill(0); return U(hdr, d, [E.dx7Checksum(d), 0xF7]); };
  const otherMaker = [0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7F, 0, 0x41, 0xF7];
  let r = P(U(bank.slice(0, 4102), [0xF7]));
  ok(bankOk(r) && !r.badSum && !r.short && r.banks.length === 1, "DX7 import: bank without its checksum (4103 bytes)");
  r = P(bank.slice(0, 4102));
  ok(bankOk(r) && !r.short, "DX7 import: bank without checksum and F7 (end of file)");
  r = P(U(bank.slice(0, 4103), [0x00], [0xF7]));
  ok(bankOk(r) && !r.badSum, "DX7 import: bank with a stray byte before F7 (4105 bytes)");
  r = P(U(bank.slice(0, 4103), one));
  ok(r.voices.length === 33 && bankOk({ voices: r.voices.slice(0, 32) }) && eq(r.voices[32], voice),
    "DX7 import: bank without F7, a single voice right after");
  r = P(bank.slice(0, 4000));
  ok(r.voices.length === 31 && r.short === 1 && !r.banks.length, "DX7 import: bank cut at the end of the file: its 31 whole voices");
  r = P(one.slice(0, 6 + 150));
  ok(r.voices.length === 1 && r.short === 1 && E.dx7Name(r.voices[0]) === "TEST", "DX7 import: single voice cut in its name");
  r = P(one.slice(0, 6 + 120));
  ok(r.voices.length === 0, "DX7 import: single voice cut before its voice bytes: none");
  const b10 = bank.slice(); b10[4] = 0x10; b10[2] = 0x05;
  ok(bankOk(P(b10)), "DX7 import: byte count written 10 00, device 6");
  const one0 = one.slice(); one0[4] = 0; one0[5] = 0;
  ok(P(one0).voices.length === 1, "DX7 import: single voice with an odd byte count");
  r = P(U([0x00, 0x13, 0x55, 0xF7, 0x80], otherMaker, bank, [0xFE, 0x00, 0x00], one, [0x0A, 0x0D]));
  ok(r.voices.length === 33 && r.skipped === 1 && r.kinds.join() === "maker:41", "DX7 import: junk and another maker's message around the voices");
  r = P(U(bank, bank));
  ok(r.voices.length === 64 && r.banks.length === 2 && bankOk({ voices: r.voices.slice(32) }), "DX7 import: two banks in one file: 64 voices");
  const raw = bank.slice(6, 4102);
  r = P(U(raw, raw, raw));
  ok(r.voices.length === 96 && bankOk({ voices: r.voices.slice(64) }) && !r.sysex, "DX7 import: raw 3 x 4096 bytes: 96 voices");
  ok(P(data.slice(0, 128)).voices.length === 1 && P(voice).voices.length === 1, "DX7 import: raw 128-byte packed voice, raw 155-byte voice");
  const lm = U([0xF0, 0x43, 0x00, 0x7E, 0x01, 0x28], Array.from("LM  8973PM", (c) => c.charCodeAt(0)), new Array(30).fill(0), [0, 0xF7]);
  r = P(U(msg([0xF0, 0x43, 0, 6, 0x08, 0x60], 1120), bank, msg([0xF0, 0x43, 0, 1, 0, 0x5E], 94), lm));
  ok(bankOk(r) && r.skipped === 3 && r.kinds.join() === "other43", "DX7 import: supplement / performance blocks skipped, voices kept");
  r = P(msg([0xF0, 0x43, 0, 4, 0x20, 0], 4096));
  ok(!r.voices.length && r.kinds.join() === "fm4", "DX7 import: a 4-operator 32-voice bank: none, named as such");
  let err = "";
  try { E.readDX7File(msg([0xF0, 0x43, 0, 4, 0x20, 0], 4096)); } catch (e) { err = e.message; }
  ok(/4-operator/.test(err), "DX7 import: the error names 4-operator voices");
  r = P(otherMaker);
  ok(!r.voices.length && r.kinds.join() === "maker:41" && r.sysex, "DX7 import: another maker's SysEx: none, its id");
  r = P([0xF0, 0x00, 0x20, 0x29, 0x02, 0xF7]);
  ok(r.kinds.join() === "maker:00 20 29", "DX7 import: a 3-byte maker id");
}

async function editorDX7Transfer() {
  /* the device only RECEIVES DX7 SysEx (fm6_sysex.c): one frame out, a short wait, no dump request, no readback */
  const voice = Array(155).fill(0);
  voice.splice(145, 10, ...Array.from("TEST VOICE", (c) => c.charCodeAt(0)));
  const message = E.dx7Message(voice);
  let frames = [], pingAt = 0;
  const link = new E.FrameLink((data) => {
    if (data[1] === 67) frames.push(data);
    else {
      pingAt = Date.now();
      setTimeout(() => link.receive(E.frame(E.CMD.PING, [0])), 1);
    }
  });
  const t0 = Date.now(), transfer = link.transferDX7(message, { settle: 40 });
  const ping = link.request(E.req.ping());
  const loaded = await transfer;
  await ping;
  ok(frames.length === 1 && eq(frames[0], message) && frames[0].length === 163 && eq(loaded, voice) && pingAt - t0 >= 38 && link.idle,
    "DX7 transfer: one voice frame, no dump request; editor traffic waits for the settle time");
  link.close();

  let bounded;
  const clampLink = new E.FrameLink((data) => { bounded = data; });
  const normalized = await clampLink.transferDX7(E.dx7Message(Array(155).fill(127)), { settle: 5 });
  ok(normalized[0] === 99 && normalized[11] === 3 && normalized[20] === 14 && normalized[134] === 31
    && normalized[142] === 5 && normalized[144] === 48 && normalized[145] === 126 && eq(Array.from(bounded.slice(6, 161)), normalized),
    "DX7 transfer: device parameter bounds applied to the voice sent");
  clampLink.close();

  const bad = await new E.FrameLink(() => {}).transferDX7([0xF0, 0x43, 0, 0, 1, 0x1B, 0xF7], { settle: 2 }).then(() => "", (e) => e.message);
  ok(/single voice/.test(bad), "DX7 transfer: a message that is not one voice is refused before sending");
  let count = 0;
  const closed = new E.FrameLink(() => count++);
  const pending = closed.transferDX7(message, { settle: 10 }).catch((e) => e.message);
  closed.close();
  await sleep(20);
  ok(await pending === "closed" && count === 1, "DX7 transfer: disconnect while the settle time runs rejects the transfer");
  /* Yamaha frames do not count as WATCH keep-alive traffic (only editor requests keep it on the device) */
  const quiet = new E.FrameLink(() => {});
  quiet.lastSent = 1;
  await quiet.yamaha(message, 1, { settle: 2 });
  ok(quiet.lastSent === 1, "DX7 transfer: Yamaha frames leave the WATCH keep-alive clock alone");
  quiet.close();
}

async function editorFM6Sysex() {
  const init = E.dx7Init();
  ok(init.length === 155 && E.dx7Name(init) === E.FM6.INIT && eq(E.dx7ForDevice(init), init), "FM6 SysEx: init voice in range, named INIT VOICE");
  const voice = E.dx7ForDevice([...Array.from({ length: 145 }, (_, i) => (i * 7) % 100), ...Array.from("SENT VOICE", (c) => c.charCodeAt(0))]);
  const { m, link, rq, teardown } = attachMock({});
  const C = E.CMD, info = await infoOf(rq);
  const fm6 = info.engines.indexOf("FM6");
  const tr = (k) => m.state.tracks[k];
  const msg = (v, ch = 0) => E.dx7Message(v).map((b, i) => (i === 2 ? ch : b));
  const feed = async (data) => { link.sendRaw(Uint8Array.from(data)); await sleep(data.length > 200 ? 200 : 30); };
  /* no FM6 track: the message of the device, nothing changed */
  await feed(msg(voice));
  ok(m.state.msg === "FM6: NO FM6 TRACK" && m.state.tracks.every((t) => !t.fm6ed), "FM6 SysEx: a voice with no FM6 track: FM6: NO FM6 TRACK");
  /* the selected track plays FM6: it takes the voice */
  await rq(E.req.set(1, 20, fm6));
  await feed(msg(voice));
  ok(eq(tr(m.state.sel).fm6ed, voice), "FM6 SysEx: a voice replaces the selected FM6 track's voice");
  /* the selected track is not FM6: track channel + 1, else the first FM6 track */
  await rq(E.req.track(1));
  await rq(E.req.set(1, 20, fm6));
  await rq(E.req.track(0));
  await rq(E.req.set(1, 20, 0));
  const v2 = E.dx7ForDevice([...voice.slice(0, 145), ...Array.from("OTHER ONE ", (c) => c.charCodeAt(0))]);
  await feed(msg(v2, 1));
  ok(eq(tr(1).fm6ed, v2) && !eq(tr(0).fm6ed, v2), "FM6 SysEx: the selected track is not FM6: the track of the channel (n + 1)");
  await rq(E.req.track(2));
  const v3 = E.dx7ForDevice([...voice.slice(0, 145), ...Array.from("FIRST FM6 ", (c) => c.charCodeAt(0))]);
  await feed(msg(v3, 7));
  ok(eq(tr(1).fm6ed, v3), "FM6 SysEx: neither: the first FM6 track");
  /* a bank frame is accepted (a pick list in RAM), a dump request gets no answer, a bad checksum is said */
  const before = js(m.state.tracks.map((t) => t.fm6ed || null));
  const data = Array.from({ length: 4096 }, (_, i) => (i * 5) % 128);
  await feed([0xF0, 0x43, 0, 9, 0x20, 0, ...data, E.dx7Checksum(data), 0xF7]);
  ok(m.state.msg === "FM6: 32 VOICES IN PRESETS" && js(m.state.tracks.map((t) => t.fm6ed || null)) === before, "FM6 SysEx: a 32-voice frame is accepted and changes no voice");
  const got = [];
  const prev = link.receive.bind(link);
  link.receive = (d) => { got.push(d); prev(d); };
  await feed([0xF0, 0x43, 0x20, 0, 0xF7]);
  await feed([0xF0, 0x43, 0x20, 9, 0xF7]);
  await feed([0xF0, 0x43, 0x10, 0, 0, 0, 0xF7]);
  ok(!got.length, "FM6 SysEx: a dump request or a parameter change gets no answer");
  await feed(msg(voice).map((b, i) => (i === 161 ? b ^ 1 : b)));
  ok(m.state.msg === "FM6: BAD CHECKSUM" && eq(tr(1).fm6ed, v3), "FM6 SysEx: a bad checksum leaves the voice");
  teardown();
}

const editorLive = async () => {
  const C = E.CMD, P = E.parse, R = E.req;
  const { m, rq, link, ev, sent, teardown } = attachMock({ watchMs: 250 });   /* a short watch: it lapses within the test */
  const pushed = (cmd) => ev.pushes.filter((f) => f.cmd === cmd);
  const info = P[C.INFO](await rq(R.info()));
  ok(await E.startWatch(rq, 3), "live: WATCH on");

  /* the device pushes while a request still waits for its reply */
  const waiting = rq(R.dump());
  const kn = m.sim.knob(9, 4);   /* the device turns knob 9 meanwhile */
  const dump = P[C.DUMP](await waiting, info);
  const [ch] = pushed(C.CHANGED);
  const cv = ch ? P[C.CHANGED](ch.a) : null;
  ok(dump.p.length === 75 && ch && ch.pending === C.DUMP && cv.scope === 0 && cv.id === 9 && cv.value === kn.value && !ev.unknown.length,
    "live: a CHANGED during a pending DUMP goes to the push handler; the reply still matches");
  const rl = m.sim.reload(); m.sim.step(3);
  const s7 = P[C.STEP_GET](await rq(R.stepGet(7)));
  await settle();
  const [r] = pushed(C.RELOAD), [sc] = pushed(C.STEP_CHANGED);
  ok(s7.index === 7 && !!r && P[C.RELOAD](r.a).preset === rl.preset && !!sc && P[C.STEP_CHANGED](sc.a).index === 3,
    "live: RELOAD and STEP_CHANGED both reach the push handler");
  const nr = pushed(C.RELOAD).length;
  await rq(R.preset(1, 2));
  await rq(R.stepSet(9, { n: 1, notes: [62, 0, 0, 0], time: 0, flags: 0, vel: 90 }));
  await settle();
  ok(info.syncCaps === 3 && ev.pushes.filter((f) => f.cmd === C.RELOAD).length === nr && !ev.pushes.some((f) => f.cmd === C.STEP_CHANGED && f.a[0] === 9),
    "live: INFO tag 53 (live sync 3): no RELOAD after the editor's own PRESET, nothing after its STEP_SET");
  await rq(E.req.set(1, 20, 2));
  await sleep(10);
  ok(ev.pushes.filter((f) => f.cmd === C.RELOAD).length === nr, "live: none after the editor's own SET of G_ENGSEL either");
  {   /* firmware without the tag (before Felucca 1.0.2 #65): RELOAD after both, the editor skips it by time */
    const o = attachMock({ watchMs: 250, sync: false });
    const oi = await infoOf(o.rq);
    await E.startWatch(o.rq, 3);
    await o.rq(E.req.preset(1, 2));
    await sleep(10);
    ok(oi.syncCaps === 0 && oi.uids.length === oi.nengines && o.ev.pushes.filter((f) => f.cmd === C.RELOAD).length === 1,
      "live: older firmware (no tag 53): syncCaps 0, RELOAD after the editor's PRESET");
    o.teardown();
  }
  /* tagged blocks after the UIDs: unknown ones skipped, a cut one ignored */
  {
    const head = [88, 0, 1, 72, 0, 32, 0, 64, 64, 0, 65, 0, 4, 7, 0];   /* "X", 1 engine "A" (P_COUNT G_COUNT P_E0: 2 x 7 bit), NTRK 4, proto 7, its UID */
    const t1 = E.parse[C.INFO]([...head, 0x77, 2, 1, 2, 0x53, 1, 1]), t2 = E.parse[C.INFO]([...head, 0x53, 3, 1]);
    const t3 = E.parse[C.INFO]([...head]);
    ok(t1.syncCaps === 1 && t2.syncCaps === 0 && t3.syncCaps === 0 && t1.uids.length === 1,
      "live: INFO tagged blocks: an unknown one skipped, a cut one ignored, none -> 0");
  }

  /* PINGs keep the watch alive; with no request at all it lapses */
  const knobPushes = async () => { const before = ev.pushes.length; m.sim.knob(); await sleep(10); return ev.pushes.length - before; };
  for (let k = 0; k < 4; k++) {
    await sleep(120);
    await rq(R.ping());
  }
  ok((await knobPushes()) === 1, "live: PINGs keep WATCH on");
  await sleep(320);   /* past watchMs with no request */
  ok((await knobPushes()) === 0, "live: WATCH lapses by itself when no request comes");

  /* dragging a slider fires 40 SETs at once: one goes out, one more carries the coalesced rest, the last value wins */
  const setsBefore = sent[C.SET] ?? 0;
  await Promise.all(Array.from({ length: 40 }, (_, v) => rq(R.set(0, 9, 3 * v), { key: "0:9" })));
  ok((sent[C.SET] ?? 0) - setsBefore === 2 && m.state.p[9] === 117 && link.idle, "live: a drag's SETs coalesce (40 values in 2 frames, the latest kept)");
  ok(!ev.timeouts, "live: not one timeout");
  teardown();

  /* an older firmware never answers WATCH: false, and no "no reply" message; nor does it have a bank */
  const o = attachMock({ legacy: true });   /* answers neither WATCH nor UP_* */
  P[C.INFO](await o.rq(R.info()));
  const quick = { timeout: 60, retries: 0, quiet: true };
  const w = await o.rq(R.watch(1), quick).then(() => true, () => false);
  const sw = await E.startWatch(o.rq, 3);
  const viaOld = (rr, oo) => o.rq(rr, Object.assign({}, oo, { timeout: 60, quiet: true }));
  const bl = await E.bank.list(viaOld).then(() => "listed", (e) => e.message);
  ok(!w && !sw && bl.startsWith("timeout") && !o.ev.timeouts, "live: older firmware -> WATCH unanswered (the editor polls), no bank");
  o.teardown();
};

/* ======================= protocol v3: the four tracks ======================= */
const editorTracks = async () => {
  const C = E.CMD, P = E.parse, R = E.req;
  const { m, ev, rq, teardown } = attachMock({ watchMs: 1000 });
  const ask = async (cmd, r, ...rest) => P[cmd](await rq(r), ...rest);
  const info = await ask(C.INFO, R.info());
  const tr = await ask(C.TRACK, R.track());
  const engs = tr.tracks.map((t) => t.engine);
  ok(info.ntrk === 4 && tr.ntrk === 4 && tr.sel === 0 && engs[0] === 0 && engs[1] === 1 && engs[3] === info.nengines,
    "tracks: INFO has NTRK, TRACK lists 4 of them (the 4th the drums, engine NENGINES)");
  /* the v1 commands work on whichever track is selected */
  const d0 = await ask(C.DUMP, R.dump(), info);
  const t1 = await ask(C.TRACK, R.track(1));
  const d1 = await ask(C.DUMP, R.dump(), info);
  await rq(R.set(0, 1, 77));
  const [td0, td1] = [await ask(C.TRACK_DUMP, R.trackDump(0), info), await ask(C.TRACK_DUMP, R.trackDump(1), info)];
  ok(t1.sel === 1 && d0.engine === 0 && d1.engine === 1 && td1.p[1] === 77 && td0.p[1] !== 77 && td0.p[1] === d0.p[1],
    "tracks: TRACK selects, DUMP and SET follow it, TRACK_DUMP reads any track");
  /* the steps of a track other than the selected one */
  const chordStep = { n: 2, notes: [60, 67, 0, 0], time: 0, flags: 1, vel: 99 };
  const w = await ask(C.TRACK_STEP, R.trackStep(2, 5, chordStep));
  const g2 = await ask(C.TRACK_STEP, R.trackStep(2, 5));
  const s1 = await ask(C.STEP_GET, R.stepGet(5));
  ok(w.track === 2 && g2.n === 2 && g2.notes[1] === 67 && g2.vel === 99 && !s1.n, "tracks: TRACK_STEP writes and reads another track's step");
  /* level and mute; for the drums the level is GLO > DRUMS LEVEL */
  const mixOf = (...a) => ask(C.TRACK_MIX, R.trackMix(...a));
  const mx = await mixOf(0, 90, 1), mxd = await mixOf(3, 64, 0), mx2 = await mixOf(0);
  const { tracks: [first] } = await ask(C.TRACK, R.track());
  ok([mx.level, mx.mute, mx2.level, mxd.level, m.state.g[25]].join() === "90,1,90,64,64"
    && first.level === 90 && first.mute === 1, "tracks: TRACK_MIX sets level and mute (the drums' level is G_DRLVL)");
  /* the drum track has no sound to store or load */
  await rq(R.track(3));
  const dd = await ask(C.DUMP, R.dump(), info);
  const slow = { timeout: 2500, retries: 0 };
  const us = P[C.UP_STORE](await rq(R.upStore(20, "X"), slow)), ul = P[C.UP_LOAD](await rq(R.upLoad(1), slow));
  ok(dd.engine === info.nengines && us.rc === 1 && ul.rc === 1, "tracks: with the drum track selected DUMP says engine NENGINES and UP_STORE / UP_LOAD give rc 1");
  /* the pushes name the selected track */
  await rq(R.track(0));
  ok(await E.startWatch(rq, 3), "tracks: WATCH on");
  m.sim.track(2); m.sim.step(4);   /* on the device: select track 3, change a step */
  await settle();
  const rl = ev.pushes.find(({ cmd }) => cmd === C.RELOAD), sc = ev.pushes.find(({ cmd }) => cmd === C.STEP_CHANGED);
  const scv = sc ? P[C.STEP_CHANGED](sc.a) : {};
  ok(!!rl && P[C.RELOAD](rl.a).track === 2 && scv.track === 2 && scv.index === 4,
    "tracks: RELOAD and STEP_CHANGED name the selected track");
  /* a project holds all four tracks */
  const pjOpt = { timeout: 4000, retries: 0 };
  await rq(R.project(1, 3), pjOpt);
  await rq(R.trackStep(2, 5, emptyStep));
  await rq(R.track(0));
  await rq(R.project(0, 3), pjOpt);
  const back = await ask(C.TRACK_STEP, R.trackStep(2, 5));
  const { sel } = await ask(C.TRACK, R.track());
  ok(back.n === 2 && back.notes[0] === 60 && sel === 2, "tracks: saving and loading a PROJECT keeps every track and the selection");
  /* an older firmware: INFO without NTRK, RELOAD without its track byte */
  const o = attachMock({ legacy: true });   /* no NTRK */
  const oi = P[C.INFO](await o.rq(R.info()));
  ok(oi.ntrk === 0 && P[C.RELOAD]([0, 4]).track === 0 && P[C.STEP_CHANGED]([7]).track === 0, "tracks: an older firmware still parses (no tracks)");
  o.teardown();
  teardown();
};

/* ================= editor v3: the mixer (the Tracks tab) ================= */
const editorMixer = async () => {
  const C = E.CMD, P = E.parse, R = E.req, MX = E.mixer;
  const { m, ev, rq, teardown } = attachMock({ watchMs: 1000 });
  const info = P[C.INFO](await rq(R.info()));
  const [PAN, MUTE] = [39, 40];   /* the parameter ids */
  const readMix = () => MX.read(rq, info, { pan: PAN });
  const lastChanged = () => ev.pushes.filter((f) => f.cmd === C.CHANGED).map((f) => P[C.CHANGED](f.a)).at(-1);
  const m0 = await readMix();
  const pans = m0.tracks.map((t) => t.pan);
  ok(m0.ntrk === 4 && m0.tracks.length === 4 && pans[1] === -24 && pans[2] === 20 && m0.tracks[3].engine === info.nengines
    && m0.tracks.every((t) => Number.isInteger(t.level) && [0, 1].includes(t.mute)), "mixer: a read is TRACK plus every track's pan (TRACK_DUMP)");
  /* level and mute of an unselected track, and of the drums (G_DRLVL) */
  const a = await MX.setMix(rq, 2, 70, 1);
  const b = await MX.setMix(rq, 3, 200, 0);
  const m1 = await readMix();
  const td2 = P[C.TRACK_DUMP](await rq(R.trackDump(2)), info);
  ok([a.level, a.mute, b.level, m.state.g[25], m1.tracks[2].level, m1.tracks[2].mute].join() === "70,1,127,127,70,1"
    && td2.p[0] === 70 && td2.p[MUTE] === 1 && m1.sel === 0, "mixer: TRACK_MIX level and mute read back (drums: G_DRLVL, clamped)");
  /* panning another track: it is selected for the SET and the old selection restored, with no RELOAD push */
  ok(await E.startWatch(rq, 3), "mixer: WATCH on");
  const pushes = ev.pushes.length;   /* pushes seen so far */   /* none may come from here on */
  /* (the v3 way: firmware 0.8 lacks TRACK_PARAM) */
  const p2 = await MX.assignPan(rq, 2, 0, PAN, -40);
  const p0 = await MX.assignPan(rq, 0, 0, PAN, 99);
  await settle();
  const m2 = await readMix();
  const d0 = P[C.DUMP](await rq(R.dump()), info);
  ok(p2 === -40 && p0 === 63 && m2.sel === 0 && [m2.tracks[0].pan, m2.tracks[1].pan, m2.tracks[2].pan].join() === "63,-24,-40" && d0.p[PAN] === 63
    && ev.pushes.length === pushes, "mixer: any track's pan by a SET (that track selected for a moment, then back; no push)");
  /* the device's own TRACKS page: the selected track's level pushes CHANGED, a REC arm shows in TRACK */
  m.sim.level(33); m.sim.arm(1);
  await settle();
  const ch = lastChanged();
  const m3 = await readMix();
  ok(!!ch && ch.scope === 0 && ch.id === 0 && ch.value === 33 && m3.tracks[0].level === 33 && m3.tracks[1].armed === 1 && m3.tracks[0].armed === 0,
    "mixer: a level turned on the device (CHANGED) and the REC arm read back");
  await rq(R.track(3));
  m.sim.level(90);   /* now with the drum track selected */
  await settle();
  const chd = lastChanged();
  ok(chd.scope === 1 && chd.id === 25 && chd.value === 90, "mixer: the drum level turned on the device pushes G_DRLVL");
  /* the drum steps hold GM notes, shown and typed by their names */
  const st = [];   /* the drum track's first 16 steps */
  for (let k = 0; k < 16; k++) st.push(P[C.TRACK_STEP](await rq(R.trackStep(3, k))));
  const namesOf = (s, n) => s.notes.slice(0, n).map(E.drumName).join(" ");
  ok(namesOf(st[0], st[0].n) === "KICK CHH" && namesOf(st[4], 2) === "SNARE CHH" && E.drumName(20) === "20",
    "mixer: the mock's drum track has a GM pattern (KICK CHH ...)");
  const gm = Object.values(E.GM_DRUM);
  ok(js(E.parseNotes("kick CHH 49")) === "[36,42,49]" && js(E.parseNotes("C4 SNARE")) === "[60,38]" && E.parseNotes("KICKS") === null
    && gm.length === 47 && new Set(gm).size === 47, "mixer: GM drum names parse (47 unique, 35..81)");
  teardown();
};

/* ================= editor v4: TRACK_PARAM and TRACK_CHANGED ================= */
const editorTrackParam = async () => {
  const C = E.CMD, P = E.parse, R = E.req;
  const PAN = 39, MUTE = 40;
  const { m, rq, ev, sent, teardown } = attachMock({ watchMs: 1000 });
  const info = P[C.INFO](await rq(R.info()));
  const quick = { timeout: 60, retries: 0, quiet: true };
  const answered = (p) => p.then(() => "reply", () => "none");
  const w1 = P[C.WATCH](await rq(R.watch(1)));
  m.sim.param(2, PAN, 11);   /* another track's pan, turned on the device */
  await settle();
  ok(w1.on === 1 && ev.pushes.every((f) => f.cmd !== C.TRACK_CHANGED), "v4: WATCH 1 still answers 1 (and no TRACK_CHANGED is pushed)");
  ok(await E.startWatch(rq, 3) === 3, "v4: WATCH 3 -> 3 (TRACK_PARAM / TRACK_CHANGED known)");
  const tracksSent = sent[C.TRACK] ?? 0, pushes = ev.pushes.length;
  const tp = async (...a) => P[C.TRACK_PARAM](await rq(R.trackParam(...a)));
  const g = await tp(1, PAN);
  const [p2, p1] = [await E.mixer.assignPan(rq, 2, 0, PAN, -40, true), await E.mixer.assignPan(rq, 1, 0, PAN, 99, true)];
  const alg = await tp(1, info.pe0, 50);   /* track 2 is DIGITAL, its ALG 0..7 */
  const lv = await tp(3, 0, -5);
  const sel = P[C.TRACK](await rq(R.track()));
  const td2 = P[C.TRACK_DUMP](await rq(R.trackDump(2)), info);
  await settle();
  ok(g.track === 1 && g.id === PAN && g.value === -24 && p2 === -40 && p1 === 63 && alg.value === 7 && !lv.value && td2.p[PAN] === -40
    && sel.sel === 0 && (sent[C.TRACK] ?? 0) === tracksSent + 1 && ev.pushes.length === pushes,
    "v4: TRACK_PARAM reads and writes other tracks (clamped like SET, the selection kept, no push)");
  ok((await answered(rq(R.trackParam(4, PAN), quick))) === "none", "v4: TRACK_PARAM of a 5th track gets no reply");
  /* changes made on the device: CHANGED for the selected track, TRACK_CHANGED for any other */
  for (const [t, id, v] of [[2, PAN, 30], [3, MUTE, 1], [0, PAN, -7]]) m.sim.param(t, id, v);
  await settle();
  const tc = ev.pushes.filter((f) => f.cmd === C.TRACK_CHANGED).map((f) => P[C.TRACK_CHANGED](f.a));
  const ch = ev.pushes.filter((f) => f.cmd === C.CHANGED).map((f) => P[C.CHANGED](f.a)).at(-1);
  const tcs = tc.map((x) => `${x.track}:${x.id}:${x.value}`).join(" ");
  ok(tcs === `2:${PAN}:30 3:${MUTE}:1` && !!ch && ch.scope === 0 && ch.id === PAN && ch.value === -7 && ev.unknown.length === 0,
    "v4: other tracks' changes push TRACK_CHANGED, the selected one's CHANGED");
  teardown();
  /* firmware 0.8 (v3) answers WATCH 3 with 1 and never TRACK_PARAM: the editor stays on select / restore */
  const o = attachMock({ watchMs: 1000, v3: true });
  P[C.INFO](await o.rq(R.info()));
  const on = await E.startWatch(o.rq, 3);
  const tpOld = await answered(o.rq(R.trackParam(1, PAN), quick));
  const pv = await E.mixer.assignPan(o.rq, 2, 0, PAN, 5, false);   /* false: no TRACK_PARAM */
  ok(on === 1 && tpOld === "none" && pv === 5 && !o.ev.timeouts && !o.ev.unknown.length, "v4: a v3 firmware -> WATCH 1 and no TRACK_PARAM (pan by select / restore)");
  o.teardown();
};

/* ------------------------------------- SET coalescing (SetGate; isod89/sloop-fm1 #97, PR #98, SLOOP 2.6) --- */
function editorSetGate() {
  const g = new E.SetGate(), k = "0:30";            /* (a per-track key: DIV, no track in it) */
  const first = g.user(k, 3, false, 1);
  g.get(k).sent = 3;                                /* (transmitSet: requested 1/8) */
  const dupPending = g.user(k, 3, true, 2);         /* the same value while that request is still out: carried by it */
  const dupDone = g.user(k, 3, false, 3);           /* answered; the controls now under another track: sent again */
  g.get(k).sent = 3;
  const other = g.user(k, 4, true, 4);              /* another value while pending: sent (FrameLink keeps the latest) */
  ok(first && !dupPending && dupDone && other && g.get(k).last === 4,
    "SetGate: a SET equal to the last one is dropped only while it is pending (#97: DIV 1/8 on another track)");
  g.clear();
  ok(g.get(k) === undefined && g.user(k, 3, true, 5), "SetGate: clear() (another track / sound / FM-1): nothing remembered");
  const usesGate = /const sets = new SetGate\(\);/.test(html) && /if \(!sets\.user\(k, v, pendingSet\(k\), performance\.now\(\)\)\) return;/.test(html)
    && !/if \(v === st\.sent\) return;/.test(html);
  const clears = (html.match(/sets\.clear\(\);/g) || []).length >= 2
    && /async function afterSoundSwitch\(msg = "ready"\) \{\n[^\n]*\n  sets\.clear\(\);/.test(html);
  ok(usesGate && clears, "SetGate: handleUserSet goes through it; a connect and every sound / track change clear it");
}

/* ======== editor v5 (SLOOP 2.0): drum lanes, step levels, ratchets ======== */
const editorV5 = async () => {
  const C = E.CMD, P = E.parse, R = E.req;
  const { m, rq, ev, teardown } = attachMock({ watchMs: 1e3 });   /* (the watch is never started here) */
  const info = P[C.INFO](await rq(R.info()));
  ok(info.proto === 7 && info.uids.length === info.nengines && /OPTIMIST/.test(info.version) && info.pcount === 75 && info.gcount === 38 && info.pe0 === 67, "v5/v6: INFO ends with the protocol version (7: ids 2 x 7 bit) and the engine UIDs");
  /* and the firmware agrees: ED_DRUM_STEP is command 33, INFO sends 5, P_CHORD and the master globals as in the mock */
  const ec = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8"), pc = readFileSync(join(HERE, "../firmware/src/core/params.c"), "utf8");
  const enumBody = /enum \{ ED_INFO = 1,([^}]*)\}/.exec(ec)?.[1] ?? "";
  const names = ["ED_INFO"].concat(enumBody.replace(/\/\*[^*]*\*\//g, "").split(",").map((x) => x.trim()).filter((x) => x !== ""));
  const cmdNo = (name) => names.indexOf(name) + 1;
  ok(cmdNo("ED_DRUM_STEP") === C.DRUM_STEP && cmdNo("ED_TRACK_CHANGED") === C.TRACK_CHANGED
    && /ed_b\(7\);\s*\/\* v5: the protocol version/.test(ec) && /ED_BUILD = 49/.test(ec) && C.BUILD === 49, "v5: command numbers and INFO == editor.c");
  const enumNames = (id) => new RegExp(`${id}\\[\\] = \\{([^}]*)\\}`).exec(pc)[1].split(",").map((x) => x.trim().replaceAll('"', ""));
  const descOf = async (scope, id) => P[C.DESC](await rq(R.desc(scope, id)));
  const chord = await descOf(0, 49);
  const gd = [];   /* G 27..31 */
  for (let id = 27; id <= 31; id++) gd.push(await descOf(1, id));
  ok(chord.label === "CHORD" && String(chord.names) === String(enumNames("N_CHORD")) && /\[P_CHORD\] = PE\("CHORD", N_CHORD, 0\)/.test(pc)
    && gd.map((d) => d.label).join() === "DUST,DUCK,FILT,ROLL,NEW" && gd[3].names.join() === (/N_DUR\[DUR_N\] = \{([^}]*)\}/.exec(pc) || ["", ""])[1].replace(/[\s"]/g, "") && gd[3].def === 16 && /#define N_ROLL N_DUR/.test(pc)
    && [/\[G_DUST\] = PD\("DUST", F_PCT, 0, 127, 0\)/, /\[G_FILT\] = PD\("FILT", F_FILT, -64, 63, 0\)/].every((re) => re.test(pc))
    && /\[G_ROLL\] = PE\("ROLL", N_ROLL, DUR_DEF_16\)/.test(pc) && /\[G_NEWPRJ\] = PE\("NEW", N_GO, 0\)/.test(pc),
    "v5: CHORD and the globals DUST DUCK FILT ROLL NEW (mock == params.c)");
  /* how values print (params.c fmt_value) */
  const fv = (fmt, v, max = 127, min = 0) => E.formatValue({ names: [], fmt, max, min }, v).join("");
  const prints = (fmt, max, min, pairs) => pairs.every(([v, want]) => fv(fmt, v, max, min) === want);
  ok(prints(E.F.SWING, 100, 0, [[0, "50%"], [50, "63%"], [100, "75%"]])
    && prints(E.F.FILT, 63, -64, [[0, "OFF"], [-64, "LP100%"], [-32, "LP50%"], [63, "HP100%"]])
    && prints(E.F.PCT, 127, 0, [[127, "100%"], [64, "50%"]]) && fv(E.F.PCT, 60, 120) === "50%", "v5: SWING prints 50..75 %, FILT LP / OFF / HP, PCT of its range");
  /* the LFO's RATE below 0: a note value of the tempo (params.c N_LSYNC, SLOOP 2.6's SYNC), the mock's range as params.c's */
  ok(fv(E.F.LFOHZ, -1, 127, -22) === "4BAR" && fv(E.F.LFOHZ, -16, 127, -22) === "8T" && fv(E.F.LFOHZ, -20, 127, -22) === "1/32" && fv(E.F.LFOHZ, -22, 127, -22) === "1/64"
    && fv(E.F.LFOHZ, 0, 127, -22) === "0.05Hz" && fv(E.F.LFOHZ, 127, 127, -22) === "40.0Hz"
    && fv(E.F.LFOHZ, -23, 127, -25) === "6BAR" && fv(E.F.LFOHZ, -25, 127, -25) === "16BAR" && fv(E.F.DEG, 32) === "90deg"
    && E.lratePos(-25) === -1 && E.lratePos(-1) === -4 && E.lratePos(-22) === -25 && E.lrateVal(-2) === -24 && E.lrateVal(-4) === -1
    && /\[P_LRATE\] = PD\("RATE", F_LFOHZ, -LSYNC_N, 127, 60\)/.test(pc) && /#define LSYNC_N \(DUR_N \+ 3\)\n/.test(readFileSync(join(HERE, "../firmware/src/core/core.h"), "utf8"))
    && /#define DUR_N 22 /.test(readFileSync(join(HERE, "../firmware/src/core/core.h"), "utf8"))
    && html.includes('D("RATE", F.LFOHZ, -25, 127, 60)'), "LFO RATE: -1..-22 4BAR .. 1/64 (synced, the DUR list: 03b676ad), -23..-25 6BAR 8BAR 16BAR (issue 129, by length on a knob), 0..127 Hz; PHS in degrees; the mock's range -25..127 as params.c");
  /* a list value this build leaves out (FM6's ENGINE: DESC names it "", eng_fm6.c fm6_ed_desc): no option, and a
     part stored with it says so; a patch keeps a value the build does not show ("-" with a range) */
  const eng = { fmt: E.F.ENUM, min: 0, max: 2, names: ["", "MARK I", "OPL"] };
  ok(E.formatValue(eng, 1)[0] === "MARK I" && E.formatValue(eng, 0)[0] === "(not in this build)"
    && html.includes('if (d.fmt === F.ENUM && d.names[v - d.min] === "") continue;')
    && html.includes("if (!d || d.max <= d.min || !Number.isFinite(data.p[i])) continue;"),
    "lists: a value not in this build is no option; a patch keeps a hidden value");
  /* a synth step holds its levels and ratchets; a write in the old form clears them, as the firmware does */
  const LVL = 0b11000110, RAT = 0b10000011;
  const w = P[C.STEP_SET](await rq(R.stepSet(3, { n: 2, notes: [60, 67, 0, 0], time: 0, flags: 0, vel: 100, lvl: LVL, rat: RAT })));
  const g = P[C.STEP_GET](await rq(R.stepGet(3)));
  const w2 = P[C.STEP_SET](await rq(R.stepSet(3, { n: 1, notes: [62, 0, 0, 0], time: 0, flags: 0, vel: 90 })));
  const oldFrame = R.stepSet(1, { n: 0, notes: [], time: 2, flags: 0, vel: 0 });
  ok(w.lvl === LVL && g.lvl === LVL && g.rat === RAT && !w2.lvl && !w2.rat && oldFrame[1].length === 9,
    "v5: STEP_SET and STEP_GET carry a level and a ratchet byte (8 bits each); an old step has neither");
  /* the drum track: 16 lanes, each with a level and a ratchet; lane 15 sits in the top bits */
  const d = E.emptyDrum();   /* then lanes 0, 4 and 15 on */
  d.on = [0, 4, 15].reduce((mask, lane) => mask | (1 << lane), 0);
  [[0, 3, 0], [4, 1, 3], [15, 2, 1]].forEach(([lane, lv, rt]) => { d.lvl[lane] = lv; if (rt) d.rat[lane] = rt; });
  const ds = P[C.DRUM_STEP](await rq(R.drumStep(5, d)));
  const dg = P[C.DRUM_STEP](await rq(R.drumStep(5)));
  const [, payload] = R.drumStep(5, d);
  ok(ds.index === 5 && dg.on === d.on && String(dg.lvl) === String(d.lvl) && String(dg.rat) === String(d.rat)
    && payload.length === 14 && payload.every((byte) => byte >= 0 && byte <= 127), "v5: a DRUM_STEP reads back the same (16 lanes, levels, ratchets)");
  /* to the old commands the lanes look like GM notes (the first four; ACC when one is hard), and an old write lands on lanes */
  const old = P[C.TRACK_STEP](await rq(R.trackStep(3, 5)));
  await rq(R.trackStep(3, 6, { n: 2, notes: [38, 46, 0, 0], time: 0, flags: 1, vel: 100 }));
  const d6 = P[C.DRUM_STEP](await rq(R.drumStep(6)));
  ok(old.n === 2 && old.notes.slice(0, 2).join() === "36,46" && old.flags === 1 && d6.on === ((1 << 1) | (1 << 4)) && d6.lvl[1] === 3 && d6.lvl[4] === 3,
    "v5: the drum track seen through TRACK_STEP: lanes and GM notes both ways");
  ok(E.DRUM_LANES.length === 10 && E.DRUM_LANES[0][0] === 36 && E.DRUM_LANES[9][0] === 51 && E.LV_NAMES.join() === "NORM,GHOST,SOFT,HARD",
    "v5: the 10 lanes (kick .. ride: a fresh project's), 4 levels");
  const dc = readFileSync(join(HERE, "../firmware/src/drums/drums.c"), "utf8");
  const inst = ((/enum \{ (INST_KICK[^}]*)\}/.exec(dc) || [])[1] || "").split(",").map((x) => x.trim());
  const inote = ((/INST_NOTE\[INST_N\] = \{([^}]*)\}/.exec(dc) || [])[1] || "").split(",").map((x) => +x);
  const ldef = ((/LANE_DEF_INST\[DRUM_LANES\] = \{([^}]*)\}/.exec(dc) || [])[1] || "").split(",").map((x) => x.trim());
  const lanes = ldef.map((n) => inote[inst.indexOf(n)]);
  ok(lanes.length === 10 && lanes.join() === E.DRUM_LANES.map((x) => x[0]).join(), "v5: lane notes == drums.c LANE_DEF_INST's INST_NOTE");
  /* the kit is the drum track's P_E0 */
  await rq(R.track(3));
  const kit = await descOf(0, info.pe0);
  /* drums.c DRUM_SRC_NAMES: KIT, USR1 (DRUM_SRC_1: SD in SD card builds)..3 (a build with the lanes' pages), then the kits (DRUM_KIT_NAMES, its tail) */
  const dk = ((/DRUM_SRC_NAMES\[\] = \{([^}]*)\}/.exec(dc) || [])[1] || "").split("\n")
    .filter((l) => !l.trim().startsWith("#")).join("\n").replace(/^\s*"KIT", (?:"USR1"|DRUM_SRC_1), "USR2", "USR3",/, "")
    .replace(/(DS_XKIT_NAME_LIST)[\s\S]*/, "$1");  /* (after the kits: the X0X voices a lane can play) */
  const gen = join(HERE, "..", "build", "gen", "felucca_drumkits.h");
  const genText = existsSync(gen) ? readFileSync(gen, "utf8") : null;
  const dsList = genText == null ? null : ((/#define DS_KIT_NAME_LIST (.*)/.exec(genText) || [])[1] || "");
  const dxList = genText == null ? null : ((/#define DS_XKIT_NAME_LIST (.*)/.exec(genText) || [])[1] || "");
  const fwKits = dsList == null ? null : dk.replace("DS_KIT_NAME_LIST", dsList).replace("DS_XKIT_NAME_LIST", dxList)
    .replace(/\/\*[\s\S]*?\*\//g, "").split(",").map((x) => x.trim().replace(/"/g, "")).filter((x) => x);
  ok(kit.label === "KIT" && kit.names[5] === "808" && kit.names.length === kit.max + 1 && (fwKits === null || String(fwKits) === String(kit.names)),
    `v5: the drum track's KIT list (${kit.names.length} kits${fwKits ? ", the same as drums.c" : ""})`);
  /* the last byte of TRACK is the solo mask */
  m.state.solo = 1 | 4;   /* tracks 1 and 3 */
  const tr = P[C.TRACK](await rq(R.track()));
  ok(tr.solo === 5 && tr.sel === 3 && tr.tracks.length === 4, "v5: TRACK tells which tracks are soloed");
  ok(ev.unknown.length === 0, "v5: every reply matched its request");
  teardown();   /* this mock is finished */
  /* firmware 0.8 (v3): no DRUM_STEP, no protocol byte in INFO, steps without the two extra bytes */
  const o = attachMock({ v3: true }), oldQ = { timeout: 60, retries: 0, quiet: true };
  const oi = P[C.INFO](await o.rq(R.info()));
  const os = P[C.STEP_GET](await o.rq(R.stepGet(0)));
  const nd = await o.rq(R.drumStep(0), oldQ).then(() => "reply", () => "none");
  ok(oi.proto === 0 && typeof os.lvl === "undefined" && nd === "none", "v5: an older firmware -> proto 0 and no DRUM_STEP (the editor stays on GM notes)");
  o.teardown();   /* closes the v3 mock */
};

/* ------------------------------------------- drum lanes and user kits (36..42) --- */
/* ------------------------------- the kit editor: sources (50), what a lane shows (51), start, audition --- */
async function editorKitEditor() {
  const C = E.CMD;
  const src = readFileSync(join(HERE, "../firmware/src/io/editor/ed_dsrc.c"), "utf8");
  ok(/ED_DRUM_SRCS = 50, ED_DRUM_SHOW/.test(src) && C.DRUM_SRCS === 50 && C.DRUM_SHOW === 51 && /#define ED_SRC_PAGE 24u/.test(src),
    "kit: command numbers 50 / 51 == ed_dsrc.c (24 sources a page)");
  const { m, rq, link, ev, teardown } = attachMock({});
  const info = await infoOf(rq);
  /* the device's list: KIT, USR1..3, every kit, each with its kind (paged: 43 sources in two replies) */
  const list = await E.readDrumSources(rq);
  const K = E.SRC_KIND, names = E.DRUM_KIT_NAMES;
  ok(list.length === 4 + names.length && list[0].src === 0 && list[0].kind === K.KIT && list[1].kind === K.USR && list[3].name === "USR3"
    && list[4].src === 16 && list[4].kind === K.SAMPLED && list[9].name === "808" && list[9].kind === K.SYNTH
    && list.filter((s) => s.kind === K.X0X).every((s) => /^X(0X|[89] )/.test(s.name) && !s.built) && list.filter((s) => s.kind === K.SAMPLED).length === 5,
    "kit: DRUM_SRCS read in pages (src, kind, name; X0X kits not built here)");
  const g = E.srcGroups(list);
  const syn = g.filter((x) => x.key === "grpSynth");
  ok(g[0].key === "grpKit" && g[1].key === "grpUsr" && g[2].key === "grpSampled" && g[g.length - 1].key === "grpX0X"
    && syn[0].style === "classic" && syn[0].items.map((s) => s.name).join() === "808,909,606,80S,VINTAGE"
    && g.reduce((n, x) => n + x.items.length, 0) === list.length && !syn.some((x) => x.style === "more"),
    "kit: the source groups (this kit, your samples, sampled, synth by style, X0X), every source once");
  ok(E.srcGroups([...list, { src: 99, kind: K.SYNTH, built: true, name: "NEWKIT" }]).some((x) => x.style === "more" && x.items[0].name === "NEWKIT")
    && E.srcGroups([{ src: 70, kind: K.X0X, built: true, name: "X9 BD" }])[0].key === "grpX0X",
    "kit: a new kit the editor does not know goes by its kind (synth: More; an X0X voice: X0X machines)");
  /* what a lane shows: the kit (808, synthesised) all 8; a sampled kit's sound TUNE DECAY CUT LEVEL; a user sample + HIT START LEN */
  const lanes = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(null, true)));
  lanes.lanes[2] = { ...lanes.lanes[2], src: 16 };
  lanes.lanes[3] = { ...lanes.lanes[3], src: 2, hit: 3 };
  await rq(E.req.drumLanes(lanes, true));
  const s0 = await E.readDrumShow(rq, 0), s2 = await E.readDrumShow(rq, 2), s3 = await E.readDrumShow(rq, 3);
  const kit = E.parse[C.TRACK_PARAM](await rq(E.req.trackParam(3, info.pe0))).value;
  ok(s0.mask === 0xFF && !s0.usr && s2.mask === 0b10100011 && !s2.usr && s3.mask === 0b10100011 && s3.usr
    && [0, 2, 3].every((l, i) => js(E.laneShowGuess(lanes.lanes[l], list, kit)) === js([s0, s2, s3][i]).replace(/"lane":\d+,/, "").replace(/,"name":"[^"]*"/, ""))
    && s0.name === "KICK" && s3.name === E.DRUM_LANES[3][1],
    "kit: DRUM_SHOW (kit all 8; sampled TUNE DECAY CUT LEVEL; a user sample + HIT START LEN) == the older-firmware guess");
  ok(E.laneKind(lanes.lanes[0], list, kit) === K.SYNTH && E.laneKind(lanes.lanes[2], list, kit) === K.SAMPLED && E.laneKind(lanes.lanes[3], list, kit) === K.USR
    && E.KIND_TAG.join() === "KIT,USR,SMP,SYN,X0X", "kit: a lane's kind (its source's; KIT: the project's kit) and the tile tags");
  ok(!E.laneEdited(E.emptyLane()) && E.laneEdited(lanes.lanes[2]) && E.laneEdited({ ...E.emptyLane(), ofs: [0, 0, 0, 0, 0, 0, 0, -1] })
    && E.laneEdited({ ...E.emptyLane(), snd: { rev: 4, dly: 0, cho: 4 } }), "kit: a lane edited away from the kit (source, offset, send)");
  /* a factory kit as the start: the drum track's KIT, every lane back to it (sends TRK / 0) */
  lanes.lanes[5] = { ...lanes.lanes[5], ofs: [3, 0, 0, 0, 0, 0, 0, 0], snd: { rev: 9, dly: 1, cho: 2 } };
  await rq(E.req.drumLanes(lanes, true));
  const st = await E.kitStartFactory(rq, info, 20, true);
  const td = E.parse[C.TRACK_DUMP](await rq(E.req.trackDump(3)), info);
  ok(td.p[info.pe0] === 20 && st.ukit === 0 && st.lanes.every((l) => !E.laneEdited(l)), "kit: start from a factory kit (KIT 20 = DISCO, every lane as the kit)");
  /* user kits: store the lanes into KIT 3, start from it again */
  lanes.lanes[1] = { ...E.emptyLane(), src: 16 + 7, ofs: [-2, 0, 0, 0, 0, 0, 0, 0] };
  await rq(E.req.drumLanes({ ...st, lanes: st.lanes.map((l, i) => (i === 1 ? lanes.lanes[1] : l)) }, true));
  const so = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(2, 2)));
  await E.kitStartFactory(rq, info, 6, true);
  const lo = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(2, 0)));
  const after = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(null, true)));
  ok(so.rc === 0 && lo.rc === 0 && after.ukit === 3 && after.lanes[1].src === 23 && after.lanes[1].ofs[0] === -2,
    "kit: save to KIT 3 (UKIT_OP 2), start from it again (UKIT_OP 0)");
  /* audition: a note on the drum channel (GLO > DRUMS CH), else channel 16 with the drum track selected */
  ok(E.auditionChannel(10, false) === 9 && E.auditionChannel(0, true) === 15 && E.auditionChannel(0, false) === -1
    && js(E.auditionMsgs(1, 9)) === js([[0x99, 38, 100], [0x89, 38, 0]]), "kit: audition channel and the note of a lane (lane 2, SNARE = 38)");
  const sent = E.auditionMsgs(4, 9);
  link.sendRaw(sent[0]); link.sendRaw(sent[1]);
  const p = await rq(E.req.ping());
  ok(js(m.state.notes) === js(sent) && p && !ev.unknown.length && !ev.timeouts, "kit: the notes reach the device between frames (no reply, no stray frame)");
  /* knobs: a drag of 200 px turns the whole range; Shift: a step per 6 px */
  ok(E.knobValue(0, 100, -64, 63, false) === 63 && E.knobValue(0, -50, -64, 63, false) === -32 && E.knobValue(0, 12, -64, 63, true) === 2
    && E.knobValue(-1, 400, -1, 31, false) === 31, "kit: knob drag values (range over 200 px, fine 6 px a step, clamped)");
  teardown();
  /* older firmware (no 50 / 51): the list from the KIT names, kinds by place and name; no reply, no timeout reported */
  const o = attachMock({ dsrc: false });
  await infoOf(o.rq);
  const none = await E.readDrumSources(o.rq), show = await E.readDrumShow(o.rq, 0);
  const fb = E.srcFallback(names);
  ok(none === null && show === null && o.ev.timeouts === 0 && js(fb.map((s) => [s.src, s.kind])) === js(list.map((s) => [s.src, s.kind])),
    "kit: older firmware: no DRUM_SRCS / DRUM_SHOW, the list from the names (same groups)");
  o.teardown();
  /* the page itself: grouped sources, knobs with a slider role, one lane at a time */
  ok(html.includes('el("optgroup"') && html.includes('role: "slider"') && html.includes('id="klanes"') && html.includes('id="klane"')
    && html.includes('"aria-valuetext"') && /grpSynth: "Synth kits"/.test(html) && /grpX0X: "X0X machines"/.test(html),
    "kit: the page has the grouped picker, knobs (role slider, value text), the lane tiles and panel");
}

/* ------------------------------------- the Mix tab's sends (FX page: DIST CHO DLY REV, FX bypass) --- */
async function editorMixSends() {
  const C = E.CMD, FX = [33, 34, 35, 36], FXOFF = 50;
  const ec = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8");
  const e9s = readFileSync(join(HERE, "../firmware/src/io/editor/ed_sync9.c"), "utf8");
  ok(!/ED_TIDS|ED_TRACK_CHANGED\);/.test(ec) && /int16_t p\[NTRK\]\[P_COUNT\]/.test(e9s),
    "mix: the sends, the bypass and every FX slot's amount come with v9's PARAMS (every value of every track, ed_sync9.c); TRACK_CHANGED is no longer pushed (2026-10-19)");
  const { m, rq, ev, teardown } = attachMock({ watchMs: 1000 });
  const info = await infoOf(rq);
  const labels = [];
  for (const id of [...FX, FXOFF]) labels.push(E.parse[C.DESC](await rq(E.req.desc(0, id))).label);
  ok(labels.join() === "DST,CHO,DLY,REV,FX", "mix: the FX page's ids by label (DST CHO DLY REV, FX)");
  await E.startWatch(rq, 3);
  const a = await E.mixer.setParam(rq, 2, 0, 36, 90, true, "fx3:2");
  const b = await E.mixer.setParam(rq, 1, 0, 33, 300, true, "fx0:1");
  const c = await E.mixer.setParam(rq, 2, 0, FXOFF, 1, true, "fxoff:2");
  const mx = await E.mixer.read(rq, info, { pan: 39, fx: FX, fxoff: FXOFF });
  ok(a === 90 && b === 127 && c === 1 && mx.tracks[2].fx[3] === 90 && mx.tracks[1].fx[0] === 127 && mx.tracks[2].fxoff === 1 && mx.tracks[0].fxoff === 0
    && mx.sel === 0 && mx.tracks.every((x) => x.fx.length === 4), "mix: sends of any track (TRACK_PARAM, clamped), read back with the strips");
  const seenBefore = ev.pushes.length;
  m.sim.param(1, 35, 44);
  m.sim.param(0, 34, 12);
  await sleep(10);
  const tc = ev.pushes.slice(seenBefore).filter((f) => f.cmd === C.TRACK_CHANGED).map((f) => E.parse[C.TRACK_CHANGED](f.a));
  const ch = ev.pushes.slice(seenBefore).filter((f) => f.cmd === C.CHANGED).map((f) => E.parse[C.CHANGED](f.a));
  ok(tc.length === 1 && tc[0].track === 1 && tc[0].id === 35 && tc[0].value === 44 && ch.length === 1 && ch[0].id === 34 && ch[0].value === 12,
    "mix: a send moved on the device: TRACK_CHANGED (another track), CHANGED (the selected one)");
  /* the drum strip's send row: the selected sound's sends, DRUM_LANE v2 (the drum track has no REV of its own) */
  const dl0 = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(null, true)));
  const dr = E.parse[C.DRUM_LANE](await rq(E.req.drumLane(2, { ...dl0.lanes[2], snd: { rev: 20, dly: 3, cho: 0 } }, true)));
  ok(dr.lane === 2 && dr.snd.rev === 20 && dr.snd.dly === 3 && m.state.dl[204 + 6] === 20 && m.state.dl[204 + 7] === 3 && m.state.dl[204] === 0,
    "mix: a drum sound's sends from the strip (DRUM_LANE v2: that lane only; the others as they are, dry)");
  teardown();
  /* firmware 0.8 (v3): no TRACK_PARAM: a send of another track by selecting it for a moment */
  const o = attachMock({ v3: true });   /* the v3 mock: no TRACK_PARAM */
  await infoOf(o.rq);
  const v = await E.mixer.setParam(o.rq, 2, 0, 35, 20, false);
  const td = E.parse[C.TRACK_DUMP](await o.rq(E.req.trackDump(2)), info);
  const sel = E.parse[C.TRACK](await o.rq(E.req.track())).sel;
  ok(v === 20 && td.p[35] === 20 && sel === 0, "mix: v3 firmware: a send of another track by select / restore");
  o.teardown();
}

/* ------------------------------------- v10: the FX slots (86 FX, 87 FX_PUSH, INFO tag 0x56; ed_fxs.c) --- */
async function editorFxSlots() {
  const C = E.CMD, T = E.FXT;
  const ef = readFileSync(join(HERE, "../firmware/src/io/editor/ed_fxs.c"), "utf8"), fs = readFileSync(join(HERE, "../firmware/src/fx/fx_slots.c"), "utf8");
  ok(/ED_FX = 86, ED_FX_PUSH = 87/.test(ef) && C.FX === 86 && C.FX_PUSH === 87 && /ed_b\(0x56\)/.test(ef)
    && /enum \{ FXT_NONE, FXT_DIST, FXT_CHO, FXT_DLY, FXT_REV, FXT_COMP, FXT_FILT,\s+FXT_FOLD, FXT_FUZZ, FXT_PHSR, FXT_FLNG, FXT_FRMT, FXT_WIDE,[^\n]*\n\s+FXT_CHRS, FXT_ECHO,[^\n]*\n\s+FXT_GATE,[^\n]*\n\s+FXT_DUST,[^\n]*\n\s+FXT_JUNO,[^\n]*\n\s+FXT_EQ3,[^\n]*\n\s+FXT_SFLD, FXT_WRAP, FXT_RECT, FXT_HARM, FXT_RING, FXT_SUBO, FXT_SLEW,[^\n]*\n[^\n]*\n[^\n]*\n\s+FXT_TAPE, FXT_SPIT,[^\n]*\n\s+FXT_XDLY,[^\n]*\n[^\n]*\n\s+FXT_EXGN_ID,[^\n]*\n[^\n]*\n\s+FXT_ROOM,[^\n]*\n\s+FXT_TDLY,[^\n]*\n\s+FXT_N \}/.test(fs)
    && T.NONE === 0 && T.DIST === 1 && T.CHO === 2 && T.DLY === 3 && T.REV === 4 && T.COMP === 5 && T.FILT === 6
    && T.FOLD === 7 && T.FUZZ === 8 && T.PHSR === 9 && T.FLNG === 10 && T.FRMT === 11 && T.WIDE === 12
    && T.CHRS === 13 && T.ECHO === 14 && T.GATE === 15 && T.DUST === 16 && T.JUNO === 17 && T.EQ3 === 18
    && T.SFLD === 19 && T.WRAP === 20 && T.RECT === 21 && T.HARM === 22 && T.RING === 23 && T.SUBO === 24 && T.SLEW === 25
    && T.TAPE === 26 && T.SPIT === 27 && T.XDLY === 28 && T.EXGN === 29 && T.ROOM === 30 && T.TDLY === 31 && E.FXT_NAMES.length === 32,
    "fx slots: commands 86 / 87 and tag 0x56 == ed_fxs.c, the type ids == fx_slots.c FXT_*");
  ok(js(E.fxsLoad([1, 2, 3, 4], 1, 4)) === js([1, 4, 3, 2]) && js(E.fxsLoad([1, 2, 3, 4], 0, 5)) === js([5, 2, 3, 4])
    && js(E.fxsLoad([1, 2, 0, 4], 2, 0)) === js([1, 2, 0, 4]) && js(E.fxsLoad([1, 0, 3, 4], 1, 0)) === js([1, 0, 3, 4])
    && js(E.fxsLoad([1, 0, 3, 4], 3, 0)) === js([1, 0, 3, 0]), "fx slots: fxsLoad swaps as the device's fxs_load (a type held elsewhere trades places; empty never swaps)");
  /* an older firmware: no tag, no FX state, the CMP id kept only with the tag */
  {
    const { rq, teardown } = attachMock({});
    const info = await infoOf(rq);
    ok(E.sectionsShown({ pat: null }) && !E.sectionsShown({ pat: { slots: 16, scenes: 16 } }), "sections: shown on a firmware without PATTERNS (INFO tag 0x55 absent), hidden where a project owns its scenes");
    ok(info.fxs === null && await E.readFx(rq, info) === null && !E.keptIds(info).has(75), "fx slots: a firmware without tag 0x56: no FX state (the strips as before)");
    teardown();
  }
  const { m, rq, ev, teardown } = attachMock({ fxs: true, watchMs: 1000 });
  const info = await infoOf(rq);
  const cmp = E.parse[C.DESC](await rq(E.req.desc(0, 75)));
  ok(info.pcount === 76 && info.fxs && info.fxs.types.map((x) => `${x.id}:${x.kind}:${x.amt}:${x.lane}`).join() === "1:1:33:19,2:0:34:18,3:0:35:17,4:0:36:16,5:1:75:20"
    && cmp.label === "CMP" && cmp.max === 127 && E.keptIds(info).has(75) && E.fxType(info, T.FILT) === null,
    "fx slots: INFO tag 0x56 (the types built: kind, amount id, SOUND 3 id), CMP at 75, kept by a sound load");
  let f = await E.readFx(rq, info);
  ok(f && js(f.slots) === js([1, 2, 3, 4]) && js(f.cset) === js([1, 4, 6]) && f.dist.length === 16 && f.comp.length === 16 && f.op === 0,
    "fx slots: FX op 0: the default layout DST CHO DLY REV, the COMP settings, 16 + 16 sounds' inserts");
  f = E.parse[C.FX](await rq(E.req.fx(1, E.fxsLoad(f.slots, 0, T.COMP))));
  const pages = await E.readDevicePages(rq), fxp = pages.find((p) => p.title === "FX");
  ok(f.op === 1 && js(f.slots) === js([5, 2, 3, 4]) && js(m.state.fx.slots) === js([5, 2, 3, 4]) && js(fxp.ids.slice(0, 4)) === js([75, 34, 35, 36])
    && [0, 1, 2, 3].map((k) => E.fxSlotAmt(info, f.slots, k)).join() === "75,34,35,36",
    "fx slots: FX op 1 loads CMP into S1 (DIST unloaded, kept); the FX page's ids follow the slots (PAGES)");
  f = E.parse[C.FX](await rq(E.req.fx(1, [4, 4, 0, 9])));
  ok(js(f.slots) === js([4, 0, 0, 0]), "fx slots: FX op 1 as fxs_set (a type twice: its later slot empty; an unknown id: empty)");
  f = E.parse[C.FX](await rq(E.req.fx(2, [9, 2, 3])));
  const g = E.parse[C.FX](await rq(E.req.fx(3, [5, 1, 90])));
  ok(js(f.cset) === js([7, 2, 3]) && g.comp[5] === 90 && g.dist[5] === 0 && m.state.fx.comp[5] === 90, "fx slots: FX op 2 (RATIO ATK REL, clamped), op 3 (a drum sound's COMP)");
  await rq(E.req.fx(1, [1, 2, 3, 4]));
  /* the mixer's strips: every track's values kept; the drum bus's amounts are the drum track's */
  await rq(E.req.trackParam(3, 75, 64));
  const mx = await E.mixer.read(rq, info, { pan: 39, fx: [75, 34, null, 36], fxoff: 50 });
  ok(mx.tracks[3].fx[0] === 64 && mx.tracks[3].fx[2] === null && mx.tracks.every((x) => x.p.length === 76), "fx slots: the mixer reads every track's values (an empty slot: null; the drum bus's CMP)");
  /* DRUM_SHOW flag 4: this sound has no per-sound DIST / COMP (an X0X kit's), the device says so */
  const sh0 = E.parse[C.DRUM_SHOW](await rq(E.req.drumShow(0)));
  await rq(E.req.trackParam(3, 67, 37));          /* the drum track's kit: X0X 909 */
  const sh1 = E.parse[C.DRUM_SHOW](await rq(E.req.drumShow(0)));
  await rq(E.req.trackParam(3, 67, 5));
  const sh2 = E.parse[C.DRUM_SHOW](await rq(E.req.drumShow(1)));
  ok(sh0.noIns === false && sh1.noIns === true && sh2.noIns === false && /bit 2 \(2026-10\)/.test(readFileSync(join(HERE, "../firmware/src/io/editor/ed_dsrc.c"), "utf8")),
    "fx slots: DRUM_SHOW flags bit 2 (no per-sound inserts) is set for a lane on an X0X kit only");
  ok(/if \(dev\.fx && !sh\.noIns && !fxpOn\(\)\) for \(const \[f, ty\] of \[\["dist", FXT\.DIST\], \["comp", FXT\.COMP\]\]\)/.test(html) && /laneNoIns\(kl\.sel\)/.test(html),
    "fx slots: the lane popup has DST / CMP (setLaneIns) on a firmware without FXP (with it: the lane's two slots), hidden where the device says no inserts");
  /* v9 push: a slot loaded on the device, a sound's insert */
  await E.startWatch(rq);
  const n0 = ev.pushes.length;
  m.sim.fxSlot(2, T.REV);
  m.sim.fxIns(3, 0, 70);
  await sleep(20);
  const ps = ev.pushes.slice(n0).filter((p) => p.cmd === C.FX_PUSH).map((p) => E.parse[C.FX_PUSH](p.a));
  ok(ps.length === 2 && js(ps[0].slots) === js([1, 2, 4, 3]) && ps[1].dist[3] === 70 && ps[1].op === 0, "fx slots: FX_PUSH (v9): a slot loaded on the device (a swap), a sound's DIST");
  teardown();
}

/* ------------------------------------- the Sound tab from the device's pages (52 PAGES) --- */
/* v13 FXP (cmd 94, firmware ed_fxp.c): every owner's slots and parameters; the mock's table is the firmware's (tests/fxp_table.json) */
/* the v13 commands a firmware may leave out (the builder's ED_* items, firmware/src/io/editor/ed_*.c): the INFO has no tag, the command no reply, the others unharmed */
async function editorV13Optional() {
  const C = E.CMD;
  const ITEMS = [   /* [mock key, INFO key, builder item, a request the device answers when the item is built] */
    ["fxp", "fxp", "ED_FXP", () => E.req.fxpGet(0)], ["dlan", "dlan", "ED_DLAN", () => E.req.dlanVals(0, 0)], ["scrn", "scrn", "ED_SCRN", () => E.req.scrnLine(0, 0)],
    ["songc", "songc", "ED_SONG", () => E.req.songcGet()], ["tools", "tools", "ED_TOOLS", () => E.req.toolsGet()], ["scrs", "scrs", "ED_SCRS", () => E.req.scrsInfo(0, 0, 127, 127)],
    ["fav", "fav", "ED_FAVS", () => E.req.favGet(0)], ["scope", "scope", "ED_SCOPE", () => E.req.scope(0)]];
  const quiet = { timeout: 100, retries: 0, quiet: true };
  const all = (o) => attachMock({ fxs: true, ...Object.fromEntries(ITEMS.map(([mk]) => [mk, true])), ...o });   /* (every key given: none follows its group) */
  {   /* everything built: every tag, every command answers */
    const { rq, teardown } = all({});
    const info = await infoOf(rq);
    ok(ITEMS.every(([, k]) => info[k]), "v13 optional: every builder item built: INFO carries the eight tags 0x57..0x5E");
    let answered = 0;
    for (const [, , , r] of ITEMS) answered += await rq(r(), quiet).then(() => 1, () => 0);
    ok(answered === 8, "v13 optional: every command answers");
    teardown();
  }
  for (const [mk, ik, item, r] of ITEMS) {   /* each one left out alone */
    const { rq, teardown } = all({ [mk]: false });
    const info = await infoOf(rq);
    const others = ITEMS.filter((x) => x[1] !== ik);
    ok(!info[ik] && others.every(([, k]) => info[k]), `v13 optional: ${item} left out: INFO has no ${ik} tag, the other seven stay`);
    ok(await rq(r(), quiet).then(() => false, () => true), `v13 optional: ${item} left out: its command gets no reply`);
    let answered = 0;
    for (const [, , , r2] of others) answered += await rq(r2(), quiet).then(() => 1, () => 0);
    ok(answered === 7, `v13 optional: ${item} left out: the other seven commands still answer`);
    teardown();
  }
  {   /* all eight left out: a v10 FX device still (the older FX command), nothing of v13 */
    const { rq, teardown } = attachMock({ fxs: true, fxp: false, scrn: false });
    const info = await infoOf(rq);
    ok(ITEMS.every(([, k]) => !info[k]) && info.fxs, "v13 optional: all eight left out: no v13 tag, the v10 FX slots (tag 0x56) stay");
    teardown();
  }
}
async function editorFxp() {
  const C = E.CMD, T = E.FXT, P = E.parse[C.FXP];
  const ef = readFileSync(join(HERE, "../firmware/src/io/editor/ed_fxp.c"), "utf8"), fs = readFileSync(join(HERE, "../firmware/src/fx/fx_slots.c"), "utf8");
  const gold = JSON.parse(readFileSync(join(HERE, "../tests/fxp_table.json"), "utf8"));
  ok(C.FXP === 94 && /ED_FXP = 94/.test(ef) && /ed_b\(0x57\)/.test(ef) && E.FXP.N === 25 && /FXP_NOWN \(FXP_LANE0 \+ DRUM_LANES\)/.test(ef)
    && /define FXP_MST NTRK/.test(ef) && /define FXP_USB \(NTRK \+ 1u\)/.test(ef) && /define FXP_RET0 \(NTRK \+ 2u\)/.test(ef) && /define FXP_LANE0 \(NTRK \+ 5u\)/.test(ef)
    && E.FXP.MST === 4 && E.FXP.USB === 5 && E.FXP.RET0 === 6 && E.FXP.LANE0 === 9, "fxp: command 94, tag 0x57 and the owner numbers == ed_fxp.c");
  /* EQ3's crossovers: the editor's Hz tables are the firmware's */
  const tab = (n) => [...fs.match(new RegExp(`static const uint16_t ${n}\\[61\\] = \\{([^}]*)\\}`))[1].matchAll(/\d+/g)].map((m) => +m[0]);
  ok(js(E.EQ_FL_HZ) === js(tab("EQ_FL_HZ")) && js(E.EQ_FH_HZ) === js(tab("EQ_FH_HZ")), "fxp: EQ3's FREQ L / FREQ H tables == fx_slots.c");
  ok(js(sortDeep(JSON.parse(JSON.stringify(E.FXP_TABLE)))) === js(sortDeep(gold)), "fxp: the mock's table (FXP_TABLE) == tests/fxp_table.json, the firmware host test's golden");
  const { m, rq, ev, teardown } = attachMock({ fxs: true, fxp: true, scrn: true, watchMs: 1000 });
  const info = await infoOf(rq);
  ok(info.fxp && info.fxp.usb && info.fxp.owners === 25 && info.fxs, "fxp: INFO tag 0x57: the USB input is built, 25 owners");
  const lay = async (ow) => P(await rq(E.req.fxpGet(ow)));
  let l = await lay(0);
  ok(l.op === 0 && l.ow === 0 && js(l.slots) === js([{ type: 1, n: 1 }, { type: 6, n: 1 }]) && E.fxpAllows(l, T.EQ3) && E.fxpAllows(l, T.NONE) && E.fxpAllows(l, T.CHO) && E.fxpAllows(l, T.DLY) && E.fxpAllows(l, T.REV)
    && !E.fxpAllows(l, T.CHRS) && /define FXT_INSLOT \(FXT_INSERT \| FXT_SENDS\)/.test(fs) && /fxpOk.*FXT_BUILT & FXT_INSLOT|return FXT_BUILT & FXT_INSLOT/.test(ef),
    "fxp: GET T1: S1 DIST, S2 FILT, one parameter each; a track slot may hold the inserts and, since the 2026-10-29 unification, CHO DLY REV too (fx_slots.c: FXT_INSLOT = FXT_INSERT | FXT_SENDS, 'CHO DLY REV are a send bus in a master return and an insert in a track's or the master's slot'), but not the aliases CHRS ROOM TDLY (no slot holds them)");
  l = await lay(6);
  ok(js(l.slots) === js([{ type: 2, n: 1 }]) && l.line === 0 && E.fxpAllows(l, T.CHO) && E.fxpAllows(l, T.EQ3) && !E.fxpAllows(l, T.GATE), "fxp: GET R1: the chorus, RET only, on line 0; any insert but GATER too");
  ok((await lay(5)).slots.length === 3 && (await lay(4)).slots[1].type === T.COMP && (await lay(9)).slots[0].type === T.DIST, "fxp: the USB input has three slots (the third its values), the master S2 DYN, a drum sound S1 DIST");
  ok(await rq(E.req.fxpGet(25), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true), "fxp: an owner past the table: no reply");
  /* a type into a slot: swap, parameters from the device */
  let r = P(await rq(E.req.fxpType(1, 0, T.EQ3)));
  ok(r.op === 1 && r.slots[0].type === T.EQ3 && r.slots[0].n === 6, "fxp: TYPE EQ3 into T2's S1: six parameters");
  const cache = new Map();
  let ps = await E.readFxpSlot(rq, 1, 0, T.EQ3, 6, cache);
  ok(js(ps.map((x) => x.d.label)) === js(["LO", "MID", "HI", "ON", "FREQ L", "FREQ H"]) && js(ps.map((x) => x.v)) === js([0, 0, 0, 1, 32, 28]) && cache.size === 6
    && ps[0].d.min === -31 && ps[0].d.max === 6 && ps[3].d.fmt === E.F.ENUM && js(ps[3].d.names) === js(["OFF", "ON"]), "fxp: EQ3's parameters: LO MID HI ON FREQ L FREQ H, their ranges and defaults");
  ok(E.fxpFmt(ps[0].d, -31)[0] === "KILL" && E.fxpFmt(ps[0].d, 3).join(" ") === "+3 dB" && E.fxpFmt(ps[4].d, 32).join(" ") === "250 Hz" && E.fxpFmt(ps[5].d, 28).join(" ") === "2.5 kHz"
    && E.fxpFmt(ps[5].d, 60).join(" ") === "12 kHz" && E.fxpFmt(ps[4].d, 60).join(" ") === "1.0 kHz", "fxp: EQ3 values as the device shows them (KILL, dB, Hz, kHz)");
  r = P(await rq(E.req.fxpSet(1, 0, 0, -100)));
  ok(r.op === 4 && r.value === -31 && P(await rq(E.req.fxpVals(1, 0))).vals[0] === -31, "fxp: SET clamps to the range (KILL)");
  r = P(await rq(E.req.fxpType(1, 1, T.EQ3)));
  ok(js(r.slots.map((x) => x.type)) === js([T.FILT, T.EQ3]), "fxp: EQ3 into S2 while S1 holds it: the two swap (S1 gets S2's FILT)");
  /* DYN: threshold and its settings; the master's S2 */
  r = P(await rq(E.req.fxpGet(4)));
  ps = await E.readFxpSlot(rq, 4, 1, r.slots[1].type, r.slots[1].n, new Map());
  ok(js(ps.map((x) => x.d.label)) === js(["THRS", "RATIO", "ATK", "REL", "GAIN", "CEIL"]) && ps[1].d.names.length === 8, "fxp: the master's DYN: THRS RATIO ATK REL GAIN CEIL, the enums' names");
  /* the returns: a type another return holds swaps; the line follows */
  r = P(await rq(E.req.fxpType(7, 0, T.FLNG)));
  const r1 = await lay(6), r3 = await lay(8);
  ok(r.slots[0].type === T.FLNG && r.slots[0].n === 2 && r.line === 1 && r1.slots[0].type === T.CHO && r3.slots[0].type === T.REV, "fxp: FLNG into R2 (the delay's place): RET and the amount, the first free line");
  r = P(await rq(E.req.fxpType(8, 0, T.CHO)));
  ok(r.slots[0].type === T.CHO && (await lay(6)).slots[0].type === T.REV && (await lay(6)).line === 2, "fxp: CHO into R3 swaps with R1 (REV moves to R1, on its own line)");
  /* the USB input's values, a drum sound's amount */
  ps = await E.readFxpSlot(rq, 5, 2, 0, 7, cache);
  ok(js(ps.map((x) => x.d.label)) === js(["VOLUME", "PAN", "MUTE", "FX ON", "REV", "DLY", "CHO"]), "fxp: the USB input's own values: VOLUME PAN MUTE FX ON REV DLY CHO");
  await rq(E.req.fxpType(10, 0, T.FOLD));
  r = P(await rq(E.req.fxpSet(10, 0, 0, 300)));
  ok(r.value === 127 && js((await lay(10)).slots.map((x) => x.type)) === js([T.FOLD, T.COMP]), "fxp: a drum sound's slot takes FOLD, its amount clamps");
  /* v13 DLAN (cmd 95, ed_dlan.c): a lane's PAN MUTE SOLO SEQ MUTE, its LFO, a track's sequencer mute */
  const D = E.parse[C.DLAN], ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_dlan.c"), "utf8");
  ok(C.DLAN === 95 && /ED_DLAN = 95/.test(ed) && /ed_b\(0x58\)/.test(ed) && info.dlan && info.dlan.groups === 3, "dlan: command 95, tag 0x58 == ed_dlan.c; INFO says 3 groups");
  const dl = async (g, l) => { const n = D(await rq(E.req.dlanGet(g, l))).n, o = []; for (let i = 0; i < n; i++) o.push(D(await rq(E.req.dlanDesc(g, l, i))).desc); return { n, o, vals: D(await rq(E.req.dlanVals(g, l))).vals }; };
  let x = await dl(0, 3);
  ok(x.n === 4 && js(x.o.map((d) => d.label)) === js(["PAN", "MUTE", "SOLO", "SEQ MUTE"]) && x.o[0].min === -64 && x.o[0].max === 63 && js(x.vals) === js([0, 0, 0, 0]), "dlan: a lane's mix: PAN MUTE SOLO SEQ MUTE with the device's ranges");
  x = await dl(1, 3);
  ok(x.n === 8 && js(x.o.map((d) => d.label)) === js(["RATE", "WAVE", "PHS", "FADE", "DEST", "AMT", "DEST2", "AMT2"]) && x.o[4].names[0] === "OFF" && x.o[4].names[8] === "LEVEL" && x.vals[0] === 60, "dlan: a lane's LFO: RATE WAVE PHS FADE DEST AMT DEST2 AMT2, the lane values as destinations");
  ok(D(await rq(E.req.dlanSet(0, 3, 0, -100))).value === -64 && D(await rq(E.req.dlanSet(0, 3, 1, 1))).value === 1 && D(await rq(E.req.dlanVals(0, 3))).vals[1] === 1
    && D(await rq(E.req.dlanSet(2, 2, 0, 1))).value === 1 && D(await rq(E.req.dlanVals(2, 2))).vals[0] === 1, "dlan: SET clamps (PAN), MUTE, a track's sequencer mute");
  ok(await rq(E.req.dlanGet(0, 17), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true) && await rq(E.req.dlanGet(3, 0), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true),
    "dlan: a lane / group past the table: no reply");
  {   /* the ACCENT lane (lane 16, ed_dlan.c): SEQ MUTE and its amount; the editor reads it as a lane of the drum group */
    const acc = await dl(0, 16), core = readFileSync(join(HERE, "../firmware/src/core/core.h"), "utf8"), prm = readFileSync(join(HERE, "../firmware/src/core/params.c"), "utf8");
    ok(acc.n === 2 && js(acc.o.map((d) => d.label)) === js(["SEQ MUTE", "ACCENT"]) && acc.o[1].min === 0 && acc.o[1].max === 127 && acc.o[1].def === 27 && js(acc.vals) === js([0, 27])
      && /define EDW_ACC 16u/.test(readFileSync(join(HERE, "../firmware/src/drums/drums.c"), "utf8")) && /define DACC_MAX 127/.test(core) && /define DACC_DEF 27/.test(core) && /"ACCENT", F_INT, 0, DACC_MAX, DACC_DEF/.test(prm)
      && /if \(l == DRUM_ACC\)\s*return i \? &DRUM_ACC_DESC : &DLN_SQ;/.test(ed),
      "dlan: the ACCENT lane (16): SEQ MUTE and ACCENT 0..127 (def 27), the firmware's descriptors (core.h DACC_*, params.c)");
    ok(D(await rq(E.req.dlanSet(0, 16, 1, 300))).value === 127 && D(await rq(E.req.dlanSet(0, 16, 0, 1))).value === 1 && js(D(await rq(E.req.dlanVals(0, 16))).vals) === js([1, 127]),
      "dlan: the ACCENT lane's amount clamps, its SEQ MUTE sets, read back");
    const none = attachMock({ fxs: true, fxp: true, accent: false });
    ok(await none.rq(E.req.dlanGet(0, 16), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true) && (await none.rq(E.req.dlanGet(0, 15))).length > 0,
      "dlan: a build without the ACCENT lane does not answer lane 16 (the other lanes do)");
    none.teardown();
  }
  /* v13 SCRN (cmd 96, ed_scrn.c): GLOBAL and SYSTEM as the Optimist UI's lines (the mock serves tests/scrn_table.json, the firmware host test's) */
  const SC = E.parse[C.SCRN], es = readFileSync(join(HERE, "../firmware/src/io/editor/ed_scrn.c"), "utf8");
  const scrnGold = JSON.parse(readFileSync(join(HERE, "../tests/scrn_table.json"), "utf8"));
  ok(C.SCRN === 96 && /ED_SCRN = 96/.test(es) && /ed_b\(0x59\)/.test(es) && info.scrn && info.scrn.screens === 2, "scrn: command 96, tag 0x59 == ed_scrn.c; INFO says two screens");
  ok(js(sortDeep(JSON.parse(JSON.stringify(E.SCRN_TABLE)))) === js(sortDeep(scrnGold)), "scrn: the mock's table (SCRN_TABLE) == tests/scrn_table.json, the UI host test's golden");
  const n0s = SC(await rq(E.req.scrnInfo(0))), n1s = SC(await rq(E.req.scrnInfo(1)));
  ok(n0s.n === scrnGold.lines.filter((l) => l.s === 0).length && n1s.n === scrnGold.lines.filter((l) => l.s === 1).length && n0s.np === new Set(scrnGold.lines.filter((l) => l.s === 0).map((l) => l.page)).size, "scrn: op 0: the line and page counts (GLOBAL's pages as the table's)");
  const l0 = SC(await rq(E.req.scrnLine(0, 0)));
  ok(l0.label === "TUNE" && l0.sect === "TUNE" && l0.title === "Tune" && l0.kind === 1 && l0.byd === 1 && l0.page === 0 && l0.val === "0" && l0.unit === "", "scrn: op 1: GLOBAL's first line is TUNE > TUNE as the device draws it (page title, section, value text, unit; BPM is on the PLAY-held page since 2026-11-01)");
  const t0 = SC(await rq(E.req.scrnTurn(0, 0, 1, 5)));
  ok(t0.op === 2 && t0.gv === l0.gv + 5 && t0.val === String(l0.gv + 5), "scrn: op 2: a fine turn moves the value; the reply is the line");
  const t1 = SC(await rq(E.req.scrnTurn(0, 0, 2, 0)));
  ok(t1.gv === l0.ddef, "scrn: op 2 mode 2: the default");
  /* (no action line on GLOBAL or SYSTEM since SYSTEM's Calibrate page went, e8bbce7f 2026-11-01: YES on a value line does nothing, rc 1) */
  const cal = scrnGold.lines.findIndex((l) => l.kind === 3);
  const y0 = SC(await rq(E.req.scrnYes(1, scrnGold.lines.filter((l) => l.s === 1).findIndex((l) => l.kind === 1), false)));
  ok(cal < 0 && y0.op === 3 && y0.rc === 1 && y0.ask === 0, "scrn: op 3: no action line left (CALIBRATE gone); YES on a value line does nothing (rc 1, no question)");
  ok(SC(await rq(E.req.scrnSave())).op === 4 && await rq(E.req.scrnLine(2, 0), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true), "scrn: op 4 saves; a screen past the table: no reply");
  ok(/function renderDevScreens\(/.test(html) && /phText\("op", ln\.sect, ln\.label\)/.test(html) && /scrnSaveSoon\(\)/.test(html), "scrn: Settings shows the lines (sliders, steppers, switches, actions that ask), help from the device's own texts, saves a moment after the last edit");
  /* v13 SCOPE (cmd 101, ed_scope.c): the oscilloscope's trace */
  const esc = readFileSync(join(HERE, "../firmware/src/io/editor/ed_scope.c"), "utf8");
  ok(C.SCOPE === 101 && /ED_SCOPE = 101/.test(esc) && /ed_b\(0x5E\)/.test(esc) && info.scope && info.scope.n === 236, "scope: command 101, tag 0x5E == ed_scope.c; INFO says 236 points");
  const sc0 = E.parse[C.SCOPE](await rq(E.req.scope(1)));
  ok(sc0.src === 1 && sc0.pts.length === 236 && sc0.pts.every((y) => y >= 1 && y <= 127) && Math.max(...sc0.pts) > 64 && Math.min(...sc0.pts) < 64, "scope: a source asked for: 236 heights around the zero line 64");
  ok(await rq(E.req.scope(9), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true) && /function scopeStart\(/.test(html) && /req\.scope\(scs\.src\)/.test(html), "scope: a bad source: no reply; the Device screens page draws the trace");
  /* v13 FAVS (cmd 100, ed_fav.c): the favorites store */
  const FV = E.parse[C.FAVS], efv = readFileSync(join(HERE, "../firmware/src/io/editor/ed_fav.c"), "utf8");
  ok(C.FAVS === 100 && /ED_FAV = 100/.test(efv) && /ed_b\(0x5D\)/.test(efv) && info.fav && info.fav.max === 64, "favs: command 100, tag 0x5D == ed_fav.c; INFO says 64 places");
  const f0 = FV(await rq(E.req.favInfo()));
  ok(f0.op === 0 && f0.count === 0 && f0.max === 64 && f0.list === 0 && f0.user === 0, "favs: op 0: no favorites, the list ALL");
  const fv1 = FV(await rq(E.req.favSet(0, 3, true)));
  ok(fv1.op === 2 && fv1.rc === 1 && fv1.count === 1, "favs: op 2: preset 3 of engine 0 marked");
  const fg = FV(await rq(E.req.favGet(0)));
  ok(fg.op === 1 && fg.marks[3] === 1 && fg.marks[0] === 0 && fg.n === fg.marks.length, "favs: op 1: the engine's marks, 7 to a byte");
  ok(FV(await rq(E.req.favSet(0, 3, true))).rc === 0 && FV(await rq(E.req.favSet(E.parse[C.INFO] ? info.engines.length : 10, 2, true))).rc === 1 && FV(await rq(E.req.favInfo())).user === 1, "favs: marked again: as it was; a user preset (engine = the number of engines)");
  ok(FV(await rq(E.req.favList(true))).list === 1 && FV(await rq(E.req.favInfo())).list === 1 && FV(await rq(E.req.favList(false))).list === 0, "favs: op 3: the PRESETS list FAV / ALL");
  FV(await rq(E.req.favSet(0, 3, false))); FV(await rq(E.req.favSet(info.engines.length, 2, false)));
  ok(/async function favLoad\(/.test(html) && /function favToggle\(|async function favToggle\(/.test(html) && /favOn\(\)/.test(html) && /favList\(!fv\.list\)/.test(html), "favs: Load preset has a star on each sound and the favorites-only list (the device's PRESETS list)");
  /* v13 SCRS (cmd 99, ed_scrs.c): the other screens as rows of cards (the mock serves tests/scrs_table.json, the firmware host test's rows) */
  const SR = E.parse[C.SCRS], esr = readFileSync(join(HERE, "../firmware/src/io/editor/ed_scrs.c"), "utf8");
  const scrsGold = JSON.parse(readFileSync(join(HERE, "../tests/scrs_table.json"), "utf8"));
  ok(C.SCRS === 99 && /ED_SCRS = 99/.test(esr) && /ed_b\(0x5C\)/.test(esr) && info.scrs && (info.scrs.mask >> 1 & 1) && (info.scrs.mask >> 6 & 1) && (info.scrs.mask >> 8 & 1) && (info.scrs.mask & 1) && !(info.scrs.mask >> 4 & 1),
    "scrs: command 99, tag 0x5C == ed_scrs.c; INFO says which screens are built (MIX, SOUND, MASTER, PROJECT, STEPS, SONG, TEMPO; not SYSTEM)");
  ok(js(sortDeep(JSON.parse(JSON.stringify(E.SCRS_TABLE)))) === js(sortDeep(scrsGold)), "scrs: the mock's table (SCRS_TABLE) == tests/scrs_table.json, the UI host test's golden");
  const gsound = scrsGold.ctx.find((c) => c.s === 1 && c.t === 0), gdrum = scrsGold.ctx.find((c) => c.s === 1 && c.t === 3 && c.l === 0);
  const r0 = SR(await rq(E.req.scrsInfo(1, 0, 127)));
  ok(r0.op === 0 && r0.s === 1 && r0.n === gsound.rows.length && r0.name === "SOUND", "scrs: op 0: SOUND of track 1: the device's row count and screen name");
  /* (the first row whose first card is a value with its descriptor: SOUND's first rows are the sound's own actions since
     2026-10-19; the lane's ENV row by its name) */
  const vr = gsound.rows.findIndex((r) => r.c[0][10] === 1 && r.c[0][15] + 3 <= r.c[0][13]), envr = gdrum.rows.findIndex((r) => r.name === "ENV");   /* (room for the +3 turn below) */
  const row0 = SR(await rq(E.req.scrsRow(1, 0, 127, 127, vr)));
  ok(vr >= 0 && row0.op === 1 && row0.row === vr && row0.name === gsound.rows[vr].name && row0.fam === gsound.rows[vr].fam && row0.cells.length === 4 && row0.cells[0].label === gsound.rows[vr].c[0][1]
    && row0.cells[0].val === gsound.rows[vr].c[0][2] && row0.cells[0].byd === 1 && row0.cells[0].value === gsound.rows[vr].c[0][15], "scrs: op 1: a row: its name, family and four cards as the device draws them");
  const lane0 = SR(await rq(E.req.scrsRow(1, 3, 0, 127, envr)));
  ok(lane0.name === "ENV" && lane0.cells.map((c) => c.label).join() === "CLICK,DECAY,BEND,LEVEL", "scrs: a drum lane's ENV row: CLICK DECAY BEND LEVEL (the device's lane pages)");
  const tn = SR(await rq(E.req.scrsTurn(1, 0, 127, 127, vr, 0, 1, 3)));
  ok(tn.op === 2 && tn.cells[0].value === row0.cells[0].value + 3 && tn.cells[0].gv === row0.cells[0].gv + 3, "scrs: op 2: a fine turn moves the value; the reply is the row");
  const tn2 = SR(await rq(E.req.scrsTurn(1, 0, 127, 127, vr, 0, 2, 0)));
  ok(tn2.cells[0].value === row0.cells[0].ddef, "scrs: op 2 mode 2: the default");
  const projIx = scrsGold.ctx.find((c) => c.s === 3).rows.findIndex((r) => r.name === "PROJECT");
  const y1 = SR(await rq(E.req.scrsYes(3, 0, 127, 127, projIx, 3, false)));
  ok(y1.op === 3 && y1.rc === 1 && y1.cells[3].ask && /NEW|\?/.test(y1.ask), "scrs: op 3: YES on PROJECT > NEW (ok 0) asks: the card says so and the row carries the question");
  const y2 = SR(await rq(E.req.scrsYes(3, 0, 127, 127, projIx, 3, true)));
  ok(!y2.cells[3].ask && y2.ask === "", "scrs: op 3 ok 1: done, the question gone");
  ok(/if \(scrnOn\(\)\) groups\.setgroups = \[\];/.test(html), "scrs: with the device's GLOBAL / SYSTEM lines (SCRN) the older Settings groups (GLOBAL, NOTE REPEAT, DRUMS, MIDI CLOCK, MIDI channels) are not shown twice");
  const hs = SR(await rq(E.req.scrsInfo(5, 0, 127, 2))), hr = SR(await rq(E.req.scrsRow(5, 0, 127, 2, 0)));
  ok(hs.n >= 1 && hr.name === "STEP" && hr.cells.map((c) => c.label).join() === "NOTE,LEVEL,RATCHET,GLIDE" && hr.cells[0].val === "C4", "scrs: STEPS with a step held (family = the step): the held step's cards, STEP: NOTE LEVEL RATCHET GLIDE");
  ok(/scsFam\(sc\)/.test(html) && /t\("scsStep"\)/.test(html), "scrs: the STEPS page has the held step's picker");
  const mixr = SR(await rq(E.req.scrsInfo(0, 0, 127)));
  ok(mixr.name === "MIX" && mixr.n === scrsGold.ctx.find((c) => c.s === 0).rows.length && mixr.n > 40, "scrs: the mixer (MIX): a row for each knob set of each mixer row (MASTER, T1.., DR, the 16 lanes)");
  const stores = scrsGold.ctx.find((c) => c.s === 3).rows.map((r, i) => (r.rf & 1 ? r.name : null)).filter(Boolean);
  ok(js(stores) === js(["PROJECT", "SNAPSHOT", "USER"]), "scrs: a store's row (PROJECT, SNAPSHOT, USER) carries the YES flag");
  const f6 = SR(await rq(E.req.scrsInfo(1, 0, 127, 126))), f6r = SR(await rq(E.req.scrsRow(1, 0, 127, 126, 1)));
  const f6rows = scrsGold.ctx.find((c) => c.s === 1 && c.f === 126).rows;   /* (op_fm6.c: OPERATOR, 6 operator pages, 2 PIT, ALGO LFO LFO 2 PORTA: no STORE row) */
  ok(f6.n === 13 && f6.n === f6rows.length && !f6rows.some((r) => r.name === "STORE") && f6r.name === "OP1 TUNE" && f6r.cells.map((c) => c.label).join() === "DTUNE,COARS,FINE,LEVEL", "scrs: an FM6 track, family 126: the operator editor's rows (13, no STORE) as the device has them");
  ok(/scsOpen\(1, drumIndex\(\), l\)/.test(html) && /scsPages/.test(html), "scrs: the lane popup opens the device's pages of the lane; an FM6 track has the operator rows");
  ok(await rq(E.req.scrsInfo(4, 0, 127), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true) && await rq(E.req.scrsRow(1, 0, 127, 127, 99), { timeout: 100, retries: 0, quiet: true }).then(() => false, () => true),
    "scrs: SYSTEM is not offered here, a row past the table: no reply");
  ok(/async function renderDevice\(/.test(html) && /function scsCard\(/.test(html) && /req\.scrsYes\(\.\.\.scsCtx\(\), r, k, true\)/.test(html) && /data-tab="device"/.test(html) && /b\.dataset\.tab === "device" \|\| b\.dataset\.tab === "settings"\) b\.hidden = true/.test(html) && /function scsOpen\(/.test(html),
    "scrs: the Device screens page: cards (sliders, steppers, switches, actions that ask), a store's YES; not in the tab bar (a popup's device pages opens it)");
  /* v13 SONGC (cmd 97, ed_song.c): the song chain */
  const SG = E.parse[C.SONGC], eg = readFileSync(join(HERE, "../firmware/src/io/editor/ed_song.c"), "utf8");
  ok(C.SONGC === 97 && /ED_SONGC = 97/.test(eg) && /ed_b\(0x5A\)/.test(eg) && info.songc && info.songc.v === 1, "songc: command 97, tag 0x5A == ed_song.c");
  let sg = SG(await rq(E.req.songcGet()));
  ok(sg.rc === 0 && sg.mode === 0 && sg.parts.length === 4 && sg.scenes === 16 && sg.steps === 64 && sg.parts[1].scene === 1 && sg.parts[1].bars === 4, "songc: op 0: the chain (4 parts, 16 scenes, 64 steps)");
  sg = SG(await rq(E.req.songcSet(1, 5, 8)));
  ok(sg.rc === 0 && js(sg.parts[1]) === js({ scene: 5, bars: 8 }), "songc: a part set");
  sg = SG(await rq(E.req.songcIns(1)));
  ok(sg.parts.length === 5 && js(sg.parts[2]) === js({ scene: 5, bars: 8 }), "songc: INSERT copies the part after it");
  sg = SG(await rq(E.req.songcDel(2)));
  ok(sg.parts.length === 4 && SG(await rq(E.req.songcMode(1))).mode === 1 && SG(await rq(E.req.songcSet(9, 0, 4))).rc === 4 && SG(await rq(E.req.songcSet(0, 0, 65))).rc === 4, "songc: DELETE, SONG mode, a bad part and bars: rc 4");
  ok(/function dynSong\(/.test(html) && /songcSave\(\)/.test(html), "songc: the Song popup (parts, mode, save)");
  /* v13 TOOLS (cmd 98, ed_tools.c): the pattern tools and EUCLID */
  const TL = E.parse[C.TOOLS], et = readFileSync(join(HERE, "../firmware/src/io/editor/ed_tools.c"), "utf8");
  ok(C.TOOLS === 98 && /ED_TOOLS = 98/.test(et) && /ed_b\(0x5B\)/.test(et) && info.tools && info.tools.v === 3 && info.tools.parts === 7 && info.tools.types === 15 && /ed_b\(0x5B\);\s*ed_b\(3\);\s*ed_b\(3\);\s*ed_b\(\(FELUCCA_SEQTOOLS \? 1u : 0u\) \| \(FELUCCA_GENS \? 2u : 0u\) \| \(FELUCCA_NOTEGEN \? 4u : 0u\)\);[^\n]*\s*ed_b\(\(FELUCCA_NOTEGEN \? 7u : 0u\) \| \(FELUCCA_GEN_GRIDS \? 8u : 0u\)\)/.test(et), "tools: command 98, tag 0x5B version 3 (the parts and types built) == ed_tools.c");
  {   /* a build with one half only (SEQTOOLS or NOTEGEN, tag 0x5B v3's byte): the popup shows that half */
    const o = attachMock({ scrn: true, toolParts: 2, genTypes: 8 });
    const oi = await infoOf(o.rq);
    ok(oi.tools && oi.tools.v === 3 && oi.tools.parts === 2 && oi.tools.types === 8 && /\(built >> i\) & 1 \? x\.name : null/.test(html) && /parts & 1 \? \[el\("div", \{ class: "group" \}, el\("h3", \{ text: "TOOLS" \}\), ctl\)\]/.test(html)
      && /parts & 2 \? \[el\("div", \{ class: "group" \}, euh, eu\)\]/.test(html),
      "tools v3: INFO 0x5B says which parts and types are built (here GRIDS alone); the popup shows only those, TYPE lists the types built");
  }
  let tl = TL(await rq(E.req.toolsGet()));
  ok(tl.rc === 0 && tl.hits === 4 && tl.steps <= tl.len && tl.on === 0, "tools: op 0: EUCLID's values (4 hits), the generator off");
  tl = TL(await rq(E.req.toolsRun(0, 127, 0)));
  ok(tl.rc === 0 && tl.a === "T1" && tl.b === " REVERSED", "tools: op 1: REVERSE answers what the device says: T1 REVERSED");
  tl = TL(await rq(E.req.toolsRun(3, 127, 0)));
  ok(/^DOUBLED: /.test(tl.a) && tl.b === " STEPS", "tools: op 1: LENGTH x2");
  tl = TL(await rq(E.req.toolsEuOn(127)));
  ok(tl.on === 1 && TL(await rq(E.req.toolsRun(0, 127, 0))).rc === 2, "tools: EUCLID ON; a tool while it is on: rc 2");
  tl = TL(await rq(E.req.toolsEu(0, 3)));
  ok(tl.hits === 3 && TL(await rq(E.req.toolsEuOff(true))).on === 0, "tools: HITS 3; OFF (keep)");
  tl = TL(await rq(E.req.toolsGenType(1)));
  ok(tl.gen && tl.gen.type === 1 && tl.hits === 50 && tl.steps === 1 && tl.rot === 0, "tools v2: op 6: RANDOM at its defaults (DENSITY 50, SEED 1, ACCENT 0)");
  tl = TL(await rq(E.req.toolsGenVal(0, 80)));
  ok(tl.gen.p[0] === 80 && TL(await rq(E.req.toolsGenMode(2))).gen.mode === 2, "tools v2: op 7 DENSITY 80, op 8 MASK");
  tl = TL(await rq(E.req.toolsGenOn(1, 127)));
  ok(tl.gen.on === 1 && tl.on === 0 && TL(await rq(E.req.toolsRun(0, 127, 0))).rc === 2 && TL(await rq(E.req.toolsGenOn(0, 127))).gen.on === 0,
    "tools v2: op 9 RANDOM ON (the EUCLID flag stays 0; a tool: rc 2), OFF");
  tl = TL(await rq(E.req.toolsGenType(0)));
  ok(tl.gen.type === 0 && tl.hits === 4, "tools v2: back to EUCLID at its defaults");
  ok(/GEN_TYPES\[GT_N\] = \{[^]*\[GT_EUCLID\] = \{"EUCLID", \{\{"HITS", 0, 64, 4[^]*\[GT_RANDOM\] = \{"RANDOM", \{\{"DENSITY", 0, 100, 50[^]*\[GT_PULSE\] = \{"PULSE", \{\{"EVERY", 1, 16, 4[^]*\[GT_GRIDS\] = \{"GRIDS", \{\{"X", 0, 127, 64[^]*"DENS", 0, 127, 64/.test(readFileSync(join(HERE, "../firmware/src/seq/gen.c"), "utf8"))
    && E.GEN_TYPES && E.GEN_TYPES.map((g) => g.name).join() === "EUCLID,RANDOM,PULSE,GRIDS", "tools v2: the editor's GEN_TYPES == gen.c's");
  ok(/function dynTools\(/.test(html) && /toolsEuOn\(lane\(\)\)/.test(html), "tools: the Tools popup (verbs, scope on the drum track, EUCLID)");
  /* a device-side change: the editor is told (FX_PUSH, v9) */
  await E.startWatch(rq);
  const n0 = ev.pushes.length;
  m.sim.fxpSet(0, 0, 0, 77);
  await sleep(30);
  ok(ev.pushes.slice(n0).some((f) => f.cmd === C.FX_PUSH), "fxp: a change on the device: FX_PUSH");
  /* the strips and popups are in the page: openers, strings, the push re-read */
  /* the strips' slot widget: the main knobs of every effect type come from the device's descriptors (FXP_TABLE) and FXP_MAIN's labels; the strip template */
  {
    const T = E.FXP_TABLE, kinds = ["track", "master", "return", "lane", "usb"];
    const ui = vm.runInNewContext(html.slice(html.indexOf("const FXP_MAIN"), html.indexOf("function retMainKnobs")) + "; " + html.slice(html.indexOf("const STRIP_ROWS"), html.indexOf("function stripShell"))
      + "; ({ FXP_MAIN, BUS_MAIN, fxpMainIdx, STRIP_ROWS })", { FXT: E.FXT });
    const bad = [];
    for (const k of kinds) for (const ty of T[k].types) {
      const name = E.FXT_NAMES[ty.id], idx = ui.fxpMainIdx(ty.params, name, k === "return" ? 1 : 0);
      if (k === "return" && !ui.BUS_MAIN[ty.id] && ty.params.length > 1 && !idx.length) bad.push(`return/${name}: no main knob`);
      if (k !== "return" && ty.params.length && !idx.length) bad.push(`${k}/${name}: no main knob`);
      if (idx.length > 3 || idx.some((i) => !ty.params[i])) bad.push(`${k}/${name}: bad main knobs`);
    }
    ok(!bad.length && js(ui.STRIP_ROWS) === js(["head", "inst", "nav", "clips", "slot1", "slot2", "tools", "seq", "ov", "pan", "sends", "level"])
      && Object.values(ui.BUS_MAIN).every(([id, labels]) => E.MASTER_FX.find((f) => f.id === id).labels.includes(labels[0]) && labels.every((l) => E.MASTER_FX.find((f) => f.id === id).labels.includes(l))),
      "fxp: every effect type has 1..3 main knobs (the descriptors' first parameters, FXP_MAIN's labels; a bus: its own globals); every strip kind is built by stripShell with the same rows" + (bad.length ? " " + bad.join("; ") : ""));
    const shell = html.slice(html.indexOf("function stripShell("), html.indexOf("const fxpSlotsOf"));
    const builders = ["function assembleStrip(", "function buildLaneStrip(", "function buildSendStrip(", "function buildMaster("].map((f) => html.slice(html.indexOf(f), html.indexOf(f) + 6000).split(/\nfunction |\nconst |\n\/\*/)[0]);
    ok(/STRIP_ROWS\.map/.test(shell) && builders.every((b) => /stripShell\(/.test(b)) && !/data-go="fx(ins|mst|ret|usb)"|\bfx(ins|mst|ret|usb):|\[data-pop=fx(ins|mst|ret|usb)\]/.test(html),
      "strips: assembleStrip, buildLaneStrip, buildSendStrip (USB IN, returns A B C) and buildMaster all go through stripShell; no separate inserts / returns popups");
  }
  {
    const ab = html.slice(html.indexOf('<dialog id="about"'), html.indexOf("</dialog>", html.indexOf('<dialog id="about"')));
    ok(!/<footer/.test(html) && ["Leo Kuroshita", "Kerem Kilic", "Charles Vestal", "Zakaria Chowdhury", "zednaked", "PatttF", "Kayrock", "FUKIAI-LICENSE", "LICENSING.md", "hugelton.com", "GPL-3.0", "M-VAVE", 'data-t="foot"', 'id="aboutver"'].every((x) => ab.includes(x))
      && /id="aboutbtn"/.test(html) && /\$\("about"\)\.showModal\(\)/.test(html),
      "about: the credits, licences and trademark notes live in the About dialog (header button, Escape closes, modal focus), no footer on the page");
  }
  ok(/function patternIds\(p, ids\)/.test(html) && /patternIds\(p, p\.ids\.filter/.test(html), "pattern: the PATTERN page of an Optimist UI build gets LEN and GATE besides DIV and SWG (QA D5)");
  ok(/function dlanCard\(/.test(html) && /readDlMix\(\)/.test(html) && /dlanCard\(0, l, t\("dlMix"\)\)/.test(html) && /dlanCard\(1, l, t\("dlLfo"\)\)/.test(html), "dlan: the lane popup has the LFO card, the strips the lanes' mix: pan, sends, mute, solo, SEQ");
  ok(/function dynFxSlot\(/.test(html) && !/function dynFxIns\(|function dynFxMst\(|function dynFxRet\(|function dynFxUsb\(/.test(html) && /fxpPing\(\);/.test(html) && /readFxpSlot\(rq, ow, sl, type, n, fxpDescs\(\)\)/.test(html),
    "fxp: the slot popup (opened from a strip's slot widget) reads the owner's slot and follows the device's pushes; no separate inserts / master / returns popups");
  teardown();
}
async function editorPages() {
  const C = E.CMD;
  const ep = readFileSync(join(HERE, "../firmware/src/io/editor/ed_pages.c"), "utf8"), pc = readFileSync(join(HERE, "../firmware/src/core/params.c"), "utf8");
  ok(/ED_PAGES = 52/.test(ep) && C.PAGES === 52 && /enum \{ FAM_HOME, FAM_ENV, FAM_LFO, FAM_FX, FAM_SCL, FAM_EDIT, FAM_GLO, FAM_SAVE, FAM_ARP, FAM_SEQ, FAM_TRK,/.test(pc)
    && E.FAM.ENV === 1 && E.FAM.EDIT === 5 && E.FAM.ARP === 8, "pages: command 52 == ed_pages.c, the families == params.c FAM_*");
  const { rq, teardown } = attachMock({});
  await infoOf(rq);
  const pages = await E.readDevicePages(rq);
  const titles = E.parse[C.NAMES](await rq(E.req.names(0))).titles;
  const lay = E.soundLayout(pages, titles);
  const edit = lay.find((g) => g.fam === E.FAM.EDIT);
  const env2g = lay.find((g) => g.t === "ENV 2");
  ok(pages.length > 24 && lay.map((g) => g.t).join() === "ENV,ENV 2,LFO,EDIT,FX,SCL,ARP" && edit.pages[0][0] === titles[0] && edit.pages[1][0] === titles[1]
    && !edit.pages.some((p) => p[0] === "ENV2") && edit.pages.some((p) => p[0] === "SWARM" && p[2].includes(66)) && !edit.pages.some((p) => p[0] === "SOUND")
    && env2g.pages.map((p) => p[0]).join() === "ENV2,ENV2 DEST" && env2g.pages[1][2].join() === "58,63,64,65"
    && pages.some((p) => p.scope === 1 && p.title === "DLY") && pages.some((p) => p.scope === 1 && p.title === "REV/CHO")
    && lay.every((g) => g.pages.every((p) => p[1] === 0 && !["DLY", "REV/CHO"].includes(p[0])))
    && lay.find((g) => g.t === "FX").pages.map((p) => p[0]).join() === "FX,SLICER"
    ,
    "pages: read in pages; the Sound tab's groups (ENV 2: ANALOG 2's ENV2, ENV2 DEST; EDIT: the engine's titles, SWARM's ENV2; FX: the track's own FX and SLICER, NOT the global DLY / REV/CHO pages the device lists)");
  await rq(E.req.track(1));                         /* track 2: DIGITAL (no ANALOG 2 pages) */
  const p2 = E.soundLayout(await E.readDevicePages(rq), []);
  await rq(E.req.track(3));                         /* the drum track: its SOUND pages, no engine pages */
  const p4 = await E.readDevicePages(rq);
  ok(!p2.some((g) => g.t === "ENV 2") && p4.some((p) => p.title === "SOUND" && p.shown)
    && !p4.some((p) => p.title === "EDIT 1" && p.shown), "pages: what is shown follows the track (DIGITAL: no ENV 2; drums: SOUND, no EDIT)");
  teardown();
  const o = attachMock({ pages: false });
  await infoOf(o.rq);
  ok(await E.readDevicePages(o.rq) === null && o.ev.timeouts === 0, "pages: older firmware: no reply (the editor's own layout)");
  o.teardown();
  ok(html.includes("function paramKnob(") && html.includes('id="soundtitle"') && html.includes('id="drumsound"') && html.includes("editTrack(i)")
    && html.includes('"data-kind"') && html.includes("--knob-value"), "pages: Sound tab knobs, its title, the drum track's panel, Edit sound from the Mix tab, kind attributes");
}

/* ------------------------------------- v14: undo / redo, notes, solo (cmds 102..104; site/EDITOR_PROTOCOL.md "Undo", "Notes from the editor", "Solo and mute") --- */
async function editorV14() {
  const C = E.CMD;
  ok(C.UNDO === 102 && C.NOTE === 103 && C.SOLO === 104 && C.STEPLANE === 105, "v14: commands 102 UNDO, 103 NOTE, 104 SOLO, 105 STEPLANE");
  const { m, rq, teardown } = attachMock({ v14: true, store: true, fxp: true });
  const info = await infoOf(rq);
  ok(info.undo && info.undo.many && info.note && info.note.quiet === 3 && info.solo, "v14: INFO tags 5F (undo, many levels), 60 (notes, quiet 3 s), 61 (solo)");
  let u = E.parse[C.UNDO](await rq(E.req.undo(0)));
  ok(u.rc === 0 && !u.canUndo && !u.canRedo && u.done === 0 && u.all === 0, "undo: GET on a fresh device: nothing to undo, nothing to redo");
  u = E.parse[C.UNDO](await rq(E.req.undo(1)));
  ok(u.rc === 1, "undo: UNDO with nothing held: rc 1");
  /* an editor write marks the track: a step on track 0, then undone and redone */
  await rq(E.req.autoSet(0, E.AUTO.OP.SET, 3 | E.AUTO.ONLY, E.AUTO.CHANCE, 40));
  u = E.parse[C.UNDO](await rq(E.req.undo(0)));
  ok(u.canUndo && !u.canRedo && u.done === 1, "undo: an AUTO_SET is one level");
  const ev = async () => E.parse[C.AUTO_GET](await rq(E.req.autoGet(0, 0))).events.length;
  ok(await ev() === 1, "undo: the event is there");
  u = E.parse[C.UNDO](await rq(E.req.undo(1)));
  ok(u.rc === 0 && u.track === 0 && !u.canUndo && u.canRedo && await ev() === 0, "undo: UNDO puts it back (track 0), REDO is possible");
  u = E.parse[C.UNDO](await rq(E.req.undo(2)));
  ok(u.rc === 0 && u.canUndo && !u.canRedo && await ev() === 1, "undo: REDO does it again");
  /* notes: ON holds, OFF ends, ALL ends every one; the drum track's note is a lane (a one-shot) */
  let n = E.parse[C.NOTE](await rq(E.req.noteOn(0, 60, 100)));
  ok(n.rc === 0 && n.track === 0 && n.note === 60 && n.held === 1, "note: ON track 0 note 60: held 1");
  n = E.parse[C.NOTE](await rq(E.req.noteOn(1, 64, 90, 5)));
  ok(n.held === 2, "note: a second note (with a duration): held 2");
  n = E.parse[C.NOTE](await rq(E.req.noteOff(0, 60)));
  ok(n.held === 1 && n.note === 60, "note: OFF ends the first");
  n = E.parse[C.NOTE](await rq(E.req.noteOn(3, 2, 110)));
  ok(n.held === 1 && m.state.noteLog.length === 3, "note: a drum lane is a one-shot (not held), the notes reached the device");
  n = E.parse[C.NOTE](await rq(E.req.noteAll(127)));
  ok(n.held === 0, "note: ALL ends everything");
  ok(await rq(E.req.noteOn(9, 60, 100), { timeout: 60, retries: 0, quiet: true }).then(() => false, () => true), "note: a bad track: no reply");
  /* solo and mute */
  let so = E.parse[C.SOLO](await rq(E.req.soloGet()));
  ok(so.rc === 0 && so.solo === 0 && so.silent === so.mute, "solo: GET: nothing soloed");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(1, 2, 2)));
  ok(so.solo === 4 && so.silent === 11, "solo: TRACK SOLO toggle on track 3: the others are silent");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(2, 0, 1)));
  ok(so.mute === 1 && so.solo === 4 && so.silent === 11, "solo: TRACK MUTE track 1");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(1, 2, 0)));
  ok(so.solo === 0 && so.silent === 1, "solo: TRACK SOLO off: only the muted one is silent");
  /* REC (cmd 107, INFO tag 63): the device's one global record, no per-track arm */
  ok(C.REC === 107 && info.rec && info.rec.countIn, "rec: command 107, INFO tag 63 (count-in exists)");
  let rc = E.parse[C.REC](await rq(E.req.recGet()));
  ok(rc.rc === 0 && rc.state === 0 && rc.track === 127, "rec: GET: off, no track");
  rc = E.parse[C.REC](await rq(E.req.recToggle()));
  ok(rc.state === 2 && rc.track === 0, "rec: TOGGLE: waiting for the start (the REC LED blinks), on the selected track");
  m.sim.recSet(1);
  rc = E.parse[C.REC](await rq(E.req.recGet()));
  ok(rc.state === 1, "rec: a device-side change (recording) is read back");
  rc = E.parse[C.REC](await rq(E.req.recToggle()));
  ok(rc.state === 0 && rc.track === 127, "rec: TOGGLE while recording: off");
  /* RET MUTE (SOLO op 7, v4: the 13th reply arg) and USB SOLO (op 5, v3: the 12th) */
  info.solo && ok(info.solo.ret && info.solo.usb, "solo: INFO tag 61 version 4: USB IN present, the return mute built");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(7, 1, 2)));
  ok(so.ret === 2 && so.usb === 0, "solo: RET MUTE B (toggle): the 13th arg has bit 1");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(7, 0, 1)));
  ok(so.ret === 3, "solo: RET MUTE A on: A and B muted");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(7, 1, 0)));
  so = E.parse[C.SOLO](await rq(E.req.soloOp(7, 0, 0)));
  ok(so.ret === 0 && await rq(E.req.soloOp(7, 5, 1), { timeout: 60, retries: 0, quiet: true }).then(() => false, () => true), "solo: RET MUTE off; a bad return: no reply");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(5, 0, 1)));
  ok(so.usb & 1, "solo: USB SOLO on: the 12th arg bit 0");
  so = E.parse[C.SOLO](await rq(E.req.soloOp(5, 0, 0)));
  ok(html.includes("function undoDo(") && html.includes('id="undobtn"') && /Ctrl \/ Cmd \+ Z/.test(html) && html.includes("function kbdDown(") && html.includes("function soloTrack(") && /id: `strip-\$\{i \+ 1\}-solo`/.test(html),
    "v14: the editor has undo / redo buttons and Ctrl / Cmd + Z, the keyboard (clickable and the computer's keys) and the strips' SOLO");
  teardown();
}

/* ------------------------------------------------ USB ETH, the third switch (cmd 112 op 12; the state's last byte) --- */
async function editorWifiUsb() {
  const C = E.CMD;
  let h = attachMock({ wifi: true, wifiap: true });   /* (a build without USB ETH: no op 12, no bit) */
  let s = E.parse[C.WIFI](await h.rq(E.req.wifiState()));
  ok(s.usbBuilt === false && s.usbnet === false, "wifi usb: a build without USB ETH: the state has no such bit");
  ok(await h.rq(E.req.wifiUsbnet(1), { timeout: 60, retries: 0, quiet: true }).then(() => false, () => true), "wifi usb: op 12 is not an op there");
  h.teardown();
  h = attachMock({ wifi: true, wifiap: true, usbnet: true });
  s = E.parse[C.WIFI](await h.rq(E.req.wifiState()));
  ok(s.usbBuilt === true && s.usbnet === false, "wifi usb: with USB ETH: built in, OFF at first");
  let r = E.parse[C.WIFI](await h.rq(E.req.wifiUsbnet(1)));
  ok(r.op === 12 && r.rc === 0, "wifi usb: switch ON accepted");
  s = E.parse[C.WIFI](await h.rq(E.req.wifiState()));
  ok(s.usbnet === true && s.usbBuilt === true && s.mode === 2, "wifi usb: the state says ON, WI-FI's mode as it was");
  r = E.parse[C.WIFI](await h.rq(E.req.wifiMode(7)));       /* JANK ON beside it: independent */
  s = E.parse[C.WIFI](await h.rq(E.req.wifiState()));
  ok(r.rc === 0 && s.usbnet === true && s.mode === 7, "wifi usb: JANK ON beside USB ETH: both stay");
  r = E.parse[C.WIFI](await h.rq([C.WIFI, [12, 2]]));
  ok(r.op === 12 && r.rc === 1, "wifi usb: a value other than 0 or 1 refused");
  r = E.parse[C.WIFI](await h.rq(E.req.wifiUsbnet(0)));
  s = E.parse[C.WIFI](await h.rq(E.req.wifiState()));
  ok(r.rc === 0 && s.usbnet === false && s.usbBuilt === true && s.mode === 7, "wifi usb: switch OFF leaves the mode");
  h.teardown();
}
/* ------------------------------------------------ the Wi-Fi networks (cmd 112; ed_wifi.c, INFO tag 67 opti_wifi_1) --- */
async function editorWifi() {
  const C = E.CMD, W = E.WIFI, enc = (x) => new TextEncoder().encode(x);
  ok(C.WIFI === 112 && W.UP === 8 && W.FAIL === 9 && W.SLOTS === 4, "wifi: command 112; the manager's states as the firmware numbers them");
  /* a firmware without it: no tag, no answer, nothing offered */
  let h = attachMock({});
  let info = E.parse[C.INFO](await h.rq(E.req.info()));
  ok(!(info.opti && info.opti.opti_wifi) && await h.rq(E.req.wifiState(), { timeout: 60, retries: 0, quiet: true }).then(() => false, () => true), "wifi: a firmware without opti_wifi_1 does not answer 112");
  h.teardown();
  h = attachMock({ wifi: true });
  const { rq } = h;
  info = E.parse[C.INFO](await rq(E.req.info()));
  ok(info.opti && info.opti.opti_wifi === 1, "wifi: INFO tag 67 lists opti_wifi_1");
  let s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(s.op === 0 && s.mode === 2 && s.st === W.IDLE && s.fail === 0 && s.ip === 0 && s.nets.length === 1 && s.nets[0].text === "HOME" && s.nets[0].slot === 0 && s.cur.len === 0,
    "wifi: STATE: mode MAN, idle, one saved network HOME, nothing in hand");
  /* MODE */
  let r = E.parse[C.WIFI](await rq(E.req.wifiMode(1)));
  ok(r.op === 1 && r.rc === 0 && r.v === 1 && E.parse[C.WIFI](await rq(E.req.wifiState())).mode === 1, "wifi: MODE AUTO");
  r = E.parse[C.WIFI](await rq(E.req.wifiMode(3)));
  ok(r.rc === 1 && r.v === 1, "wifi: MODE 3 refused, the mode stays");
  r = E.parse[C.WIFI](await rq(E.req.wifiMode(2)));
  /* JOIN: the checks before anything is sent */
  ok(E.wifiCheck("", "12345678", false).err === "wifiBadSsid" && E.wifiCheck("x".repeat(33), "12345678", false).err === "wifiBadSsid" && E.wifiCheck("é".repeat(17), "12345678", false).err === "wifiBadSsid",
    "wifi: an SSID of 0 or more than 32 bytes (bytes, not characters) is refused before it is sent");
  ok(E.wifiCheck("A", "short", false).err === "wifiBadPass" && E.wifiCheck("A", "x".repeat(64), false).err === "wifiBadPass" && E.wifiCheck("A", "naïve-pass", false).err === "wifiBadPass"
    && E.wifiCheck("A", "p@ss W0rd!~", false).pass === "p@ss W0rd!~" && E.wifiCheck("A", "", false).err === "wifiBadPass" && E.wifiCheck("A", "", true).pass === "", "wifi: password 8..63 printable ASCII (an empty one only for a saved network)");
  /* the request's bytes: SSID as pack7 (any byte), the password plain after it, all 7 bit */
  const odd = Uint8Array.from([99, 97, 102, 0xC3, 0xA9, 32, 1, 120, 0xFF, 33]);
  const jr = E.req.wifiJoin(odd, "p@ss W0rd!~");
  ok(jr[0] === 112 && jr[1][0] === 3 && jr[1][1] === 10 && jr[1][2] === 11 && jr[1].length === 3 + 12 + 11 && jr[1].every((x) => x >= 0 && x < 128)
    && E.unpack7(jr[1].slice(3, 15)).join() === odd.join() && String.fromCharCode(...jr[1].slice(15)) === "p@ss W0rd!~", "wifi: JOIN bytes: lengths, the SSID in pack7, the password after it");
  /* JOIN a new network: accepted; two reads later it is up and saved first; the reply and the state carry no password */
  const sent = [];
  const pw = "hunter2-hunter2";
  let rep = await rq(E.req.wifiJoin(enc("Studio"), pw));
  const raw = JSON.stringify(rep);
  ok(rep.length >= 2 && !raw.includes(pw), "wifi: JOIN's reply is a status only (no echo of the password)");
  rep = E.parse[C.WIFI](rep);
  ok(rep.op === 3 && rep.rc === 0, "wifi: JOIN accepted");
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(s.st === W.SCAN && E.wifiBusy(s) && s.cur.text === "Studio", "wifi: first read: looking for Studio");
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(s.st === W.HS && E.wifiBusy(s), "wifi: second read: the handshake");
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(s.st === W.UP && s.ip === 0xC0A80117 && s.ch === 6 && s.joined === 1 && s.nets.map((n) => n.text).join() === "Studio,HOME" && s.cur.text === "Studio" && !E.wifiBusy(s),
    "wifi: third read: connected, 192.168.1.23, Studio saved first (joined slot 1)");
  ok(!JSON.stringify(s).includes(pw), "wifi: the state carries no password");
  /* a wrong password ends in FAIL with the wrong-key reason, and the network is not saved */
  rep = E.parse[C.WIFI](await rq(E.req.wifiJoin(enc("Cafe"), "wrongpass")));
  for (let i = 0; i < 3; i++) s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(rep.rc === 0 && s.st === W.FAIL && s.fail === 6 && !s.nets.some((n) => n.text === "Cafe"), "wifi: a wrong password: FAIL, reason 6 (WCF_KEY), the network is not saved");
  /* a saved network by its stored key (empty password); a new one without a password is refused */
  rep = E.parse[C.WIFI](await rq(E.req.wifiJoin(enc("HOME"), "")));
  ok(rep.rc === 0, "wifi: JOIN HOME with an empty password uses the stored key");
  rep = E.parse[C.WIFI](await rq(E.req.wifiJoin(enc("Nowhere"), "")));
  ok(rep.rc === 3, "wifi: JOIN of an unknown network without a password: rc 3");
  rep = E.parse[C.WIFI](await rq([112, [3, 3, 8, ...E.pack7(enc("abc")), 49, 50]]));
  ok(rep.rc === 1, "wifi: a cut JOIN frame: rc 1");
  /* LEAVE and FORGET */
  for (let i = 0; i < 3; i++) await rq(E.req.wifiState());
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  rep = E.parse[C.WIFI](await rq(E.req.wifiLeave()));
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(rep.op === 4 && rep.rc === 0 && s.st === W.IDLE, "wifi: LEAVE lets go of the network");
  rep = E.parse[C.WIFI](await rq(E.req.wifiForget(0)));
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  ok(rep.op === 2 && rep.rc === 0 && s.nets.length === 1 && s.nets[0].text === "Studio" && s.nets[0].slot === 0, "wifi: FORGET slot 0: the rest closes up");
  rep = E.parse[C.WIFI](await rq(E.req.wifiForget(9)));
  ok(rep.rc === 1, "wifi: FORGET past the slots: rc 1");
  /* MODE OFF stops the manager; a join is then refused */
  await rq(E.req.wifiMode(0));
  s = E.parse[C.WIFI](await rq(E.req.wifiState()));
  rep = E.parse[C.WIFI](await rq(E.req.wifiJoin(enc("HOME"), "")));
  ok(s.mode === 0 && s.st === W.OFF && rep.rc === 2, "wifi: MODE OFF: the manager is off, a JOIN gets rc 2");
  /* an SSID with any byte survives the round trip */
  h.m.stop && 0;
  h.teardown();
  ok(E.wifiText(Uint8Array.from([0x48, 0x69])) === "Hi" && E.wifiText(Uint8Array.from([0xFF, 0x41])) === "ÿA" && E.wifiText(enc("café")) === "café", "wifi: an SSID is shown as UTF-8, else Latin-1");
  /* the page: a Wi-Fi tab only with the feature, the password handled as asked */
  const wifiJs = html.slice(html.indexOf("const wf = {"), html.indexOf("function renderBackup() {"));
  ok(/b\.dataset\.tab === "wifi"\) b\.hidden = !opti\("wifi"\)/.test(html) && /const OPTI = \{[^}]*\bwifi: 1\b/.test(html) && /data-tab="wifi"/.test(html) && /id="p-wifi"/.test(html),
    "wifi: the tab shows only when the firmware lists opti_wifi_1");
  ok(/type: "password"/.test(wifiJs) && /autocomplete: "off"/.test(wifiJs) && /pw\.value = ""/.test(wifiJs) && /r\[1\]\.fill\(0\)/.test(wifiJs) && !/localStorage|console\.|sessionStorage|location\./.test(wifiJs) && !/<form/.test(html.slice(html.indexOf('id="p-wifi"'), html.indexOf('id="p-device"'))),
    "wifi: the password field is type=password, autocomplete off, in no form, cleared as it is sent; no storage, no log, no URL");

  /* MODE AP (ed_wifi.c): the state's AP block, the op builders, the mock round trip */
  const apBlock = (cap, key, status, clients, ch, nm) => [cap, ...(cap ? [key, status, clients, ch, nm.length, ...E.pack7(enc(nm))] : [])];
  const stateTail = (...blk) => { const base = [0, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]; return Uint8Array.from([...base, ...blk]); };   /* mode MAN, no network, no cur SSID */
  let p = E.parse[C.WIFI](stateTail(0));
  ok(p.ap.cap === 0 && p.cur.len === 0 && p.nets.length === 0, "wifi AP: a block of the single 0 byte: cap 0");
  p = E.parse[C.WIFI](Uint8Array.from([0, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]));
  ok(p.ap.cap === 0 && p.mode === 2, "wifi AP: a reply from an older firmware (no block at all): cap 0");
  p = E.parse[C.WIFI](stateTail(...apBlock(1, 1, 3, 2, 11, "FM1-0042")));
  ok(p.ap.cap === 1 && p.ap.key === 1 && p.ap.status === 3 && p.ap.clients === 2 && p.ap.ch === 11 && p.ap.name.len === 8 && p.ap.name.text === "FM1-0042", "wifi AP: the block decodes: key, status, clients, channel, name");
  ok(p.peers === 0, "wifi peers: an AP block with no peers byte after it (older firmware): 0");
  p = E.parse[C.WIFI](stateTail(...apBlock(1, 1, 3, 2, 11, "FM1-0042"), 3));
  ok(p.peers === 3 && p.ap.name.text === "FM1-0042", "wifi peers: the byte after the AP block: 3 Link peers");
  p = E.parse[C.WIFI](stateTail(0, 2));
  ok(p.ap.cap === 0 && p.peers === 2, "wifi peers: after a cap 0 block too");
  const kr = E.req.wifiApKey(enc("Studio AP!"), "p@ss W0rd!~");
  ok(kr[0] === 112 && kr[1][0] === 5 && kr[1][1] === 10 && kr[1][2] === 11 && E.unpack7(kr[1].slice(3, 3 + 12)).join() === enc("Studio AP!").join() && String.fromCharCode(...kr[1].slice(15)) === "p@ss W0rd!~" && kr[1].every((x) => x < 128),
    "wifi AP: op 5 bytes: lengths, the name as pack7, the password (all 7-bit)");
  ok(E.req.wifiApKey(enc(""), "12345678")[1].join() === [5, 0, 8, ...enc("12345678")].join(), "wifi AP: op 5 with the automatic name: slen 0, no pack7 bytes");
  ok(E.req.wifiApChannel(11)[1].join() === "6,11" && E.req.wifiApClear()[1].join() === "7", "wifi AP: ops 6 and 7");
  ok(E.wifiApCheck("", "12345678").name.length === 0 && E.wifiApCheck(enc("é".repeat(16)), "12345678").name.length === 32 && E.wifiApCheck("x".repeat(33), "12345678").err === "wifiBadSsid"
    && E.wifiApCheck("", "short").err === "wifiBadPass" && E.wifiApCheck("", "x".repeat(64)).err === "wifiBadPass" && E.wifiApCheck("", "naïve-pass").err === "wifiBadPass", "wifi AP: the check: name 0..32 bytes, password 8..63 printable");
  /* a build without MODE AP: cap 0, mode 3 refused, ops 5..7 refused */
  h = attachMock({ wifi: true });
  const rq0 = h.rq;
  s = E.parse[C.WIFI](await rq0(E.req.wifiState()));
  ok(s.ap.cap === 0 && E.parse[C.WIFI](await rq0(E.req.wifiMode(3))).rc === 1 && E.parse[C.WIFI](await rq0(E.req.wifiApKey(enc(""), "12345678"))).rc === 1 && E.parse[C.WIFI](await rq0(E.req.wifiApClear())).rc === 1,
    "wifi AP: without wifiap: cap 0, MODE 3 and ops 5, 7 refused (rc 1)");
  s = E.parse[C.WIFI](await rq0(E.req.wifiState()));
  ok(s.group === 0 && E.parse[C.WIFI](await rq0(E.req.wifiMode(7))).rc === 1,
    "wifi JANK: a build without it: group 0 (no GROUP offered), MODE 7 refused");
  h.teardown();
  h = attachMock({ wifi: true, wifiap: true });
  const q = h.rq;
  const W3 = async (r) => E.parse[C.WIFI](await q(r));
  s = await W3(E.req.wifiState());
  ok(s.ap.cap === 1 && s.ap.key === 0 && s.ap.status === 0 && s.ap.ch === 6 && s.ap.name.text === "FM1-0042", "wifi AP: the mock with wifiap: cap 1, no key, status OFF (MODE is MAN), channel 6, the automatic name");
  ok((await W3(E.req.wifiApKey(enc(""), "12345678"))).rc === 2, "wifi AP: op 5 while MODE is not AP: rc 2");
  r = await W3(E.req.wifiMode(3));
  ok(r.rc === 0 && r.v === 3, "wifi AP: MODE 3 accepted with cap 1");
  s = await W3(E.req.wifiState());
  ok(s.mode === 3 && s.ap.status === 2 && s.ap.key === 0 && E.wifiBusy(s), "wifi AP: MODE AP without a typed key starts on the default one (STARTING)");
  ok(E.wifiApDefaultKey(enc("FM1-0000")) === "rxrm2jd2" && E.wifiApDefaultKey(enc("FM1-A1B2")) === "9kd4ctcd" && E.wifiApDefaultKey(enc("")) === "7jc84apt", "wifi AP: the default password of a name (the firmware's vectors)");
  const pwa = "apSecret#9";
  const raw2 = await q(E.req.wifiApKey(enc("Studio AP"), pwa));
  ok(raw2.length === 2 && raw2[0] === 5 && raw2[1] === 0, "wifi AP: op 5's reply is a status only (op, rc)");
  s = await W3(E.req.wifiState());
  ok(s.ap.key === 1 && s.ap.status === 2 && E.wifiBusy(s) && s.ap.name.text === "Studio AP", "wifi AP: password set: key kept, first read STARTING, the custom name");
  s = await W3(E.req.wifiState());
  ok(s.ap.status === 3 && s.ap.clients === 1 && !E.wifiBusy(s) && !JSON.stringify(s).includes(pwa), "wifi AP: second read ON AIR, 1 client; the state carries no password");
  r = await W3(E.req.wifiApChannel(11));
  s = await W3(E.req.wifiState());
  ok(r.op === 6 && r.rc === 0 && r.v === 11 && s.ap.ch === 11, "wifi AP: op 6 stores the channel");
  ok((await W3(E.req.wifiApChannel(14))).rc === 1, "wifi AP: a channel of 14: rc 1");
  {   /* CHANNEL AUTO (0, the default since 2026-11-03): the state says it (0x40 on its channel byte) beside the channel in use */
    const ra = await W3(E.req.wifiApChannel(0)), sa = await W3(E.req.wifiState());
    ok(ra.rc === 0 && sa.ap.auto === true && sa.ap.ch >= 1 && sa.ap.ch <= 13, "wifi AP: op 6 with 0: CHANNEL AUTO, the state's auto flag and the channel in use");
    await W3(E.req.wifiApChannel(11));
  }
  ok((await W3(E.req.wifiApKey(enc(""), "short"))).rc === 1, "wifi AP: a 5-character password: rc 1");
  ok((await W3(E.req.wifiApKey(Uint8Array.from(Array(33).fill(65)), "12345678"))).rc === 1, "wifi AP: a 33-byte name: rc 1");
  ok((await W3([112, [5, 0, 8, 49, 50]])).rc === 1, "wifi AP: a cut op 5 frame: rc 1");
  await W3(E.req.wifiApKey(enc(""), "12345678"));
  s = await W3(E.req.wifiState());
  ok(s.ap.key === 1 && s.ap.name.text === "FM1-0042", "wifi AP: an empty name is the automatic one again");
  r = await W3(E.req.wifiApClear());
  s = await W3(E.req.wifiState());
  ok(r.op === 7 && r.rc === 0 && s.ap.key === 0 && s.ap.status === 2, "wifi AP: op 7 clears the typed key: the default one again (STARTING)");

  /* AP MAN (mode 4): off until started; op 8 starts / stops; refused outside AP MAN and with no key */
  r = await W3(E.req.wifiApRun(true));
  ok(r.op === 8 && r.rc === 2, "wifi AP: op 8 outside AP MAN: rc 2");
  r = await W3(E.req.wifiMode(4));
  s = await W3(E.req.wifiState());
  ok(r.rc === 0 && s.mode === 4 && s.ap.status === 5, "wifi AP: mode 4 (AP MAN) accepted; stopped until started");
  r = await W3(E.req.wifiApRun(true));
  ok(r.op === 8 && r.rc === 0, "wifi AP: op 8 start with no typed key: done (the default password)");
  r = await W3(E.req.wifiApRun(false));
  await W3(E.req.wifiApKey(enc(""), "12345678"));
  s = await W3(E.req.wifiState());
  ok(s.ap.key === 1 && s.ap.status === 2, "wifi AP: a password typed in AP MAN starts it (STARTING)");
  s = await W3(E.req.wifiState());
  s = await W3(E.req.wifiState());
  ok(s.ap.status === 3, "wifi AP: ... then ACTIVE");
  r = await W3(E.req.wifiApRun(false));
  s = await W3(E.req.wifiState());
  ok(r.rc === 0 && s.ap.status === 5 && !E.wifiBusy(s), "wifi AP: op 8 stop: STOPPED (5), not busy");
  r = await W3(E.req.wifiApRun(true));
  s = await W3(E.req.wifiState());
  ok(r.rc === 0 && s.ap.status !== 5, "wifi AP: op 8 start: running again");
  /* MODE JANK (one JANK, stored 7, with its GROUP 1..9): the state's group, op 1 and op 9 */
  s = await W3(E.req.wifiState());
  ok(s.group === 1 && s.heard === 0, "wifi JANK: the state ends with the group (1) and the FM-1s heard (0)");
  r = await W3(E.req.wifiMode(7));
  s = await W3(E.req.wifiState());
  ok(r.rc === 0 && r.v === 7 && s.mode === 7 && !E.wifiIsAp(s.mode), "wifi JANK: MODE 7 accepted, no access point");
  r = await W3(E.req.wifiMode(5));
  ok(r.rc === 0 && r.v === 7, "wifi JANK: an older editor's JANK JOIN (5) is JANK (7)");
  r = await W3(E.req.wifiGroup(4));
  s = await W3(E.req.wifiState());
  ok(r.rc === 0 && r.v === 4 && s.group === 4, "wifi JANK: GROUP 4 set (op 9)");
  r = await W3(E.req.wifiGroup(10));
  s = await W3(E.req.wifiState());
  ok(r.rc === 1 && s.group === 4, "wifi JANK: GROUP 10 refused, the group kept");
  await W3(E.req.wifiMode(3));
  h.teardown();
  /* the page: the panel only with cap 1, in MODE AP, in place of the station's list and form; the password cleared as it is sent */
  ok(/s\.mode === 7\) return s\.heard \?/.test(wifiJs), "wifi JANK: the status says the FM-1s heard, or alone");
  ok(/s\.ap\.cap === 1/.test(wifiJs) && /root\.hidden = !on/.test(wifiJs) && /wf\.add\.hidden = inAp/.test(wifiJs) && /\.\.\.\(s\.group \? \[WIFI\.MODE_JANK\] : \[\]\), \.\.\.\(ap \? \[WIFI\.MODE_APMAN, WIFI\.MODE_AP\] : \[\]\)/.test(wifiJs) && !/MODE_JANKHOST/.test(wifiJs),
    "wifi AP: the panel and the AP modes (AP MAN, AP AUTO) show only with cap 1 (hidden with cap 0); JANK only where the build has it (group); no JANK HOST");
  ok(/pw\.value = ""/.test(wifiJs.slice(wifiJs.indexOf("function wifiApForm"), wifiJs.indexOf("function wifiForm"))) && /type: "password"/.test(wifiJs.slice(wifiJs.indexOf("function wifiApForm"), wifiJs.indexOf("function wifiForm"))),
    "wifi AP: its password field is type=password and cleared as it is sent");
}

/* ------------------------------------------------ the automation store (cmds 92, 93, v11; ed_stepx.c) --- */
async function editorAuto() {
  const C = E.CMD, A = E.AUTO;
  ok(C.AUTO_GET === 92 && C.AUTO_SET === 93 && A.ONLY === 0x40 && A.CHANCE === 0xFF, "auto: commands 92, 93; STEP-ONLY bit 6, CHANCE 255");
  const { rq, teardown } = attachMock({ auto: 1 });
  await infoOf(rq);
  let r = E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.SET, 3, 37, 50)));
  ok(r.track === 1 && r.op === 0 && r.rc === 0 && r.n === 1 && r.v === 50, "auto: AUTO_SET a hold event (step 4, param 37, 50)");
  r = E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.SET, 2 | A.ONLY, A.CHANCE, 40)));
  ok(r.rc === 0 && r.n === 2, "auto: AUTO_SET a chance of 40 % (a pseudo-parameter, 2 x 7 bit)");
  ok(E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.SET, 2, A.CHANCE, 40))).rc === 1, "auto: a pseudo-parameter as a hold event: refused");
  const g = E.parse[C.AUTO_GET](await rq(E.req.autoGet(1)));
  ok(g.n === 2 && g.on && g.first === 0 && g.events.length === 2 && g.events[0].step === 3 && !g.events[0].only && g.events[0].param === 37 &&
     g.events[0].v === 50 && g.events[1].only && g.events[1].param === 255 && g.events[1].v === 40, "auto: AUTO_GET lists both, as stored");
  for (let i = 0; i < 70; i++) await rq(E.req.autoSet(1, A.OP.SET, i & 63 | (i >= 64 ? A.ONLY : 0), 30 + (i >> 6), i));
  const p0 = E.parse[C.AUTO_GET](await rq(E.req.autoGet(1, 0))), p1 = E.parse[C.AUTO_GET](await rq(E.req.autoGet(1, 64)));
  ok(p0.n === 72 && p0.events.length === 64 && p1.first === 64 && p1.events.length === 8, "auto: 72 events read in two pages of 64");
  ok(E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.DEL, 3, 37))).n === 71, "auto: AUTO_SET DEL");
  ok(E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.CLEAR, A.HOLDS))).n === 7 &&
     E.parse[C.AUTO_SET](await rq(E.req.autoSet(1, A.OP.PLAY, 0))).rc === 0 && !E.parse[C.AUTO_GET](await rq(E.req.autoGet(1))).on,
     "auto: CLEAR the hold events (the step-only ones stay), PLAY off");
  {   /* the drum lanes' values (seq/auto.h AUTO_LANE): ids 0x7C + (lane << 3 | value), the drum track only, passed through as stored */
    const id = A.LANE0 + (4 << 3 | 1);
    ok(A.LANE0 === 0x7C && A.LANE_N === 128 && E.autoLane(id).lane === 4 && E.autoLane(id).value === 1 && E.autoLane(0x7B) === null &&
       E.autoLane(0xFB).lane === 15 && E.autoLane(0xFB).value === 7 && E.autoLane(0xFC) === null, "auto: a lane id -> {lane, value} (0x7C..0xFB)");
    r = E.parse[C.AUTO_SET](await rq(E.req.autoSet(3, A.OP.SET, 5 | A.ONLY, id, -100)));
    const g3 = E.parse[C.AUTO_GET](await rq(E.req.autoGet(3)));
    ok(r.rc === 0 && r.v === -64 && g3.events.length === 1 && g3.events[0].param === id && g3.events[0].only && g3.events[0].step === 5 && g3.events[0].v === -64,
      "auto: a lane lock on the drum track (CLOSED HAT DECAY -100): kept clamped to -64, read back with its id");
    ok(E.parse[C.AUTO_SET](await rq(E.req.autoSet(0, A.OP.SET, 5 | A.ONLY, id, 10))).rc === 1, "auto: a lane id on a part: refused");
  }
  teardown();
  const o = attachMock({ stepx: 7 });
  await infoOf(o.rq);
  ok(await o.rq(E.req.autoGet(0), { timeout: 100, retries: 0, quiet: true }).catch(() => null) === null,
    "auto: a firmware before v11 does not answer (the editor keeps to 72..77)");
  o.teardown();
}

/* ------------------------------------ SLOOP 2.4's step extras: nudge, fill, locks (cmds 72..77, ed_stepx.c) --- */
async function editorStepx() {
  const C = E.CMD;
  ok(C.LOCK_GET === 72 && C.LOCK_SET === 73 && C.MICRO_GET === 74 && C.MICRO_SET === 75 && C.FILL_GET === 76 && C.FILL_SET === 77
    && !/ED_LOCK_GET|ED_MICRO_GET|ED_FILL_GET/.test(readFileSync(join(HERE, "../firmware/src/io/editor/ed_stepx.c"), "utf8")),
    "stepx: commands 72..77 (an older firmware's: the firmware answers none since 2026-10-19, the editor uses AUTO 92 / 93)");
  const { rq, teardown } = attachMock({ stepx: 7 });
  await infoOf(rq);
  const f = E.stepxBuilt(E.parse[C.BUILD](await rq(E.req.build())));
  ok(f && f.micro && f.fills && f.plock, "stepx: BUILD bits 177..179: all three built");
  ok((await rq(E.req.microGet(0))).length > 0 && E.parse[C.MICRO_GET](await rq(E.req.microGet(0))).nudge.every((n) => n === 0), "stepx: nudges start at 0");
  ok(E.parse[C.MICRO_SET](await rq(E.req.microSet(0, 3, -5))).nudge === -5 && E.parse[C.MICRO_SET](await rq(E.req.microSet(0, 3, 99))).nudge === 31
    && E.parse[C.MICRO_GET](await rq(E.req.microGet(0))).nudge[3] === 31, "stepx: MICRO_SET -5, clamped to 31, read back");
  ok(E.parse[C.FILL_SET](await rq(E.req.fillSet(1, 7, 2))).fill === 2 && E.parse[C.FILL_GET](await rq(E.req.fillGet(1))).fill[7] === 2
    && E.parse[C.FILL_GET](await rq(E.req.fillGet(0))).fill[7] === 0, "stepx: FILL_SET per track");
  const l = E.parse[C.LOCK_SET](await rq(E.req.lockSet(0, 4, 3, 100)));
  ok(l.rc === 1 && l.step === 4 && l.param === 3 && l.v === 100 && E.parse[C.LOCK_GET](await rq(E.req.lockGet(0))).locks.some((x) => x.step === 4 && x.param === 3 && x.v === 100),
    "stepx: LOCK_SET adds a lock, LOCK_GET lists it");
  const clamped = E.parse[C.LOCK_SET](await rq(E.req.lockSet(0, 4, 3, 9999)));
  ok(clamped.rc === 1 && clamped.v < 9999 && E.parse[C.LOCK_GET](await rq(E.req.lockGet(0))).locks.length === 1, "stepx: a value is clamped to the parameter's range, edited in place");
  const del = E.parse[C.LOCK_SET](await rq(E.req.lockSet(0, 4, 3, null)));
  ok(del.rc === 1 && del.v === 0 && E.parse[C.LOCK_GET](await rq(E.req.lockGet(0))).locks.length === 0, "stepx: LOCK_SET without a value deletes");
  for (let i = 0; i < 24; i++) await rq(E.req.lockSet(0, i, 3, 5));
  ok(E.parse[C.LOCK_SET](await rq(E.req.lockSet(0, 30, 3, 5))).rc === 0, "stepx: the 25th lock is refused (rc 0)");
  teardown();
  const o = attachMock({});
  await infoOf(o.rq);
  ok(E.stepxBuilt(E.parse[C.BUILD](await o.rq(E.req.build()))) === null && await o.rq(E.req.microGet(0), { timeout: 100, retries: 0, quiet: true }).catch(() => null) === null,
    "stepx: a build without them: BUILD has no bits, the commands do not answer (the editor shows no step detail)");
  o.teardown();
  ok(html.includes("async function saRender(") && html.includes('id="stepx"') && html.includes("d.autoOk = ") && html.includes("d.stepx = stepxBuilt(") && /function saLockables\(/.test(html),
    "step automation: the panel (chance, condition, nudge, fill, locks from the device's Sound pages, a drum sound's locks) shown when the device answers AUTO_GET");
}

/* ------------------------------------------ GLO > MACRO: what plays (cmd 65, ed_macro.c) --- */
async function editorMacro() {
  const C = E.CMD;
  const em = readFileSync(join(HERE, "../firmware/src/io/editor/ed_macro.c"), "utf8");
  ok(/ED_MACRO = 65/.test(em) && C.MACRO === 65, "macro: command 65 == ed_macro.c");
  const { rq, teardown, ev } = attachMock({ macros: true });
  await infoOf(rq);
  const home = E.parse[C.MACRO](await rq(E.req.macro(0)));
  ok(home.pos.join() === "0,0,0,0" && home.p.size === 0 && home.g.size === 0 && !home.rev, "macro: at home: no entries");
  await rq(E.req.trackParam(0, 33, 127));                       /* DST 127 */
  await rq(E.req.trackParam(3, 14, -38));                       /* ENERGY -38 */
  await rq(E.req.trackParam(3, 6, 35));                         /* MOTION +35 */
  await rq(E.req.trackParam(3, 7, 40));                         /* SPACE +40 */
  const m = E.parse[C.MACRO](await rq(E.req.macro(0)));
  ok(m.pos.join() === "0,35,40,-38" && m.p.get(33) === 51 && m.p.get(14) > 0 && m.g.get(25) < 100 && m.rev && m.rev.sc === 64 && m.rev.add > 0,
    "macro: MOTION +35 / SPACE +40 / ENERGY -38: DST 127 plays 51, the LFO FLT its amount, the drums' level, the REV scaling");
  ok((await rq(E.req.trackParam(0, 33))).length > 0 && E.parse[C.TRACK_PARAM](await rq(E.req.trackParam(0, 33))).value === 127,
    "macro: ... the authored DST is untouched");
  const d = E.parse[C.MACRO](await rq(E.req.macro(3)));
  ok(d.p.size === 0 && d.g.has(25), "macro: the drum track: no track values, the globals");
  teardown();
  const o = attachMock({});
  await infoOf(o.rq);
  const r = await o.rq(E.req.macro(0), { timeout: 100, retries: 0, quiet: true }).catch(() => null);
  ok(r === null, "macro: a build without the macros does not answer (the editor shows the authored values)");
  o.teardown();
  ok(ev.timeouts === 0, "macro: no timeouts on the macro build");
  ok(!html.includes("macroPoll") && !html.includes("data-mac") && !/eff: /.test(html), "macro: not polled; the knobs show the authored values");
}

/* ------------------------------------------ the DAW layout: colours, themes, flat navigation, STATUS --- */
async function editorDaw() {
  const C = E.CMD;
  const cj = JSON.parse(readFileSync(join(HERE, "../tools/colors.json"), "utf8"));
  ok(js(E.COLORS.engines) === js(cj.engines) && js(E.COLORS.kinds) === js(cj.kinds) && js(E.COLORS.status) === js(cj.status) && E.COLORS.other === cj.other,
    "daw: the colour table == tools/colors.json (one source for the editor and the device)");
  const engines = ["ANALOG", "DIGITAL", "PHASE", "LOFI", "SAMPLE", "VOICE", "TRIO", "WHEEL", "GRAIN", "FM6", "SUPER", "SLICE", "PHYS", "ACID", "CZ"];
  const src = readFileSync(join(HERE, "../firmware/src/engines/engines.c"), "utf8") + readFileSync(join(HERE, "../firmware/src/engines/acid/eng_acid.c"), "utf8") + readFileSync(join(HERE, "../firmware/src/engines/cz/eng_cz.c"), "utf8");
  const all = Object.values(E.COLORS.engines).concat(Object.values(E.COLORS.kinds));
  ok(engines.every((n) => E.COLORS.engines[n]) && new Set(all).size === all.length && E.engineColor("analog") === E.COLORS.engines.ANALOG
    && E.engineColor("NEWENG") === E.COLORS.other && E.kindColor("x0x") === E.COLORS.kinds.x0x && src.length > 0,
    "daw: a colour for every engine and drum kind, all different; an unknown engine: the neutral one");
  ok(all.concat(Object.values(E.COLORS.status)).every((c) => E.contrast(c, E.textOn(c)) >= 4.5), "daw: text on every engine / kind / status colour reads (contrast >= 4.5)");
  /* the colours follow the system (no switch): a dark set and a light set in the stylesheet, both readable (WCAG AA) */
  const darkCss = html.slice(html.indexOf("  :root {\n    --bg: #171716;"), html.indexOf("  @media (prefers-color-scheme: light) {\n    :root {\n      --bg: #f6f5f1"));
  const lightCss = html.slice(html.indexOf("  @media (prefers-color-scheme: light) {\n    :root {\n      --bg: #f6f5f1"), html.indexOf("  html { background: var(--bg); }"));
  const tok = (css, n) => { const m = (css.match(new RegExp("--" + n + ": #([0-9a-fA-F]{3,6});")) || [])[1]; return m && "#" + (m.length === 3 ? [...m].map((d) => d + d).join("") : m); };
  const bad = [];
  for (const [mode, css] of [["dark", darkCss], ["light", lightCss]]) {
    const bg = tok(css, "bg"), fg = tok(css, "fg"), dim = tok(css, "dim"), panel = tok(css, "panel"), on = tok(css, "on");
    if (!bg || !fg || !dim || !panel || !on) { bad.push(mode + ": a token is missing"); continue; }
    if (E.contrast(fg, bg) < 7 || E.contrast(fg, panel) < 7) bad.push(mode + " text");
    if (E.contrast(dim, bg) < 4.5 || E.contrast(dim, panel) < 4.5) bad.push(mode + " secondary text");
    for (const n of ["t1", "warn", "err"]) {   /* (one colour: --t2..--t4 and --ok are var(--t1)) */
      const c = tok(css, n);
      if (!c) { if (mode === "light") bad.push("light " + n + " missing"); continue; }
      if (E.contrast(c, on) < 4.5) bad.push(`${mode} ${n}: text on it ${E.contrast(c, on).toFixed(2)}`);
      if (E.contrast(c, bg) < 3) bad.push(`${mode} ${n}: against the page ${E.contrast(c, bg).toFixed(2)}`);
    }
  }
  ok(!bad.length && !/data-theme|optimist-editor-theme"\)\s*\|\|/.test(html), "daw: the colours follow prefers-color-scheme; dark and light sets: text >= 7, secondary >= 4.5, track / status colours >= 3 on the page and >= 4.5 under their text" + (bad.length ? " bad: " + bad : ""));
  /* flat navigation: every popup one click from the mixer, Escape back */
  const ids = Object.keys(E.NAV);
  let st = { screen: "mixer", pop: null }, flat = true;
  for (const id of ids) {
    const o = E.navOpen(st, id, 1, 2);
    flat &&= E.navDepth(id) === 1 && o.screen === "mixer" && o.pop.id === id;
    const back = E.navKey(o, "Escape");
    flat &&= back.pop === null && back.screen === "mixer";
    st = E.navOpen(o, ids[0]);
    flat &&= st.pop.id === ids[0];                   /* (one at a time: the next replaces it) */
    st = E.navClose(st);
  }
  const openers = ids.every((id) => html.includes(`popBtn("${id}"`) || html.includes(`"data-pop": "${id}"`) || html.includes(`data-pop="${id}"`) || html.includes(`g("${id}", `) || (E.MASTER_FX.some((f) => f.id === id) && /"data-pop": f\.id/.test(html)) || (id === "fxslot" && /dataset\.pop = bus1 \|\| "fxslot"/.test(html)));
  ok(flat && openers && ids.length === 16 && !("project" in E.NAV) && E.navScreen({ screen: "mixer", pop: { id: "sound" } }, "library").pop === null
    && E.navKey({ screen: "mixer", pop: null }, "Escape").screen === "mixer" && js(E.SCREENS) === js(["mixer", "mirror", "library", "samples", "drumkit", "projects", "backup", "snapshots", "wifi", "device", "settings"]),
    "daw: every popup is one click from a strip of the mixer, Escape returns to it, one popup at a time, a screen closes it");
  ok(html.includes('$("pop").addEventListener("cancel"') && html.includes('e.target === $("pop")') && html.includes('$("popx").addEventListener("click"'),
    "daw: the popup closes by Escape (cancel), a click outside (the backdrop) and its x");
  /* STATUS: PLAY / STOP, the steps playing, meters; a firmware without it: no reply */
  const { m, rq, teardown } = attachMock({ });
  const info = await infoOf(rq);
  const s0 = E.parse[C.STATUS](await rq(E.req.status()));
  await rq(E.req.status(1));
  await sleep(40);
  const s1 = E.parse[C.STATUS](await rq(E.req.status()));
  await rq(E.req.status(2));
  const s2 = E.parse[C.STATUS](await rq(E.req.status()));
  ok(!s0.playing && s0.tracks.length === info.ntrk && s0.tracks.every((x) => x.step === -1 && x.peak === 0) && s1.playing && s1.bpm === m.state.g[0]
    && s1.tracks.every((x) => x.step >= 0 && x.step < 64 && x.peak === 0) && !s2.playing && C.STATUS === 53,
    "daw: STATUS (53): stopped, PLAY: playing with a step per track (peak bytes 0), STOP");
  ok(!/meterEl\(|meterIdle\(|grEl\(|\.meter \{|"data-meter"/.test(html), "daw: no level meters (an editor, not a remote DAW)");
  teardown();
  const o = attachMock({ status: false });
  await infoOf(o.rq);
  ok(await o.rq(E.req.status(), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none") === "none", "daw: older firmware: no STATUS reply (no transport, no playhead)");
  o.teardown();
  const edc = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8");
  ok(!existsSync(join(HERE, "../firmware/src/io/editor/ed_status.c")) && !existsSync(join(HERE, "../firmware/src/io/editor/ed_rec.c"))
    && !/ED_STATUS_FN|ED_REC_FN|ed_stream\(/.test(edc), "daw: the firmware has no STATUS 53, STREAM 58 or REC 107 any more (2026-10-19): the editor never asks them");
}

/* protocol v9: WATCH bits 2 (every track's changes, coalesced) and 3 (the status stream with the meters); a v8 firmware
   answers 3 and the editor keeps polling; the meters' ballistics */
async function editorV9() {
  const C = E.CMD;
  ok(C.STREAM === 58 && C.PARAMS === 59 && C.STEPS === 60 && C.LANE === 61 && C.TRACKS === 62 && C.SONG === 63 && C.SYNC_STATS === 64
    && E.WATCH.ALL === 15 && js(E.req.watch(15)) === js([22, [15]]) && js(E.req.watch(true)) === js([22, [1]]) && js(E.req.watch(3)) === js([22, [3]]),
    "v9: command numbers, WATCH bits (1 on, 2 v4, 4 v9 pushes, 8 the stream)");
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_sync9.c"), "utf8");
  ok(/ED_PARAMS = 59, ED_STEPS, ED_LANE_PUSH, ED_TRACKS_PUSH, ED_SONG_PUSH, ED_SYNC_STATS/.test(ed) && /#define ED9_GLOBAL 127u/.test(ed)
    && E.PARAMS_GLOBAL === 127, "v9: the numbers == ed_sync9.c");
  /* v8 firmware: WATCH 15 -> 3: no v9, no stream (the editor polls STATUS, the kit, DUMP as before) */
  {
    const { rq, teardown } = attachMock({ v9: false });
    await infoOf(rq);
    const on = await E.startWatch(rq), caps = E.watchCaps(on);
    ok(on === 3 && caps.watch === 3 && caps.v4 && !caps.v9 && !caps.stream, "v9: a v8 firmware answers WATCH 15 with 3 (the editor keeps polling)");
    teardown();
  }
  {   /* the editor's own WATCH (WATCH.EDIT): every push, no status stream (no meters, no playhead: the device's UI comes first) */
    const { rq, ev, teardown } = attachMock({});
    await infoOf(rq);
    const on = await E.startWatch(rq), caps = E.watchCaps(on);
    await rq(E.req.status(1));
    await sleep(200);
    ok(on === 7 && caps.v4 && caps.v9 && !caps.stream && !ev.pushes.some((f) => f.cmd === C.STREAM), "v9: the editor asks WATCH 7: pushes, no STREAM frame even while playing");
    await rq(E.req.status(2));
    teardown();
  }
  /* v9 protocol: WATCH 15 -> 15; the stream carries the transport, steps and meters (the editor does not ask for it) */
  const { m, rq, ev, sent, teardown } = attachMock({});
  const info = await infoOf(rq);
  const on = await E.startWatch(rq, E.WATCH.ALL), caps = E.watchCaps(on);
  ok(on === 15 && caps.v4 && caps.v9 && caps.stream, "v9: WATCH 15 -> 15 (v4, v9 pushes, the stream)");
  await sleep(120);
  const st0 = ev.pushes.filter((f) => f.cmd === C.STREAM).map((f) => E.parse[C.STREAM](f.a, info));
  ok(st0.length === 1 && !st0[0].playing && st0[0].tracks.length === info.ntrk && st0[0].tracks.every((x) => x.step === -1 && x.peak === 0) && st0[0].master === 0,
    "v9: the stream's first frame comes at once; stopped and silent: one frame, then nothing (only what changed)");
  await rq(E.req.status(1));
  const n0 = ev.pushes.length;
  await sleep(400);
  const st1 = ev.pushes.slice(n0).filter((f) => f.cmd === C.STREAM).map((f) => E.parse[C.STREAM](f.a, info));
  ok(st1.length >= 6 && st1.length <= 11 && st1.every((s) => s.playing && s.tracks.every((x) => x.step >= 0)) && st1.some((s) => s.tracks.some((x) => x.peak > 0))
    && st1.every((s) => s.master >= Math.max(...s.tracks.map((x) => x.peak))), "v9: playing: ~25 frames a second with the steps playing and the peaks (master: the loudest)");
  await rq(E.req.status(2));
  await sleep(700);
  const n1 = ev.pushes.length;
  await sleep(300);
  const lastS = ev.pushes.filter((f) => f.cmd === C.STREAM).map((f) => E.parse[C.STREAM](f.a, info)).pop();
  ok(ev.pushes.length === n1 && !lastS.playing && lastS.tracks.every((x) => x.peak === 0 && x.step === -1) && lastS.master === 0,
    "v9: after STOP the peaks fall to 0 and the stream goes quiet");
  ok((m.state.statusReqs | 0) === 2 && !sent[C.DUMP] && !sent[C.DRUM_LANE], "v9: no STATUS / DUMP / lane polling: the only STATUS requests were PLAY and STOP");
  /* every track's changes as PARAMS / STEPS / LANE, with the track */
  ev.pushes.length = 0;
  m.sim.param(2, 39, 17);                            /* pan of track 3, not selected */
  m.sim.param(0, 34, 50);                            /* CHO of the selected track */
  m.sim.global(26, 33);                              /* the drum REV, a global */
  m.sim.stepOf(1, 5);                                /* a step of track 2 */
  m.sim.stepOf(3, 2);                                /* a drum step */
  m.sim.lane(4, 20);                                 /* the closed hat's source */
  await sleep(40);
  const ps = ev.pushes.filter((f) => f.cmd === C.PARAMS).flatMap((f) => E.parse[C.PARAMS](f.a));
  const ss = ev.pushes.filter((f) => f.cmd === C.STEPS).map((f) => E.parse[C.STEPS](f.a, info));
  const ls = ev.pushes.filter((f) => f.cmd === C.LANE).map((f) => E.parse[C.LANE](f.a));
  ok(ps.some((p) => p.track === 2 && p.id === 39 && p.value === 17) && ps.some((p) => p.track === 0 && p.id === 34 && p.value === 50)
    && ps.some((p) => p.track === -1 && p.id === 26 && p.value === 33), "v9: PARAMS: any track's parameter (with the track) and globals (127)");
  ok(ss.length === 2 && ss[0].track === 1 && ss[0].first === 5 && ss[0].steps[0].index === 5 && ss[0].steps[0].n === 1 && ss[0].steps[0].notes[0] === 64
    && ss[1].track === 3 && ss[1].steps[0].index === 2 && (ss[1].steps[0].on & 1) === 1, "v9: STEPS: a synth track's step (TRACK_STEP bytes), a drum step (DRUM_STEP bytes), any track");
  ok(ls.length === 1 && ls[0].lane === 4 && ls[0].src === 20 && !ev.pushes.some((f) => f.cmd === C.CHANGED || f.cmd === C.TRACK_CHANGED || f.cmd === C.STEP_CHANGED),
    "v9: LANE: a drum lane's sound (replaces kitPoll); no v2 / v4 pushes in v9");
  /* the frames as the firmware builds them */
  const pf = E.parse[C.PARAMS]([0, 5, 0, ...[0x0a, 0x40], 127, 26, 0, 0x21, 0x40]);   /* (ids 2 x 7 bit) */
  const sf = E.parse[C.STEPS]([1, 7, 2, 1, 60, 0, 0, 0, 0, 1, 100, 0, 0, 0, 2, 62, 64, 0, 0, 0, 0, 90, 5, 2, 3], info);
  const df = E.parse[C.STEPS]([3, 0, 1, 5, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0], info);
  ok(js(pf) === js([{ track: 0, id: 5, value: 10 }, { track: -1, id: 26, value: 33 }]) && sf.steps.length === 2 && sf.steps[1].index === 8 && sf.steps[1].notes[1] === 64
    && sf.steps[1].lvl === 5 && sf.steps[1].rat === 3 + 128 && df.steps[0].on === 5 && df.steps[0].lvl[0] === 3 && df.steps[0].lvl[2] === 0,
    "v9: PARAMS / STEPS frames parsed byte for byte (where 127 = global; a run of steps; the drum lanes' bits)");
  const sx = E.parse[C.STREAM]([1, 0x5A, 0x40, 127, 3, 0, 1, 3, 0, 0, 3, 0, 0, 3, 0, 2, 0, 3, 0x50, 3, 7, 8, 9, 0x51, 1, 4], info);
  ok(sx.playing && sx.tracks.length === 4 && sx.tracks[3].peak === 256 && sx.master === 384 && js(sx.blocks[0x50]) === js([7, 8, 9]) && js(sx.blocks[0x51]) === js([4]),
    "v9 STREAM: tagged blocks after the master's peak are collected and skipped (the patterns' extension point)");
  /* the master COMP / LIMIT's gain reduction: block 0x47 (ed_status.c ED_BLK_GR), dB / 4 each; none: null (the GR meter hidden) */
  const sg = E.parse[C.STREAM]([0, 0x5A, 0x40, 127, 3, 0, 0, 3, 0, 0, 3, 0, 0, 3, 0, 0, 0, 0, 0x50, 1, 1, 0x47, 2, 18, 5], info);
  ok(sg.gr && sg.gr.comp === 4.5 && sg.gr.limit === 1.25 && sx.gr === null,
    "v9 STREAM (an older firmware's): the GR block (0x47: COMP, LIMIT, quarter dB) read after other blocks; a frame without it: no GR");
  const so = E.parse[C.SONG]([5, 0, 0, 4, 1, 9]);
  ok(so.used === 5 && so.parts === 4 && so.loop === 1 && so.snaps === 9, "v9: SONG: the sections stored, the song, the snapshot count");
  const tf = E.parse[C.TRACKS]([1, 4, 2, 3, 0x64, 0x40, 0, 0, 0, 0, 0x50, 0x40, 1, 0, 0, 0, 0x50, 0x40, 0, 1, 10, 5, 0x40, 0x40, 0, 0, 2]);
  ok(tf.sel === 1 && tf.tracks[0].engine === 2 && tf.tracks[0].preset === 3 && tf.tracks[1].mute === 1 && tf.tracks[2].armed === 1 && tf.tracks[3].engine === 10 && tf.solo === 2,
    "v9: TRACKS has TRACK's shape (engines, presets, levels, mutes, arms, solo)");
  teardown();
  /* the editor: the stream / pushes replace the polls, which stay for older firmware */
  ok(E.WATCH.EDIT === (E.WATCH.ON | E.WATCH.V4 | E.WATCH.V9) && !(E.WATCH.EDIT & E.WATCH.STREAM) && /startWatch\(rqd, WATCH\.EDIT \| WATCH\.ENDS\)/.test(html)
    && /startWatch\(\(r, o\) => d\.link\.request\(r, o\), WATCH\.EDIT \| WATCH\.ENDS\)/.test(html) && !/startWatch\([^\n]*WATCH\.ALL/.test(html),
    "editor, not a remote DAW: WATCH asks for every push but the status stream (no meters, no playhead)");
  ok(/!d\.dl \|\| d\.v9 \|\|/.test(html) && /if \(dev\.v9\) return;\s+\/\* v9: every change is pushed/.test(html) && !/pollStatus|renderTransport|id="play"|id="recbtn"/.test(html)
    && !/class: "meter"|meterEl\(|grEl\(|rollPlayhead|function macroPoll\(/.test(html),
    "v9 editor: kit and DUMP polling skipped with v9; no transport (PLAY / STOP / REC), no meters, GR, playhead or macro poll");
}

async function editorDrums() {
  const C = E.CMD;
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_drums.c"), "utf8"), de = readFileSync(join(HERE, "../firmware/src/drums/drum_edit.c"), "utf8");
  ok(/ED_DRUM_LANES = 36, ED_DRUM_LANE, ED_UKIT_LIST, ED_UKIT_GET, ED_UKIT_PUT, ED_UKIT_OP, ED_SMP_READ/.test(ed)
    && C.DRUM_LANES === 36 && C.DRUM_LANE === 37 && C.UKIT_LIST === 38 && C.UKIT_GET === 39 && C.UKIT_PUT === 40 && C.UKIT_OP === 41 && C.SMP_READ === 42,
  "drums: command numbers 36..42 == ed_drums.c");
  const arr = (name) => ((new RegExp(`${name}\\[DE_N\\] = \\{([^}]*)\\}`).exec(de) || [])[1] || "").split(",").map((x) => +x);
  ok(arr("DE_MIN").join() === E.DL.MIN.join() && arr("DE_MAX").join() === E.DL.MAX.join() && /sizeof\(dlanes_t\) == 204u/.test(de)
    && /DE_TUNE, DE_DECAY, DE_SNAP, DE_CLICK, DE_BEND, DE_CUT, DE_DRIVE, DE_LEVEL/.test(de),
  "drums: the 8 offsets' order and ranges == drum_edit.c, 204-byte lanes");
  /* the byte layouts (drum_edit.c dl_set_ref, dlanes_t; drum_kits.c ukit_t) */
  const rb = E.refBytes({ hit: 9, start: 1000, len: 1023 }), rf = E.refFrom(...rb);
  ok(rf.hit === 9 && rf.start === 1000 && rf.len === 1023 && E.refFrom(...E.refBytes({ hit: 2, start: 0, len: 1024 })).len === 1024
    && js(E.refBytes({ hit: 2, start: 0, len: 1024 })) === js([0x20, 0, 0]), "drums: a hit / start / length in 3 bytes (1024 = 0)");
  const TRK = { rev: 0, dly: 0, cho: 0 };           /* (a lane's sends read from version 1 bytes: as it is, dry since 2026-10-29) */
  const lanes = Array.from({ length: 16 }, (_, l) => ({ ofs: [l - 8, 63, -64, 5, -24, 0, 1, 6], src: [0, 1, 2, 3, 16, 52][l % 6], hit: l, start: l * 60,
    len: 1024 - l, snd: TRK }));
  const blk = { lanes, ukit: 7, name: "MY KIT" };
  const lb = E.lanesBytes(blk), back = E.lanesFrom(Uint8Array.from(lb));
  ok(lb.length === 204 && js(back) === js(blk) && lb[128 + 4] === 16 && lb[192] === 7, "drums: the 204 lane bytes round trip (dlanes_t layout)");
  const kit = { used: true, base: 6, lanes };
  const kb = E.kitBytes(kit), kback = E.kitFrom(Uint8Array.from(kb));
  ok(kb.length === 196 && kb[0] === 0xA5 && kb[1] === 6 && js(kback) === js(kit), "drums: a kit's 196 bytes round trip (ukit_t layout, no name)");
  const old = Uint8Array.from([...kb.slice(0, 2), ...Array.from("OLDNAME\0", (c) => c.charCodeAt(0)), ...kb.slice(2)]);
  ok(old.length === 204 && js(E.kitFrom(old)) === js(kit), "drums: an older kit's 204 bytes (with a name) read, the name dropped");
  const dk = readFileSync(join(HERE, "../firmware/src/drums/drum_kits.c"), "utf8");
  ok(/sizeof\(ukit_t\) == 196u/.test(dk) && /0x34424B44u\s+\/\* "DKB4" \*\//.test(dk), "drums: 196-byte kits (the 16 lanes' layout on the wire), bank DKB4 == drum_kits.c");
  /* version 2: each lane's sends after the lanes / the kit (REV, DLY, CHO 0..31) */
  const lanes2 = lanes.map((l, i) => ({ ...l, snd: { rev: i % 3 ? i : 4, dly: (i * 5) % 32, cho: 31 - i } }));
  const lb2 = E.lanesBytes({ ...blk, lanes: lanes2 }, true), kb2 = E.kitBytes({ ...kit, lanes: lanes2 }, true);
  ok(lb2.length === 252 && js(E.lanesFrom(Uint8Array.from(lb2))) === js({ ...blk, lanes: lanes2 }) && lb2[204] === 4 && lb2[204 + 3] === 1 &&
    kb2.length === 244 && js(E.kitFrom(Uint8Array.from(kb2))) === js({ ...kit, lanes: lanes2 }) && js(lb2.slice(0, 204)) === js(lb),
    "drums v2: lanes (252) / kit (244): + 48 bytes of sends round trip, the first 204 as version 1");
  ok(js(E.sndFrom(E.sndBytes({ rev: 99, dly: -4, cho: 40 }), 0)) === js({ rev: 31, dly: 0, cho: 31 }) && js(E.sndBytes(E.emptySnd())) === js([0, 0, 0])
    && js(E.sndFrom([0xFF, 3, 0], 0)) === js({ rev: 4, dly: 3, cho: 0 }) && js(E.sndBytes({ rev: -1 })) === js([4, 0, 0])
    && !E.laneEdited(E.emptyLane()) && E.laneEdited({ ...E.emptyLane(), snd: { rev: 4, dly: 0, cho: 0 } }),
    "drums v2: sends clamped (0..31); as it is REV 0 (dry); an older REV -1 (TRK, 0xFF) reads 4; REV 4 is an edit");
  ok(E.req.drumLanes(null, true)[1].length === 1 && E.req.drumLanes({ ...blk, lanes: lanes2 }, true)[1].length === 289 &&
    E.req.drumLanes({ ...blk, lanes: lanes2 })[1].length === 234 && E.req.drumLane(3, null, true)[1][0] === 0x43 && E.req.ukitGet(4, true)[1][0] === 0x44,
    "drums v2: requests (36: 2 / 2 + 288 bytes; 37 / 39 / 40: 0x40 + lane / slot)");
  ok(E.DRUM_KIT_NAMES.length === 49 && E.DRUM_KIT_NAMES[5] === "808" && E.DRUM_KIT_NAMES[37] === "X0X 909" && E.DRUM_KIT_NAMES[38] === "X0X 808"
    && E.DRUM_KIT_NAMES[39] === "X9 TECH" && E.DRUM_KIT_NAMES[46] === "X8 MIAMI" && E.DRUM_KIT_NAMES[47] === "KAWA"
    && E.DRUM_KIT_NAMES[48] === "PLAITS",
    "drums: the kit names (the SRC list; 37 / 38 the X0X kits, 39..46 their styles, 47.. synthesised again)");
  ok(E.X0X_VOICES.length === 27 && E.X0X_VOICES[0][0] === "909 BD" && E.X0X_VOICES[0][1] === 64 && E.X0X_VOICES[10][1] === 74 &&
     E.X0X_VOICES[11][0] === "808 BD" && E.X0X_VOICES[11][1] === 80 && E.X0X_VOICES[26][0] === "808 CY" && E.X0X_VOICES[26][1] === 95,
    "drums: the X0X voices after the kits in SRC (src 64..74, 80..95)");
  /* the mock device */
  const { m, rq, ev, teardown } = attachMock({});
  const sm = E.parse[C.SMP_INFO](await rq(E.req.smpInfo()));
  ok(js(sm.caps) === js([80, 80, 64]), "drums: SMP_INFO ends with each slot's KiB (USR3 64: the banks take 16)");
  const big = new Uint8Array(256);
  const w = E.parse[C.SMP_WRITE](await rq(E.req.smpWrite(2, 64 * 1024, big))), w1 = E.parse[C.SMP_WRITE](await rq(E.req.smpWrite(1, 64 * 1024, big)));
  ok(w.rc === 1 && w1.rc !== 1, "drums: USR3 refuses data past 64 KiB (USR2 takes it)");
  let L = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes()));
  ok(L.lanes.length === 16 && L.lanes.every((l) => l.src === 0 && l.ofs.every((v) => !v) && l.len === 1024) && L.ukit === 0, "drums: DRUM_LANES: 16 lanes, all as the kit");
  const one = { ofs: [3, -10, 0, 0, 0, -20, 0, -3], src: 2, hit: 4, start: 512, len: 256, snd: TRK };
  const r1 = E.parse[C.DRUM_LANE](await rq(E.req.drumLane(5, one)));
  ok(r1.lane === 5 && js({ ...r1, lane: undefined }) === js({ ...one, lane: undefined }), "drums: DRUM_LANE set, read back");
  L = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes({ ...L, lanes: L.lanes.map((l, i) => (i === 1 ? { ...l, ofs: [99, 0, 0, 0, 0, 0, 0, 0] } : l)) })));
  ok(L.lanes[1].ofs[0] === 24 && L.lanes[5].hit === 0, "drums: DRUM_LANES set: clamped, the whole block replaced");
  let K = E.parse[C.UKIT_LIST](await rq(E.req.ukitList()));
  ok(K.kits.length === 16 && K.kits[0].used && K.kits[0].name === "KIT 1" && !K.kits[1].used && K.kits[4].name === "KIT 5",
    "drums: UKIT_LIST (the mock's kit in slot 1; names are the slot numbers)");
  await rq(E.req.drumLane(2, { ...E.emptyLane(), src: 1, hit: 3 }));
  let o = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(4, 2)));
  const g = E.parse[C.UKIT_GET](await rq(E.req.ukitGet(4)));
  ok(o.rc === 0 && g.ok && g.kit.lanes[2].src === 1 && g.kit.lanes[2].hit === 3 && g.kit.lanes[0].src === E.DL.KIT0 + 5,
    "drums: UKIT_OP store: the lanes, KIT written as the kit (808)");
  o = E.parse[C.UKIT_OP](await rq([C.UKIT_OP, [4, 3, 0x52, 0]]));
  ok(o.rc === 1, "drums: UKIT_OP 3 (rename) is gone: refused");
  o = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(0, 0)));
  L = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes()));
  ok(o.rc === 0 && L.ukit === 1 && L.lanes[2].src === E.DL.KIT0 + 6 && L.lanes[0].ofs[0] === -2, "drums: UKIT_OP load: the project's lanes");
  const p = E.parse[C.UKIT_PUT](await rq(E.req.ukitPut(9, kit))), g9 = E.parse[C.UKIT_GET](await rq(E.req.ukitGet(9)));
  ok(p.rc === 0 && js(g9.kit) === js(kit), "drums: UKIT_PUT / UKIT_GET round trip (an import)");
  o = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(9, 1)));
  K = E.parse[C.UKIT_LIST](await rq(E.req.ukitList()));
  ok(o.rc === 0 && !K.kits[9].used && E.parse[C.UKIT_OP](await rq(E.req.ukitOp(9, 1))).rc === 1, "drums: UKIT_OP erase (an empty slot: rc 1)");
  m.state.smp[1].flash.set([1, 2, 3, 4, 5], 600);
  const sr = E.parse[C.SMP_READ](await rq(E.req.smpRead(1, 600, 5))), se = E.parse[C.SMP_READ](await rq(E.req.smpRead(2, 64 * 1024 - 10, 256)));
  ok(js([...sr.data]) === js([1, 2, 3, 4, 5]) && sr.offset === 600 && se.data.length === 10, "drums: SMP_READ (not past USR3's end)");
  /* version 2: the sends */
  let L2 = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(null, true)));
  ok(L2.v2 && L2.lanes.length === 16 && L2.lanes.every((l) => l.snd.rev === 0 && !l.snd.dly && !l.snd.cho), "drums v2: DRUM_LANES 2: every lane as it is (dry: REV 0)");
  const r2 = E.parse[C.DRUM_LANE](await rq(E.req.drumLane(2, { ...L2.lanes[2], snd: { rev: 31, dly: 0, cho: 0 } }, true)));
  ok(r2.lane === 2 && r2.snd.rev === 31 && r2.src === L2.lanes[2].src, "drums v2: DRUM_LANE 0x40 + 2: reverb on the snare only");
  L2 = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes()));
  L2 = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(L2)));     /* a version 1 set keeps the sends */
  L2 = E.parse[C.DRUM_LANES](await rq(E.req.drumLanes(null, true)));
  ok(L2.lanes[2].snd.rev === 31 && L2.lanes[3].snd.rev === 0, "drums v2: a version 1 set leaves the sends");
  o = E.parse[C.UKIT_OP](await rq(E.req.ukitOp(6, 2, "SENDS")));
  const g6 = E.parse[C.UKIT_GET](await rq(E.req.ukitGet(6, true)));
  ok(o.rc === 0 && g6.slot === 6 && g6.kit.lanes[2].snd.rev === 31, "drums v2: a kit stored with its sends, UKIT_GET 0x40 + slot");
  const kit2 = { ...kit, lanes: kit.lanes.map((l, i) => ({ ...l, snd: i === 4 ? { rev: 4, dly: 20, cho: 0 } : TRK })) };
  const p2 = E.parse[C.UKIT_PUT](await rq(E.req.ukitPut(10, kit2, true))), g10 = E.parse[C.UKIT_GET](await rq(E.req.ukitGet(10, true)));
  ok(p2.rc === 0 && p2.slot === 10 && js(g10.kit) === js(kit2), "drums v2: UKIT_PUT 0x40 + slot / UKIT_GET round trip with sends");
  ok(!ev.unknown.length && !ev.timeouts, "drums: no unmatched replies, no timeouts");
  teardown();
  /* a kit file: the kit and its samples */
  const slots = { 1: { hdr: Uint8Array.from({ length: 480 }, (_, i) => i & 255), data: Uint8Array.from({ length: 1001 }, (_, i) => (i * 7) & 255) } };
  const f = E.readKitFile(E.kitFile({ ...kit, lanes: kit.lanes.map((l, i) => (i === 3 ? { ...l, src: 2, snd: { rev: 5, dly: 6, cho: 7 } } : l)) }, slots));
  const oldFile = E.readKitFile(JSON.stringify({ ...JSON.parse(E.kitFile(kit)), kit: { ...JSON.parse(E.kitFile(kit)).kit, name: "BOOM" } }));
  ok(js(oldFile.kit) === js(kit) && !("name" in JSON.parse(E.kitFile(kit)).kit), "drums: kit files without a name; an older one's name ignored");
  ok(f.kit.lanes[3].src === 2 && js(f.kit.lanes[0]) === js(kit.lanes[0]) && js([...f.slots[1].data]) === js([...slots[1].data])
    && js([...f.slots[1].hdr]) === js([...slots[1].hdr]) && js(E.kitSlots(f.kit)) === js([0, 1, 2]) && f.kit.lanes[3].snd.cho === 7,
    "drums: a kit file round trip (kit + slot bytes, version 2 with the sends)");
  const v1f = JSON.parse(E.kitFile(kit, {}));
  v1f.version = 1;
  v1f.kit.lanes.forEach((l) => { delete l.snd; });
  ok(E.readKitFile(JSON.stringify(v1f)).kit.lanes.every((l) => l.snd.rev === 0 && !l.snd.dly), "drums: a version 1 kit file: every lane's sends as it is");
  let bad = false;
  try { E.readKitFile(JSON.stringify({ format: "other" })); } catch (e) { bad = true; }
  ok(bad, "drums: another file refused");
  /* a firmware without the drum switches: no reply */
  const x = attachMock({ drums: false });
  const nr = await x.rq(E.req.drumLanes(), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none");
  const xs = E.parse[C.SMP_INFO](await x.rq(E.req.smpInfo()));
  ok(nr === "none" && js(xs.caps) === js([80, 80, 80]), "drums: older firmware: no DRUM_LANES, every slot 80 KiB");
  x.teardown();
  /* a firmware with the lanes but without the sends: no reply to version 2, version 1 as before */
  const y = attachMock({ sends: false });
  const n2 = await y.rq(E.req.drumLanes(null, true), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none");
  const y1 = E.parse[C.DRUM_LANES](await y.rq(E.req.drumLanes()));
  const n37 = await y.rq(E.req.drumLane(1, null, true), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none");
  ok(n2 === "none" && n37 === "none" && !y1.v2 && y1.lanes.length === 16, "drums: firmware without the sends: no reply to v2, v1 answered");
  y.teardown();
}

/* ------------------------------------------------- snapshots (cmds 54..57) --- */
/* a snapshot area as the firmware writes it (snap_store.c): each stream in parts of 4,064 B, a 32-byte header each */
function snArea(sectors, list) {
  const area = new Uint8Array(sectors * E.SN.SECT).fill(0xFF), PAY = E.SN.SECT - E.SN.HEAD;
  let at = 0;
  for (const { slot, seq, stream } of list) {
    const parts = Math.ceil(stream.length / PAY);
    for (let p = 0; p < parts; p++, at++) {
      const o = at * E.SN.SECT, d = stream.subarray(p * PAY, (p + 1) * PAY), h = new Uint8Array(32), dv = new DataView(h.buffer);
      dv.setUint32(0, 0x31534E53, true); h[4] = slot; h[5] = p; h[6] = parts; h[7] = 1;
      dv.setUint32(8, seq, true); dv.setUint32(12, d.length, true); dv.setUint32(16, E.crc32(d), true);
      dv.setUint32(20, stream.length, true); dv.setUint32(24, E.crc32(stream), true); dv.setUint32(28, E.crc32(h.subarray(0, 28)), true);
      area.set(h, o); area.set(d, o + 32);
    }
  }
  return area;
}
/* the per-track patterns (ed_pat.c, commands 79..82, INFO tag 0x55) against the mock: the numbers == the firmware's, the tag,
   store / launch / scenes / copy / clear / duplicate, the slots' look; a build without them does not answer */
async function editorPatterns() {
  const C = E.CMD, ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_pat.c"), "utf8"), ec = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8");
  ok(/ED_PAT_LIST = 79, ED_PAT_LAUNCH, ED_SCENE, ED_PAT_OP/.test(ed) && C.PAT_LIST === 79 && C.PAT_LAUNCH === 80 && C.SCENE === 81 && C.PAT_OP === 82 &&
    /ed_b\(0x55\); ed_b\(2\);/.test(ec), "patterns: cmds 79..82 and INFO tag 0x55 == ed_pat.c / editor.c");
  {
    const { rq, teardown } = attachMock({});
    const info = await infoOf(rq);
    let none = false;
    try { await rq(E.req.patList(0), { timeout: 200, retries: 0, quiet: true }); } catch (e) { none = true; }
    ok(info.pat === null && none, "patterns: a build without them: no tag, no answer (no slots shown)");
    teardown();
  }
  const { m, rq, teardown } = attachMock({ pat: true });
  const info = await infoOf(rq);
  const list = async () => E.parse[C.PAT_LIST](await rq(E.req.patList(0)));
  ok(info.pat && info.pat.slots === 16 && info.pat.scenes === 16, "patterns: INFO tag 0x55: 16 slots a track, 16 scenes");
  let r = E.parse[C.PAT_OP](await rq(E.req.patOp(0, 0, 2))), L = await list();
  ok(r.rc === 0 && L.len[0][2] === 16 && L.tracks[0].cur === 2, "patterns: STORE the working copy into T1 3: it plays from there");
  r = E.parse[C.SCENE](await rq(E.req.scene(1, 0))); L = await list();
  ok(r.rc === 0 && L.scenes[0][0] === 2 && L.scenes[0][1] === 0 && L.len[1][0] === 16, "patterns: scene A stored: T1 3 shared, T2..DR new in slot A");
  r = E.parse[C.PAT_OP](await rq(E.req.patOp(1, 0, 2, 1, 4))); L = await list();
  const bad = E.parse[C.PAT_OP](await rq(E.req.patOp(1, 0, 2, 3, 4)));
  ok(r.rc === 0 && L.len[1][4] === 16 && bad.rc === 1 && !L.len[3][4], "patterns: COPY T1 3 to T2 5; to the drum track: refused");
  m.state.playing = true;
  r = E.parse[C.PAT_LAUNCH](await rq(E.req.patLaunch(1, 4, 0))); L = await list();
  const q = E.patSlotView(L, 1, 4), p = E.patSlotView(L, 1, 0);
  ok(r.rc === 0 && L.tracks[1].req === 4 && L.tracks[1].when === 0 && q.cls === "q" && p.cls === "on" && p.text === "16",
    "patterns: a launch while playing waits (amber), the playing slot green with its LEN");
  m.sim.patTick(); L = await list();
  ok(L.tracks[1].cur === 4 && E.patSlotView(L, 1, 4).cls === "on" && E.patSlotView(L, 1, 0).cls === "used", "... played: green, the old one stored");
  r = E.parse[C.PAT_OP](await rq(E.req.patOp(2, 1, 4)));
  ok(r.rc === 2, "patterns: CLEAR while playing: refused (stop first)");
  m.state.playing = false;
  r = E.parse[C.PAT_OP](await rq(E.req.patOp(2, 1, 4))); L = await list();
  ok(r.rc === 0 && !L.len[1][4] && E.patSlotView(L, 1, 4).cls === "on", "... stopped: cleared");
  r = E.parse[C.PAT_OP](await rq(E.req.patOp(3, 2, 0))); L = await list();
  ok(r.rc === 0 && L.tracks[2].cur === 1 && L.len[2][1] === 16, "patterns: DUPLICATE into the first free slot (T3 2), playing it");
  r = E.parse[C.SCENE](await rq(E.req.scene(0, 0))); L = await list();
  ok(r.rc === 0 && L.tracks.map((x) => x.cur).join() === L.scenes[0].join() && E.patUsers(L, 0, 2) === "A",
    "patterns: scene A launched: every track its pattern; T1 3 is used by A");
  L.changed = 1;
  ok(E.patSlotView(L, 0, 2).text === "16*", "patterns: the playing pattern changed since: 16*");
  /* PAT_READ / PAT_WRITE: a pattern that does not play, read and written in chunks of 256 bytes */
  ok(/ED_PAT_READ, ED_PAT_WRITE/.test(ed) && C.PAT_READ === 83 && C.PAT_WRITE === 84 && E.PATREC.CHUNK === 256 &&
     /#define PAT_REC_MAX \(6u \+ 3u \* 64u \+ NSTEP \/ 8u \+ 10u \* NSTEP \+ STEPX_ENC_TRK_MAX\)/.test(readFileSync(join(HERE, "../firmware/src/storage/sections/sec_codec.c"), "utf8")),
    "patterns: cmds 83 / 84 and the chunk size == ed_pat.c / pat.c");
  {
    const synth = (len, f) => ({ flags: 0, hdr: [len, 1, 20, 50], mot: null, sx: null,
      raw: Array.from({ length: 64 }, (_, i) => (i < len && f(i) ? [40 + (i % 24), 0, 0, 0, 1, 0, i % 3, 100, i % 4, i % 2] : E.patRawEmpty(false))) });
    for (const [what, o] of [["a sparse pattern (codec B)", synth(16, (i) => i % 4 === 0)], ["a full 64-step pattern", synth(64, () => true)]]) {
      const b = E.patRecBuild(o, false), back = E.patRecParse(b, false);
      ok(back && eq(Array.from(E.patRecBuild(back, false)), Array.from(b)) && back.hdr.join() === o.hdr.join() &&
         o.raw.every((r, i) => i >= o.hdr[0] || r.join() === back.raw[i].join()), `patterns: ${what} (${b.length} bytes): the record round trip`);
      const a = 5 + Math.ceil(o.hdr[0] / 8) + 10 * o.raw.slice(0, o.hdr[0]).filter((r) => r.join() !== E.patRawEmpty(false).join()).length;
      ok(b.length <= a && !!(b[0] & E.PATREC.B) === (b.length < a), `patterns: ${what}: the shorter codec chosen (${b.length} against ${a} bytes in codec A)`);
    }
    const mo = synth(8, (i) => i < 3);
    mo.mot = [2, 5, 7, 9, 6, 8, 10]; mo.sx = [1, 2, 3, 4, 5]; mo.flags = E.PATREC.ON;
    const mb = E.patRecBuild(mo, false), mp = E.patRecParse(mb, false);
    ok(mp && mp.mot.join() === mo.mot.join() && mp.sx.join() === mo.sx.join() && (mp.flags & E.PATREC.ON), "patterns: motion, step extras and the play bit kept as they came");
    const dr = { flags: 0, hdr: [16, 0, 0, 100], mot: null, sx: null, raw: Array.from({ length: 64 }, (_, i) => (i % 4 ? E.patRawEmpty(true) : E.patDrumRaw({ on: 1 << (i % 16), lvl: new Array(16).fill(0).map((_, l) => (l === i % 16 ? 3 : 0)), rat: new Array(16).fill(0).map((_, l) => (l === i % 16 ? 1 : 0)) }))) };
    const db = E.patRecBuild(dr, true), dp = E.patRecParse(db, true);
    ok(dp && E.patRecParse(db, false) === null && E.patRecParse(E.patRecBuild(synth(4, () => true), false), true) === null &&
       dr.raw.every((r, i) => i >= 16 || r.join() === dp.raw[i].join()), "patterns: a drum record: only for the drum track, a synth one only for a synth track");
    const d0 = E.patDrumFrom(dr.raw[0], 0);
    ok(d0.on === 1 && d0.lvl[0] === 3 && d0.rat[0] === 1 && E.patDrumRaw(d0).join() === dr.raw[0].join(), "patterns: a drum step <-> its lanes (2 bits each)");
    const sx = E.patStepFrom([60, 0, 0, 0, 1, 0, 3, 90, 2, 1], 5);
    ok(sx.n === 1 && sx.notes[0] === 60 && sx.flags === 3 && sx.vel === 90 && E.patStepRaw(sx).join() === "60,0,0,0,1,0,3,90,2,1", "patterns: a step <-> the editor's step object");
    ok(E.patRecParse(Uint8Array.from([0x20, 16, 0, 0, 0, 1]), false) === null && E.patRecParse(Uint8Array.from([0x00, 16, 0, 0, 0, 0, 0]), false) === null &&
       E.patRecParse(Uint8Array.from([0x60, 16, 0, 0, 0, 0, 0]), false) === null && E.patRecParse(Uint8Array.from([0x50, 16, 0, 0, 0, 0, 0]), false) === null,
     "patterns: a record cut short, without the version bits, of a later version, a V2 with PF_SX: refused");
  {   /* V2 (phase 3): the chunk is the automation store's list, up to 128 events; kept as it came, the version too */
    const mot = [100]; for (let i = 0; i < 100; i++) mot.push(i & 63 | (i & 64), 30, i & 127);
    const v2 = Uint8Array.from([0x40 | 1, 16, 0, 0, 0, ...mot, 0, 0]), p2 = E.patRecParse(v2, false);
    ok(p2 && p2.mot.length === 301 && (E.patRecBuild(p2, false)[0] & 0xE0) === 0x40 && eq(Array.from(E.patRecBuild(p2, false)), Array.from(v2)),
       "patterns: a V2 record (100 events) parsed, built back the same, V2");
  }
    /* the mock: write a slot that is not playing, read it back, the list's LEN follows */
    const rec = E.patRecBuild(synth(12, (i) => i % 2 === 0), false);
    await E.patWriteAll(rq, 0, 6, rec);
    const got = await E.patReadAll(rq, 0, 6);
    L = await list();
    ok(eq(Array.from(got), Array.from(rec)) && L.len[0][6] === 12 && E.patSlotView(L, 0, 6).cls === "used live" && E.patSlotView(L, 0, 6).text === "12*",
      "patterns: PAT_WRITE of a slot that does not play, PAT_READ gives the bytes back, the list shows its LEN, kept as its edits not saved (issue 142: 12*)");
    /* issue 142: the live patterns (edits not saved), the firmware's PAT_LIST bits, SAVE (op 4) and RELOAD (op 5), + 4 the saved one */
    {
      const pf = readFileSync(join(HERE, "../firmware/src/storage/sections/pat.c"), "utf8");
      ok(/op == 4u\)\s*rc = pat_save_slot/.test(ed) && /op == 5u\)\s*rc = pat_reload_slot/.test(ed) && /ed_b3\(m & 127u, \(m >> 7\) & 127u, m >> 14\)/.test(ed) &&
         /static int pat_live_write/.test(pf) && E.req.patOp(5, 1, 2)[1][0] === 5,
        "patterns: PAT_OP 4 SAVE / 5 RELOAD and the live bits (3 bytes a track after the scenes) == ed_pat.c");
      const rec2 = E.patRecBuild(synth(8, () => true), false);
      await E.patWriteAll(rq, 0, 7, rec2);              /* (a slot that held nothing: its edits, nothing saved) */
      await rq(E.req.patOp(4, 0, 6)); L = await list();
      ok(L.live && !((L.live[0] >> 6) & 1) && E.patSlotView(L, 0, 6).text === "12" && E.patSlotView(L, 0, 7).text === "8*",
        "patterns: SAVE (op 4) of slot 7: its edits the saved pattern, no * (slot 8 still has its own)");
      await E.patWriteAll(rq, 0, 6, rec2); L = await list();
      ok(E.patSlotView(L, 0, 6).text === "8*", "... an edit of slot 7 again: 8* (8 steps, not saved)");
      await rq(E.req.patOp(5, 0, 6)); L = await list();
      ok(!((L.live[0] >> 6) & 1) && E.patSlotView(L, 0, 6).text === "12", "... RELOAD (op 5): the edit dropped, the saved 12 steps back");
    }
    {   /* a firmware before the live patterns: no bits after the scenes, no marks */
      const old = attachMock({ pat: "old" });
      await infoOf(old.rq);
      const Lo = E.parse[C.PAT_LIST](await old.rq(E.req.patList(0)));
      ok(Lo.live === null && Lo.len && E.patSlotView(Lo, 0, 0).cls === "", "patterns: a firmware before the live patterns: no live bits (null), no marks, nothing offered");
      old.teardown();
    }
    const big = E.patRecBuild(synth(64, () => true), false);
    await E.patWriteAll(rq, 1, 7, big);
    ok(big.length > 256 && eq(Array.from(await E.patReadAll(rq, 1, 7)), Array.from(big)), `patterns: a record of ${big.length} bytes goes in chunks of 256 (and comes back)`);
    ok((await E.patReadAll(rq, 2, 9)).length === 0, "patterns: an empty slot reads as nothing");
    let r2 = E.parse[C.PAT_WRITE](await rq(E.req.patWrite(0, 8, 100, 300, new Uint8Array(10))));
    ok(r2.rc === 1, "patterns: a chunk that does not start at 0 (nothing started): rc 1");
    r2 = E.parse[C.PAT_WRITE](await rq(E.req.patWrite(3, 8, 0, rec.length, rec)));
    ok(r2.rc === 2, "patterns: a synth record for the drum track: rc 2");
    m.state.patBusy = true;
    let msg = "";
    try { await E.patWriteAll(rq, 0, 9, rec); } catch (e) { msg = e.message; }
    m.state.patBusy = false;
    ok(/busy/.test(msg), "patterns: the device busy (proj_tmp lent): asked again, then an error saying so");
    m.state.playing = true;
    msg = "";
    try { await E.patWriteAll(rq, 0, 6, new Uint8Array(0)); } catch (e) { msg = e.message; }
    await E.patWriteAll(rq, 0, 10, rec);
    L = await list();
    ok(/not stored/.test(msg) && L.len[0][6] === 12 && L.len[0][10] === 12, "patterns: playing: a write goes, a clear (total 0) is refused (rc 4)");
    m.state.playing = false;
    await E.patWriteAll(rq, 0, 6, new Uint8Array(0));
    L = await list();
    ok(L.len[0][6] === 0 && (await E.patReadAll(rq, 0, 6)).length === 0, "patterns: total 0 clears the slot");
    r = E.parse[C.PAT_OP](await rq(E.req.patOp(1, 0, 10, 1, 11)));
    ok(r.rc === 0 && eq(Array.from(await E.patReadAll(rq, 1, 11)), Array.from(rec)), "patterns: COPY carries the record");
  }
  teardown();
}

async function editorSnapshots() {
  const C = E.CMD;
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_snap.c"), "utf8"), sc = readFileSync(join(HERE, "../firmware/src/storage/snapshots/snapshots.c"), "utf8");
  const rcs = (sc.match(/enum \{ SNE_OK,([^}]*)\}/) || ["", ""])[1].split(",").length + 1;
  ok(/ED_SN_LIST = 54, ED_SN_OP, ED_SN_READ, ED_SN_WRITE/.test(ed) && C.SN_LIST === 54 && C.SN_WRITE === 57 && rcs === E.SN.RC.length,
    "snapshots: cmds 54..57 and the rc names == ed_snap.c / snapshots.c");
  const { m, rq, teardown } = attachMock({ });
  let L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(L.version === 1 && L.shown === 4 && L.nslot === 9 && L.sectors === 8 && L.free === 8 && L.slots.every((s) => s.state === "empty"),
    "snapshots: SN_LIST of an empty area (4 slots + BEFORE LOAD, 8 sectors)");
  let r = E.parse[C.SN_OP](await rq(E.req.snOp(0, 1, "MY SET")));
  L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(r.rc === 0 && L.slots[1].state === "ok" && L.slots[1].name === "MY SET" && L.slots[1].size > 48 && L.free === 7, "snapshots: SN_OP save with a name");
  const st = await E.snReadAll(rq, 1, L.slots[1].size);
  ok(E.snInfo(st).name === "MY SET" && st.length === L.slots[1].size, "snapshots: export (SN_READ, CRC per chunk)");
  const f = E.snapFile(st), back = E.readSnapFile(f);
  ok(eq(Array.from(back), Array.from(st)), "snapshots: .optimist-snap file round trip");
  let bad = false;
  const f2 = f.slice(); f2[20] ^= 1;
  try { E.readSnapFile(f2); } catch (e) { bad = /CRC/.test(e.message); }
  ok(bad, "snapshots: a damaged file refused (CRC)");
  await E.snWriteAll(rq, 3, back);
  L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(L.slots[3].name === "MY SET" && eq(Array.from(await E.snReadAll(rq, 3, L.slots[3].size)), Array.from(st)), "snapshots: import (SN_WRITE) into slot 4: the same bytes");
  /* a chunk with a wrong CRC: rc 12, sent again by the editor's loop */
  {
    let flips = 0;
    const rq2 = (q, o) => { if (q[0] === C.SN_WRITE && q[1][0] === 1 && !flips++) q = [q[0], q[1].map((v, i) => (i === 5 ? v ^ 1 : v))]; return rq(q, o); };
    await E.snWriteAll(rq2, 2, back);
    L = E.parse[C.SN_LIST](await rq(E.req.snList()));
    ok(flips > 1 && L.slots[2].name === "MY SET", "snapshots: import with a bad chunk: sent again, written");
  }
  const notSnap = back.slice(); notSnap[48] = 9; notSnap[52] = 9;
  let why = "";
  try { await E.snWriteAll(rq, 2, notSnap); } catch (e) { why = e.message; }
  ok(/not a snapshot/.test(why) && E.parse[C.SN_LIST](await rq(E.req.snList())).slots[2].state === "ok", "snapshots: a stream that does not parse refused at the commit, the slot as it was");
  r = E.parse[C.SN_OP](await rq(E.req.snOp(1, 1)));
  L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(r.rc === 0 && L.slots[8].state === "ok" && L.slots[8].shown, "snapshots: load: BEFORE LOAD holds the state before it");
  r = E.parse[C.SN_OP](await rq(E.req.snOp(3, 1, "RENAMED")));
  L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(r.rc === 0 && L.slots[1].name === "RENAMED", "snapshots: rename");
  r = E.parse[C.SN_OP](await rq(E.req.snOp(2, 1)));
  L = E.parse[C.SN_LIST](await rq(E.req.snList()));
  ok(r.rc === 0 && L.slots[1].state === "empty", "snapshots: clear");
  r = E.parse[C.SN_OP](await rq(E.req.snOp(1, 1)));
  ok(r.rc === 8 && E.SN.RC[r.rc] === "empty", "snapshots: load of an empty slot: rc 8 (empty)");
  teardown();
  /* the backup's SNAP object: the raw area parsed as the firmware scans it */
  {
    const s1 = st, s2 = Uint8Array.from({ length: 9000 }, (_, i) => (i < 48 ? st[i] : i & 255));
    const area = snArea(8, [{ slot: 0, seq: 3, stream: s1 }, { slot: 0, seq: 5, stream: back }, { slot: 8, seq: 4, stream: s2 }]);
    const got = E.snAreaStreams(area);
    ok(got.length === 2 && got[0].slot === 0 && got[0].seq === 5 && got[1].slot === 8 && eq(Array.from(got[1].stream), Array.from(s2)),
      "snapshots: the backup's raw area: each slot's newest (a 3-sector one too)");
    const a2 = area.slice(); a2[E.SN.SECT * 3 + 40] ^= 1;   /* (a byte of slot 8's 2nd part) */
    ok(E.snAreaStreams(a2).length === 1, "snapshots: ... a damaged part: that snapshot left out");
  }
  /* a firmware without snapshots: no reply */
  const x = attachMock({ snapshots: false });
  const nr = await x.rq(E.req.snList(), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none");
  ok(nr === "none", "snapshots: older firmware: no reply to SN_LIST (the editor says so)");
  x.teardown();
}

/* ------------------------------------------------- backup / restore (cmds 43..48) --- */
async function editorBackup() {
  const C = E.CMD, js = JSON.stringify;
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/ed_backup.c"), "utf8");
  ok(/ED_BK_LIST = 43, ED_BK_READ, ED_BK_BEGIN, ED_BK_DATA, ED_BK_COMMIT, ED_BK_END/.test(ed) && C.BK_LIST === 43 && C.BK_END === 48,
    "backup: cmds 43..48 == ed_backup.c");
  const fwTags = [...ed.matchAll(/^ {4}\{\{'(\w)', '(\w)', '(\w)', '(\w)'\}, BK_(ST|USR)/gm)].map((m) => m.slice(1, 5).join(""));
  ok(fwTags.join() === "SETT,DLNS,PRJ1,PRJ2,PRJ3,PRJ4,AUTO,UPR1,UPR2,UKIT,UPF6,CZBK,USR1,USR2,USR3" && fwTags.every((x) => E.BK.NAMES[x]),
    "backup: the firmware's objects (order: drum records before the projects; UPF6 with FELUCCA_UP_FM6), each named in the editor");
  /* the file */
  const objs = [{ tag: "PRJ1", kind: "st", data: Uint8Array.from({ length: 3840 }, (_, i) => i & 255) },
    { tag: "USR2", kind: "usr", fm6: true, data: new Uint8Array(8192).fill(7) }];
  const fb = E.backupFile({ version: "x", magic: "FUNA", switches: 63, bk: 1 }, objs, "2026-10-06");
  const back = E.readBackupFile(fb);
  ok(back.objects.length === 2 && js([...back.objects[0].data]) === js([...objs[0].data]) && back.objects[1].fm6 && back.device.magic === "FUNA"
    && back.created === "2026-10-06", "backup file: round trip (header, objects, flags)");
  let bad = 0;
  for (const cut of [fb.slice(0, fb.length - 10), Uint8Array.from(fb, (x, i) => (i === 3000 ? x ^ 1 : x)), new Uint8Array(20)]) {
    try { E.readBackupFile(cut); } catch (e) { bad++; }
  }
  ok(bad === 3, "backup file: cut short, a flipped bit, another file: refused");
  /* the mock device: back up, wipe, restore, compare */
  const { m, rq, ev, teardown } = attachMock({});
  const st = m.state;
  st.bk.objs.PRJ1 = Uint8Array.from({ length: 3640 }, (_, i) => (i * 3) & 255);
  st.bk.objs.UKIT = Uint8Array.from({ length: 3784 }, (_, i) => (i * 5) & 255);
  st.bk.objs.SETT = Uint8Array.from({ length: 120 }, (_, i) => i);
  let L = await E.bkListAll(rq);
  ok(L.version === 4 && L.n === 14 && L.objs.length === 14 && L.magic === "FUNB" && L.objs[2].tag === "PRJ1" && L.objs[2].hasData && L.objs[2].len === 3640 &&
    L.objs[2].crc === E.crc32(st.bk.objs.PRJ1) && L.objs[10].tag === "FM6B" && L.objs[10].kind === "fm6" && !L.objs[10].inBuild && !L.objs[10].hasData && L.objs[10].len === 0 &&
    L.objs.slice(11).every((o) => o.kind === "usr") && L.caps && L.caps.usrCap[2] === 65536 && L.caps.trk === 780,
    "backup: BK_LIST v3 (14 objects, FM6B listed but never in a build, lengths, CRCs, what the build holds)");
  {   /* paged (ed_backup.c BK_PAGE: a list longer than one reply): the same list, the caps with the last page */
    const fw = readFileSync(join(HERE, "../firmware/src/io/editor/ed_backup.c"), "utf8");
    const pm = attachMock({ bkPage: 5 }), seen = [];
    pm.m.state.bk.objs = st.bk.objs;
    const LP = await E.bkListAll((r, o) => { seen.push(r[1][1]); return pm.rq(r, o); });
    const P0 = E.parse[C.BK_LIST](await pm.rq(E.req.bkList(0)));
    ok(/#define BK_VERSION 4u/.test(fw) && E.BK.VERSION === 4 && js(seen) === js([0, 5, 10]) && P0.first === 0 && P0.count === 5 && !P0.caps &&
      js(LP.objs) === js(L.objs) && js(LP.caps) === js(L.caps),
      "backup: BK_LIST in pages of 5 (first 0, 5, 10): the same 14 objects and caps as one reply");
    ok(await pm.rq(E.req.bkList(0).map((x, k) => (k ? [2] : x)), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none") === "none",
      "backup: a v2 editor and a list longer than one reply: no reply (no backup shown, never a part of the list)");
    pm.teardown();
    const p2 = attachMock({ bkVersion: 2 });
    p2.m.state.bk.objs = st.bk.objs;
    const L2 = await E.bkListAll(p2.rq);
    ok(L2.version === 2 && js(L2.objs) === js(L.objs) && js(L2.caps) === js(L.caps), "backup: an older firmware (v2, one reply): the same list");
    p2.teardown();
  }
  const saved = {};
  let chunks = 0, crcOk = true, wrOk = true;
  for (const o of L.objs.filter((x) => x.hasData && x.kind === "st")) {   /* (USR1: the mock's FM6 bank, another path) */
    const d = new Uint8Array(o.len);
    for (let off = 0; off < o.len;) {
      const r = E.parse[C.BK_READ](await rq(E.req.bkRead(o.i, off)));
      crcOk = crcOk && r.crc === E.crc32(Uint8Array.from(r.data));
      d.set(r.data, off);
      off += r.data.length;
      chunks++;
    }
    saved[o.tag] = d;
  }
  ok(Object.keys(saved).join() === "SETT,PRJ1,UKIT" && E.crc32(saved.UKIT) === L.objs[9].crc && chunks === 1 + 15 + 15 && crcOk, "backup: BK_READ in 256-byte chunks, CRCs right");
  st.bk.objs = {};
  for (const [tag, d] of Object.entries(saved)) {
    const i = L.objs.find((o) => o.tag === tag).i;
    let r = E.parse[C.BK_BEGIN](await rq(E.req.bkBegin(i, d.length, E.crc32(d))));
    for (let off = 0; off < d.length && !r.rc; off += 256) r = E.parse[C.BK_DATA](await rq(E.req.bkData(i, off, d.subarray(off, off + 256))));
    r = r.rc ? r : E.parse[C.BK_COMMIT](await rq(E.req.bkCommit(i)));
    wrOk = wrOk && r.rc === 0;
  }
  const end = E.parse[C.BK_END](await rq(E.req.bkEnd(true)));
  ok(wrOk && end.rc === 0 && st.bk.reboots === 1 && Object.entries(saved).every(([k, d]) => js([...st.bk.objs[k]]) === js([...d])),
    "restore: BEGIN / DATA / COMMIT, END: every object byte for byte, the device restarts");
  /* torn: a transfer stopped before COMMIT writes nothing; a bad chunk CRC is refused */
  const i1 = L.objs.find((o) => o.tag === "SETT").i, other = new Uint8Array(120).fill(9);
  await rq(E.req.bkBegin(i1, 120, E.crc32(other)));
  const bd = E.req.bkData(i1, 0, other);
  bd[1][4] ^= 1;
  ok(E.parse[C.BK_DATA](await rq(bd)).rc === 2, "restore: a chunk with a wrong CRC: rc 2");
  await rq(E.req.bkEnd(false));
  ok(js([...st.bk.objs.SETT]) === js([...saved.SETT]) && st.bk.reboots === 1, "restore: stopped before COMMIT (abort): nothing written, no restart");
  st.playing = true;
  ok(E.parse[C.BK_BEGIN](await rq(E.req.bkBegin(i1, 120, 0))).rc === 3, "restore: refused while playing (rc 3)");
  {   /* SLOOP 2.4: the user presets' and the sample slots' flash writes too (rc 3; SMP_WRITE 5) */
    const FO = { timeout: 2500, retries: 0 }, up0 = st.bank[0], smp0 = Array.from(st.smp[0].flash.subarray(0, 16));
    const rcs = [E.parse[C.UP_ERASE](await rq(E.req.upErase(0), FO)).rc, E.parse[C.UP_STORE](await rq(E.req.upStore(1, "X"), FO)).rc,
      E.parse[C.SMP_BEGIN](await rq(E.req.smpBegin(0), FO)).rc, E.parse[C.SMP_ERASE](await rq(E.req.smpErase(0), FO)).rc,
      E.parse[C.SMP_WRITE](await rq(E.req.smpWrite(0, E.SMP.DATA_OFF, new Uint8Array(4)), FO)).rc];
    ok(js(rcs) === js([3, 3, 3, 3, 5]) && st.bank[0] === up0 && js(Array.from(st.smp[0].flash.subarray(0, 16))) === js(smp0),
      "flash writes refused while playing: UP_ERASE, UP_STORE, SMP_BEGIN, SMP_ERASE rc 3, SMP_WRITE rc 5; nothing changed");
  }
  st.playing = false;
  teardown();
  /* a build without the kit bank: listed, not written; the plan leaves it out */
  const y = attachMock({ bkOff: ["UKIT"] });
  L = await E.bkListAll(y.rq);
  const iK = L.objs.find((o) => o.tag === "UKIT").i;
  const plan = E.bkPlan({ objects: [{ tag: "UKIT", kind: "st", data: saved.UKIT }, { tag: "PRJ1", kind: "st", data: saved.PRJ1 },
    { tag: "SLOG", kind: "st", data: new Uint8Array(4) }] }, L);
  ok(!L.objs[iK].inBuild && E.parse[C.BK_BEGIN](await y.rq(E.req.bkBegin(iK, 10, 0))).rc === 5 &&
    js(plan.map((x) => x.why)) === js(["bkNotInBuild", "", "bkUnknown"]), "restore: an object the build has not: rc 5, the editor skips it (and unknown tags)");
  y.teardown();
  {   /* a restore checks every storage object before it writes any (BK_VERSION 4: COMMIT with the second byte 1) */
    const mk = (tag) => ({ o: { tag, kind: "st", data: saved[tag] }, d: null });
    const bad = attachMock({ bkBad: ["UKIT"] });
    bad.m.state.bk.objs = { SETT: new Uint8Array(saved.SETT).fill(7), PRJ1: new Uint8Array(saved.PRJ1).fill(8), UKIT: new Uint8Array(saved.UKIT).fill(9) };
    const before = js(Object.values(bad.m.state.bk.objs).map((d) => [...d]));
    const LB = await E.bkListAll(bad.rq);
    const set = ["SETT", "PRJ1", "UKIT"].map((tag) => ({ ...mk(tag), d: LB.objs.find((x) => x.tag === tag) }));
    const refused = await E.bkCheckAll(bad.rq, LB, set);
    ok(LB.version === 4 && js(refused) === js(["UKIT"]) && js(Object.values(bad.m.state.bk.objs).map((d) => [...d])) === before &&
      bad.m.state.bk.dry === 2 && bad.m.state.bk.reboots === 0,
      "restore: every object checked first (check-only COMMITs): the set with a bad one (UKIT, rc 8) is found, nothing written");
    bad.teardown();
    const good = attachMock({});
    good.m.state.bk.objs = { SETT: new Uint8Array(saved.SETT).fill(7) };
    const LG = await E.bkListAll(good.rq);
    const none = await E.bkCheckAll(good.rq, LG, [{ ...mk("SETT"), d: LG.objs.find((x) => x.tag === "SETT") }]);
    ok(none.length === 0 && good.m.state.bk.objs.SETT[0] === 7, "restore: a set that would all load passes the check, and the check wrote nothing");
    good.teardown();
    const old = attachMock({ bkVersion: 3, bkBad: ["UKIT"] });
    const LO = await E.bkListAll(old.rq);
    const o0 = await E.bkCheckAll(old.rq, LO, [{ ...mk("UKIT"), d: LO.objs.find((x) => x.tag === "UKIT") }]);
    ok(LO.version === 3 && o0.length === 0 && !old.sent[E.CMD.BK_BEGIN], "restore: an older firmware (v3) has no check-only COMMIT: not asked, nothing sent");
    old.teardown();
  }
  /* the FM6 bank object (dropped 2026-10-18): listed, never in a build, never written (rc 5); an older backup's one is skipped */
  const z = attachMock({});
  L = await E.bkListAll(z.rq);
  const fmb = { objects: [{ tag: "FM6B", kind: "fm6", fm6: false, data: new Uint8Array(4096) }, { tag: "USR2", kind: "usr", fm6: true, data: new Uint8Array(8192) }] };
  ok(L.objs.every((o) => !o.fm6) && js(E.bkPlan(fmb, L).map((x) => x.why)) === js(["bkNotInBuild", "bkNotInBuild"])
    && E.parse[E.CMD.BK_BEGIN](await z.rq(E.req.bkBegin(10, 4096, 0))).rc === 5,
    "backup: the FM6 bank object is never in a build: its restore is skipped, BK_BEGIN says rc 5 (not in this build)");
  const sp = E.bkSlotParts(new Uint8Array(512 + 100));
  ok(sp.hdr.length === E.SMP.HDR_LEN && sp.data.length === 100, "restore: a sample slot object -> header + data (the sample upload)");
  z.teardown();
  /* a backup of a full build restored onto a reduced one: the report (skipped objects, stand-ins) before the confirm */
  {
    const prj = new Uint8Array(3640);
    prj.set([0x41, 0x4E, 0x55, 0x46], 0);                /* "FUNA" (LE): a backup from before ENV2 DEST, FUNB's layout */
    prj[214] = 0; prj[214 + 780] = 11; prj[214 + 1560] = 4;   /* ANALOG, PHYS, SAMPLE */
    new DataView(prj.buffer).setInt16(198 + 1560, 6, true);   /* track 3: the SCRCH set */
    new DataView(prj.buffer).setInt16(2538, 1, true);         /* the drum kit DEEP */
    const full = { objects: [{ tag: "PRJ1", kind: "st", data: prj }, { tag: "USR3", kind: "usr", data: new Uint8Array(73728) },
      { tag: "UKIT", kind: "st", data: new Uint8Array(10) }, { tag: "SLOG", kind: "st", data: new Uint8Array(4) }] };
    const r = attachMock({ bkOff: ["UKIT"], caps: { eng: 0x3FF & ~(1 << 5), kits: 2 ** 37 - 1 - 2, sets: 0xBF } });
    const LR = await E.bkListAll(r.rq);
    const rep = E.bkReport(full, LR), pl = E.bkPlan(full, LR);
    ok(rep.some((x) => /USR3: .*larger.*72 > 64 KiB/.test(x)) && rep.some((x) => /UKIT: not in this build/.test(x)) &&
      rep.some((x) => /SLOG: not a kind/.test(x)) && rep.some((x) => /PRJ1 track 2 uses PHYS: plays ANALOG, settings kept/.test(x)) &&
      rep.some((x) => /PRJ1 track 3 uses the SCRCH set/.test(x)) && rep.some((x) => /PRJ1 drums use kit DEEP/.test(x)) &&
      js(pl.map((x) => x.why)) === js(["", "bkTooBig", "bkNotInBuild", "bkUnknown"]),
      "restore onto a reduced build: the report names skipped objects (too big, not in the build, unknown) and the stand-ins");
    /* a section record (FELUCCA_SECTIONS 16, firmware sec_codec.c), compressed: track 2 on PHYS, the drums on DEEP */
    const rec = [0, 0, 0, 0, 0, 0, 0, 0, 0];         /* flags, globals mask (none), sel + rsv */
    for (let t = 0; t < 4; t++) {
      const pm = new Array(9).fill(0), vals = [];
      if (t === 1 || t === 3) { pm[61 >> 3] |= 1 << (61 & 7); vals.push(t === 3 ? 1 : 0, 0); }
      rec.push(t === 1 ? 11 : 0, 0, ...pm, ...vals, 0, 0);   /* engine, preset, mask, values, steps mask (LEN 16) */
    }
    rec.push(0, 0, 0, 0, 0);                          /* fm6_has, dl_hash */
    const rep2 = E.bkReport({ objects: [{ tag: "S03 ", kind: "sec", data: Uint8Array.from(rec) }] }, LR);
    ok(rep2.some((x) => /section C track 2 uses PHYS: plays ANALOG/.test(x)) && rep2.some((x) => /section C drums use kit DEEP/.test(x)),
      "a compressed section record: its tracks read for the report");
    /* with a motion chunk (FELUCCA_MOTION, sec_codec.c SEC_MOT: flags bit 2, count, PLAY bits, 3 bytes an event) */
    const noMot = { ...LR, caps: { ...LR.caps, bits: Array.from({ length: 11 }, (_, i) => (i === 10 ? 0x7F & ~(1 << 6) : 0x7F)) } };
    const withMot = { ...LR, caps: { ...LR.caps, bits: Array(11).fill(0x7F) } };
    const mrec = Uint8Array.from([rec[0] | 4, 2, 1, 5, 1, 40, 9, 2, 60, ...rec.slice(1)]);
    const rep3 = E.bkReport({ objects: [{ tag: "S03 ", kind: "sec", data: mrec }] }, noMot);
    ok(rep3.some((x) => /section C track 2 uses PHYS/.test(x)) && rep3.some((x) => /section C has a motion recording \(2 events\): this build has none/.test(x)) &&
      !E.bkReport({ objects: [{ tag: "S03 ", kind: "sec", data: mrec }] }, withMot).some((x) => /motion/.test(x)),
      "a section record with a motion chunk: its tracks read past it; a build without motion recording says so");
    const rawm = Uint8Array.from([1 | 4, 1, 1, 0, 1, 50, ...prj.subarray(8, prj.length - 4)]);
    const rep4 = E.bkReport({ objects: [{ tag: "S01 ", kind: "sec", data: rawm }] }, withMot);
    ok(rep4.some((x) => /section A track 2 uses PHYS: plays ANALOG/.test(x)) && rep4.some((x) => /section A drums use kit DEEP/.test(x)) &&
      E.bkReport({ objects: [{ tag: "S01 ", kind: "sec", data: rawm.subarray(0, 5) }] }, withMot).some((x) => /older format/.test(x)),
      "... a raw record with motion (the project less magic, size and sum): its tracks; a cut chunk does not parse");
    /* codec B steps (sec_codec.c SEC_RAW | SEC_B, flags 0x11): per step a mask of its
       non-zero bytes (bit 7: a second mask byte, bytes 7..9), then those bytes; codec A records (above) still read */
    const recB = [0x11, 0, 0, 0, 0, 0, 0, 0, 0];
    for (let t = 0; t < 4; t++) {
      const pm = new Array(9).fill(0), vals = [];
      if (t === 1 || t === 3) { pm[61 >> 3] |= 1 << (61 & 7); vals.push(t === 3 ? 1 : 0, 0); }
      recB.push(t === 1 ? 11 : 0, 0, ...pm, ...vals, 0x05, 0);   /* steps 1 and 3 */
      recB.push(0x11, 48, 1);                                   /* step 1: note, n */
      recB.push(0x91, 0x01, 50, 1, 100);                        /* step 3: note, n, vel (the second mask byte) */
    }
    recB.push(0, 0, 0, 0, 0);
    const rb = Uint8Array.from(recB), repB = (d) => E.bkReport({ objects: [{ tag: "S03 ", kind: "sec", data: d }] }, LR);
    const rbm = Uint8Array.from([recB[0] | 4, 1, 1, 5, 1, 40, ...recB.slice(1)]);
    ok(repB(rb).some((x) => /section C track 2 uses PHYS: plays ANALOG/.test(x)) && repB(rb).some((x) => /section C drums use kit DEEP/.test(x)) &&
      repB(rbm).some((x) => /section C track 2 uses PHYS/.test(x)) && !repB(rb).some((x) => /older format/.test(x)),
      "a codec B section record (flags 0x11, steps as masks), with a motion chunk too: its tracks read for the report");
    ok(repB(rb.subarray(0, rb.length - 6)).some((x) => /older format/.test(x)) &&
      repB(Uint8Array.from([0x10, ...recB.slice(1)])).some((x) => /older format/.test(x)) &&
      repB(Uint8Array.from([0x31, ...recB.slice(1)])).some((x) => /older format/.test(x)),
      "... cut short, SEC_B without SEC_RAW, or a later firmware's flag (0x20): not read as tracks");
    const LF = await E.bkListAll(attachMock({}).rq);
    ok(E.bkReport({ objects: [{ tag: "PRJ1", kind: "st", data: prj }] }, LF).filter((x) => /track 2/.test(x)).length === 0,
      "... the same file on the full build: nothing to report for PHYS");
    /* the song chain past 16 parts (ed_backup.c BK_LOG "SNG1", kind 5): a log record, restored as one, never a sample slot */
    const LS = { ...LF, objs: [...LF.objs, { i: LF.objs.length, tag: "SNG1", kind: E.BK.KIND[5], inBuild: true, hasData: false, len: 0 }] };
    const song = new Uint8Array(4 + 2 * 40); song[0] = 40;
    const ps = E.bkPlan({ objects: [{ tag: "SNG1", kind: "log", data: song }] }, LS);
    ok(E.BK.KIND[5] === "log" && ps.length === 1 && ps[0].why === "", "restore: the song chain (SNG1, a log record) written back as one");
    r.teardown();
  }
  /* older firmware: no reply to BK_LIST */
  const x = attachMock({ backup: false });
  ok(await x.rq(E.req.bkList(), { timeout: 60, retries: 0, quiet: true }).then(() => "reply", () => "none") === "none",
    "backup: older firmware: no reply to BK_LIST (the editor shows no backup)");
  x.teardown();
  ok(!ev.unknown.length && !ev.timeouts, "backup: no unmatched replies, no timeouts");
  /* the UI and the installer */
  ok(/id="backup"/.test(html) && /id="bkprog"/.test(html) && /function bkRestore\(/.test(html) && /function backupDo\(/.test(html) &&
    /<section class="panel" id="p-backup" data-tab="backup"/.test(html), "editor: Backup section (its own backup tab, #backup), progress, restore");
  const inst = readFileSync(join(HERE, "installer", "installer.js"), "utf8");
  ok(/const answer = await ask\(pkg\.stock, layoutWarning\(pkg\)\)/.test(inst) && /warn\.line \? h\("p\.msg\.warn\.oi-layout"/.test(inst) && INST.TEXT.askTitle === "Back up first?" && /backup: "\.\.\/editor\/#backup"/.test(inst)
    && /opts\.onNavigate\("backup"\)/.test(inst), "installer: asks to back up first (with the layout warning when the layout changes), opens the editor's Backup (or the host's tab)");
  /* the installer's Wi-Fi after the install: the editor's bytes (EDITOR_PROTOCOL.md "Wi-Fi"), checked as ed_wifi.c checks them */
  ok(JSON.stringify(INST.wifiPack7([0x48, 0x81, 1, 2, 3, 4, 5, 0xFF])) === JSON.stringify([2, 0x48, 1, 1, 2, 3, 4, 5, 1, 0x7F])
    && JSON.stringify(INST.wifiJoinData([0x41, 0x42], "12345678")) === JSON.stringify([2, 8, 0, 0x41, 0x42, ...[..."12345678"].map((c) => c.charCodeAt(0))])
    && JSON.stringify(INST.wifiFrame(0)) === JSON.stringify([0xF0, 0x7D, 0x46, 0x4C, 112, 0, 0xF7]),
    "installer wifi: pack7 groups, the JOIN data (slen, plen, SSID packed, password), the STATE frame");
  ok(INST.wifiCheckInput("", "12345678").err === "wifiBadSsid" && INST.wifiCheckInput("x".repeat(33), "12345678").err === "wifiBadSsid"
    && INST.wifiCheckInput("net", "1234567").err === "wifiBadPass" && INST.wifiCheckInput("net", "caf\u00e9caf\u00e9").err === "wifiBadPass"
    && INST.wifiCheckInput("caf\u00e9", "12345678").ssid.length === 5 && !INST.wifiCheckInput("net", "x".repeat(63)).err,
    "installer wifi: name 1..32 bytes (UTF-8), password 8..63 printable ASCII");
  const wst = INST.wifiStateOf(INST.wifiReplyOf([0xF0, 0x7D, 0x46, 0x4C, 112, 0, 1, 8, 0, 1, 6, 23, 2, 32, 5, 12, 0, 0, 0xF7]));
  ok(wst && wst.mode === 1 && wst.st === 8 && INST.wifiIpText(wst.ip) === "192.168.1.23" && INST.wifiReplyOf([0xF0, 0x7D, 0x46, 0x4C, 111, 0, 0xF7]) === null,
    "installer wifi: STATE read (mode, st, the address), another command's reply ignored");
  /* the screen reader's words: the file the firmware's HELLO points at (fm1base/optimist/words.tsv through gen_words.py) is in
     site/words, which make_site.py publishes as /words/ (a words change needs its new file committed there) */
  {
    const wt = join(HERE, "..", "fm1base", "optimist", "words.tsv"), gw = join(HERE, "..", "fm1base", "tools", "gen_words.py");
    if (existsSync(wt) && existsSync(gw)) {
      const wd = mkdtempSync(join(tmpdir(), "optimist-words-"));
      execFileSync("python3", [gw, wt, join(wd, "w"), join(wd, "ann_words.h")], { stdio: "pipe" });
      const url = /ANN_WORDS_URL "([^"]+)"/.exec(readFileSync(join(wd, "ann_words.h"), "utf8"))[1], id = url.split("/").pop();
      ok(url.startsWith("https://w0ts.github.io/optimist/words/") && existsSync(join(HERE, "words", id))
        && readFileSync(join(HERE, "words", id), "utf8") === readFileSync(join(wd, "w", id), "utf8"),
        `screen reader: the firmware's words file (${id}) is in site/words, as the site publishes it`);
    }
  }
}

/* ------------------------------------- the UI pass: connect state, auto-connect, mixer, piano roll --- */
async function editorUiPass() {
  /* not connected: the page starts with the connect card only (no panel, no strip, no value), the card has the Connect
     button, its status line, a hint and the installer link; renderPanels switches html[data-conn] */
  const css = html.slice(html.indexOf("<style>"), html.indexOf("</style>"));
  const card = (/<section id="connectcard"[\s\S]*?<\/section>/.exec(html) || [""])[0];
  ok(/<html lang="en" data-conn="off">/.test(html) && /html\[data-conn=off\] \.panel/.test(css) && /html:not\(\[data-conn=off\]\) #connectcard/.test(css)
    && /id="connect"/.test(card) && /id="cstatus"/.test(card) && /data-t="connectHint"/.test(card) && /href="#install"/.test(card)
    && /dataset\.conn = bt \? "bt" : lite \? "lite" : ready \? "on" : "off"/.test(html) && !/<section[^>]*id="p-\w+"[^>]*>[^<]*\d/.test(card),
    "ui: not connected, only the connect card (Connect, status, hint, installer link)");
  {   /* a backup-only firmware (builder ED_LIVE off, ed_lite.c): INFO's tag 0x64; the page loads the backup alone */
    const enc = (s) => [...s].map((c) => c.charCodeAt(0)).concat(0);
    const li = E.parse[E.CMD.INFO]([...enc("FELUCCA 0.1"), 0, 0, 0, 0, 0, 64, 0, 0, 0, 7, 0x64, 1, 1]);
    const lite = readFileSync(new URL("../firmware/src/io/editor/ed_lite.c", import.meta.url), "utf8");
    ok(li.lite && li.nengines === 0 && li.proto === 7 && /ED_TAG_LITE 0x64u/.test(lite) && /ed_b3\(ED_TAG_LITE, 1, 1u \| ED_LITE_LIB\)/.test(lite)
      && /if \(d\.info\.lite\) return await loadLite\(d\)/.test(html) && /html\[data-conn=lite\] #tabs/.test(css),
      "ui: a backup-only FM-1 (INFO tag 0x64 == ed_lite.c): read as lite, loadLite, only Backup / Install / Build / Simulator shown");
  }
  {   /* the librarian (builder LIBRARIAN, ed_lite.c): INFO as the live header with tag 0x64 = 3 and the patterns' 0x55; the page
         reads the sections, the user bank, the kits and the patterns, shows the Library tab and the librarian, nothing live */
    const enc = (s) => [...s].map((c) => c.charCodeAt(0)).concat(0);
    const li = E.parse[E.CMD.INFO]([...enc("FELUCCA 0.1"), 2, 90, 0, 0, 0, 64, 50, 0, ...enc("ANALOG"), ...enc("FM6"), 4, 7, 0, 9, 0x55, 2, 16, 16, 0x64, 1, 3]);
    const lite = readFileSync(new URL("../firmware/src/io/editor/ed_lite.c", import.meta.url), "utf8");
    const reg = readFileSync(new URL("../tools/builder/registry.py", import.meta.url), "utf8");
    ok(li.lite && li.lib && li.nengines === 2 && li.pcount === 90 && li.engines[1] === "FM6" && li.ntrk === 4 && li.pat && li.pat.slots === 16
      && /ed_b3\(ED_TAG_LITE, 1, 1u \| ED_LITE_LIB\)/.test(lite) && /ED_LITE_LIB \(FELUCCA_LIBRARIAN \? 2u : 0u\)/.test(lite)
      && /case ED_PROJECT:/.test(lite) && /#include "ed_drums\.c"/.test(lite) && /#include "ed_pat\.c"/.test(lite)
      && /_add\("LIBRARIAN", "FELUCCA_LIBRARIAN"[^\n]*Y, 352, parent="EDITOR"/.test(reg)
      && /if \(d\.info\.lib\) await libLiteRead\(d\)/.test(html) && /html\[data-conn=lite\]:not\(\[data-lib\]\) #tabs > button\[data-tab=library\]/.test(css)
      && /:not\(\[data-tab=library\]\)/.test(css) && /<div id="libr"><\/div>/.test(html) && /function renderLibr\(\)/.test(html),
      "ui: the librarian (INFO tag 0x64 bit 1 == ed_lite.c, builder LIBRARIAN bit 352): read as lite + lib, the Library tab and the librarian shown");
    const lo = E.parse[E.CMD.INFO]([...enc("FELUCCA 0.1"), 0, 0, 0, 0, 0, 64, 0, 0, 0, 7, 0x64, 1, 1]);
    ok(lo.lite && !lo.lib, "ui: a backup-only FM-1 without the librarian: lite, no lib");
  }
  /* auto-connect: MIDI access asked without a click, the FM-1's ports found; refused / no Web MIDI / not plugged in */
  const m = E.makeMockDevice({});
  const a = await E.openMidi({ requestMIDIAccess: async (o) => (o && o.sysex ? m.access : null) });
  const ports = E.findPorts(a.access);
  const denied = await E.openMidi({ requestMIDIAccess: async () => { throw new Error("SecurityError"); } });
  const none = await E.openMidi({});
  const empty = E.findPorts({ inputs: new Map(), outputs: new Map() });
  const gone = E.findPorts({ inputs: new Map([["a", { name: "Optimist", state: "disconnected" }]]), outputs: new Map([["b", { name: "Optimist", state: "disconnected" }]]) });
  ok(a.st === "ok" && ports && /optimist|felucca/i.test(ports.input.name) && ports.output && denied.st === "denied" && none.st === "nomidi"
    && empty === null && gone === null, "ui: auto-connect with a mocked MIDI access (found; refused; no Web MIDI; not plugged in)");
  {   /* the FM-1 with its Bluetooth MIDI paired too: USB first; FM-1 (Bluetooth) the Bluetooth port; Bluetooth alone: that one */
    const P = (...names) => new Map(names.map((n, i) => [String(i), { name: n, state: "connected" }]));
    const both = { inputs: P("Optimist 112D Bluetooth", "Optimist"), outputs: P("Optimist 112D Bluetooth", "Optimist") };
    const btOnly = { inputs: P("Optimist 112D Bluetooth"), outputs: P("Optimist 112D Bluetooth") };
    ok(E.findPorts(both).input.name === "Optimist" && E.findPorts(both, true).output.name === "Optimist 112D Bluetooth"
      && E.findPorts(btOnly).input.name === "Optimist 112D Bluetooth" && E.findPorts({ inputs: P("Optimist"), outputs: P("Optimist") }, true) === null
      && /bt: devSrc !== "sim" && isBtPort\(input\)/.test(html) && /if \(d\.bt\) return loadBt\(d\);/.test(html) && /<option value="bt"/.test(html),
      "ui: Bluetooth: the USB port first, the Bluetooth one when asked or alone; a Bluetooth port opens the Mirror page alone (loadBt)");
  }
  {   /* several FM-1s (2026-11-03, the user: "how am I supposed to select if I have multiple FM-1?"): each by its name, the pair of one
         unit always, the picked one; Windows' names ("MIDIIN2 (FM1-1A2B)") pair by the FM1-XXXX inside */
    const P = (...names) => new Map(names.map((n, i) => [String(i), { name: n, state: "connected" }]));
    const two = { inputs: P("FM1-E040", "FM1-620C"), outputs: P("FM1-620C", "FM1-E040") };
    const win = { inputs: P("MIDIIN2 (FM1-1A2B)", "FM1-9F00"), outputs: P("MIDIOUT2 (FM1-1A2B)", "FM1-9F00") };
    const a = E.findPorts(two), b = E.findPorts(two, false, "FM1-E040"), w = E.findPorts(win, false, "FM1-1A2B");
    ok(JSON.stringify(E.fm1Units(two)) === '["FM1-620C","FM1-E040"]' && a.unit === "FM1-620C" && a.input.name === "FM1-620C" && a.output.name === "FM1-620C"
      && b.unit === "FM1-E040" && b.input.name === "FM1-E040" && b.output.name === "FM1-E040" && E.findPorts(two, false, "FM1-0000").unit === "FM1-620C"
      && w.input.name === "MIDIIN2 (FM1-1A2B)" && w.output.name === "MIDIOUT2 (FM1-1A2B)" && E.unitKey("MIDIIN2 (Optimist)") === "Optimist"
      && /id="devunit"/.test(html) && /lab\.hidden = units\.length < 2/.test(html),
      "ui: several FM-1s: listed by name, the picked one (else the first), its input and output together (Windows' names too); the list shown from two");
  }
  {   /* the FM-1 by its port name (ruling 2026-10-29): "FM1-XXXX" (four hex digits); "Optimist" / "Felucca" (a device on older firmware);
         other gear and a name that only starts like it are not an FM-1 */
    const P = (...names) => new Map(names.map((n, i) => [String(i), { name: n, state: "connected" }]));
    const pair = (...names) => ({ inputs: P(...names), outputs: P(...names) });
    ok(["FM1-1A2B", "fm1-1a2b", "MIDIIN2 (FM1-1A2B)", "FM1-1A2B MIDI 1", "Optimist", "Optimist (Felucca)", "Felucca"].every((n) => E.isFM1Name(n))
      && ["Launchkey Mini MK3", "IAC Driver Bus 1", "FM1-12", "FM1-ZZZZ", "FM-1 Synth", "", null, undefined].every((n) => !E.isFM1Name(n)),
      "ui: the FM-1 is found by FM1-XXXX, still by Optimist / Felucca, not by other gear");
    const f = E.findPorts(pair("Launchkey Mini MK3", "FM1-1A2B"));
    const g = E.findPorts(pair("Launchkey Mini MK3", "Optimist"));
    ok(f && f.input.name === "FM1-1A2B" && f.output.name === "FM1-1A2B" && g && g.input.name === "Optimist" && E.findPorts(pair("Launchkey Mini MK3")) === null
      && E.findPorts(pair("FM1-112D Bluetooth", "FM1-112D")).input.name === "FM1-112D"
      && E.findPorts(pair("FM1-112D Bluetooth", "FM1-112D"), true).output.name === "FM1-112D Bluetooth",
      "ui: findPorts: the new name, the old name, other gear alone is not found; the Bluetooth port FM1-XXXX Bluetooth after the USB one");
    const ev2 = (name, state, type) => ({ port: { name, state, type } });
    ok(E.wantsReconnect(ev2("FM1-1A2B", "connected", "output"), false, true) && E.wantsReconnect(ev2("Optimist", "connected", "output"), false, true)
      && !E.wantsReconnect(ev2("Launchkey Mini MK3", "connected", "output"), false, true), "ui: reconnects when FM1-XXXX or Optimist appears, not other gear");
  }
  const ev = (name, state, type) => ({ port: { name, state, type } });
  ok(E.wantsReconnect(ev("Optimist FM-1", "connected", "output"), false, true) && !E.wantsReconnect(ev("Optimist FM-1", "connected", "output"), true, true)
    && !E.wantsReconnect(ev("Optimist FM-1", "connected", "output"), false, false) && !E.wantsReconnect(ev("Other synth", "connected", "output"), false, true)
    && !E.wantsReconnect(ev("Optimist FM-1", "disconnected", "output"), false, true) && /if \(QS\.get\("connect"\) !== "0" && !APPS\.includes\(tab\)\) openPort\(\);/.test(html)
    && /access\.onstatechange = onPortState/.test(html), "ui: connects on load, and again when the FM-1 is plugged in (statechange)");
  /* BPM: the transport bar only (HIDE_FROM_SETTINGS hides it from Settings, the popups' controls and the master strip) */
  const tbar = (/<div class="tbar">[\s\S]*?<\/div>/.exec(html) || [""])[0];
  ok(/"NEW", "BPM"\]\)/.test(html) && !/"FILT", "BPM"\]/.test(html) && /id="bpm"/.test(tbar) && (html.match(/id="bpm"/g) || []).length === 1
    && /if \(!visible\(d\) \|\| \(s === 1 && HIDE_FROM_SETTINGS\.has\(d\.label\)\)\) return null;\n  const k = key\(s, id\), v =/.test(html),
    "ui: BPM only in the transport bar (not the master strip, Settings, popups)");
  /* a strip's title bar selects its track (no separate Select button); projects are global (no per-track Project button) */
  ok(/c\.head = el\("button", \{ type: "button", class: "shead", "data-select": i, onclick: \(\) => \{ mixLanes\.focus = false; selWant = null; selectTrack\(i\); updateLaneStrips\(\); \} \}/.test(html)
    && !/selb/.test(html) && /c\.head\.setAttribute\("aria-pressed", sel/.test(html), "ui: clicking a strip's title bar selects the track (the Select button gone)");
  ok(!/popBtn\("project"/.test(html) && !("project" in E.NAV) && !/dynProject/.test(html) && /data-tab="projects"/.test(html),
    "ui: no per-track Project button (projects: the Projects screen)");
  /* snapshots: a screen of their own, a tab with its icon in the transport bar, shown only when the firmware answers SN_LIST */
  const snTab = (/<button role="tab" data-tab="snapshots"[^>]*>/.exec(html) || [""])[0];
  const snPanel = (/<section class="panel" id="p-snapshots"[\s\S]*?<\/section>/.exec(html) || [""])[0];
  ok(/data-si="snapshot"/.test(snTab) && / hidden>/.test(snTab) && /id="snaps"/.test(snPanel) && /id="snprog"/.test(snPanel)
    && /b\.hidden = !hasSnaps\(\)/.test(html) && /const hasSnaps = \(\) => !!dev && !!dev\.sn;/.test(html) && E.SCREENS.includes("snapshots"),
    "ui: a Snapshots tab (icon) opens their screen; hidden without snapshots (no SN_LIST reply)");
  ok(/html\[data-conn=off\] #tabs > :not\(\[data-tab=install\]\)/.test(html) && /html\[data-conn=bt\] #tabs > button\[data-tab\]:not\(\[data-tab=mirror\]\)[^{]*\{ display: none !important; \}/.test(html)
    && !/data-na[^r]/.test(html),
    "ui: tabs only for what the connection offers (none before an FM-1 connects but Firmware, Simulator and Editor; Bluetooth: Mirror)");
  ok(["mixer", "library", "samples", "drumkit", "projects", "backup", "snapshots", "device", "mirror", "settings"].every((t) => new RegExp(`data-tab="${t}"[^>]*class="ionly"`).test(html))
    && /id="helpbtn"[^>]*data-si="help" class="ionly"/.test(html) && !/data-tab="(install|sim)"[^>]*ionly/.test(html)
    && /e\.title = txt;\s*e\.setAttribute\("aria-label", txt\);/.test(html) && /data-tab="samples" data-t="samples" data-si="sample"/.test(html) && /\n  sample: "M/.test(html),
    "ui: the tabs from Editor on are icons with their name as the tooltip (Firmware and Simulator keep their words); Samples a waveform icon");
  /* the MIDI clock pill: SYNC and the clock followed; green = an external clock, amber = USB / TRS chosen with none, neutral */
  const sy = (a, b) => JSON.stringify(E.syncState(a, b));
  ok(sy("AUTO", "TRS") === '{"text":"SYNC AUTO:TRS","st":"ok"}' && sy("AUTO", "INT") === '{"text":"SYNC AUTO:INT","st":""}'
    && sy("INT", "INT") === '{"text":"SYNC INT","st":""}' && sy("USB", "USB") === '{"text":"SYNC USB","st":"ok"}'
    && sy("TRS", "INT") === '{"text":"SYNC TRS","st":"warn"}' && E.syncState("", "INT") === null
    && /id="syncbtn"/.test(tbar) && /b\.title = tip;/.test(html), "ui: the SYNC pill in the transport bar (text, status colour, tooltip)");
  /* tooltips: every button of the page's HTML has its words or a TIPS entry; the page fills title + aria-label on every
     button, tab and field as it changes (the e2e scans every screen and popup) */
  const TIPS = vm.runInNewContext("(" + (/const TIPS = (\{[\s\S]*?\n\});/.exec(html) || [0, "{}"])[1] + ")");
  const body = html.slice(html.indexOf("<body>"), html.indexOf("<script>"));
  const bare = [...body.matchAll(/<button([^>]*)>([^<]*)<\/button>/g)].filter(([, attrs, txt]) => {
    const id = (/id="(\w+)"/.exec(attrs) || [])[1], tab = (/data-tab="(\w+)"/.exec(attrs) || [])[1];
    return !txt.trim() && !/data-t=|title=|aria-label=/.test(attrs) && !TIPS[id] && !TIPS["tab:" + tab];
  }).map(([, a]) => a.trim());
  ok(!bare.length && /new MutationObserver\(/.test(html) && /function tipAll\(/.test(html) && /if \(!e\.title\)/.test(html)
    && Object.keys(TIPS).length > 40, "ui: every button has a tooltip and aria-label (TIPS, its words; filled as the page changes)" + (bare.length ? " bare: " + bare : ""));
}

/* the piano roll's model against the firmware's step (core.h step_t) and the device (STEP_SET / STEP_GET round trip) */
async function editorPianoRoll() {
  const L = 16, empty = Array.from({ length: L }, (_, i) => E.rollRest(i));
  let r = E.rollAdd(empty, L, 2, 60);
  ok(r.ok && r.steps[2].time === 0 && r.steps[2].n === 1 && r.steps[2].notes[0] === 60 && r.steps[2].vel === E.ROLL.VEL && empty[2].n === 0,
    "roll: a click on an empty step puts a NOTE step (the steps before stay as they were: a new array)");
  for (const p of [64, 67, 71]) r = E.rollAdd(r.steps, L, 2, p);
  const full = E.rollAdd(r.steps, L, 2, 72);
  ok(r.steps[2].n === 4 && r.steps[2].notes.join() === "60,64,67,71" && !full.ok && full.why === "poly", "roll: POLY up to 4 notes a step, a fifth refused");
  r = E.rollSetLength(r.steps, L, 2, 4);
  ok([3, 4, 5].every((i) => r.steps[i].time === 1 && r.steps[i].n === 0) && r.steps[6].time === 2 && E.rollNotes(r.steps, L).every((n) => n.len === 4),
    "roll: drag the length: TIE steps after the note (all its step's notes)");
  r = E.rollAdd(r.steps, L, 8, 48);
  const capped = E.rollSetLength(r.steps, L, 2, 12);
  ok(E.rollLen(capped.steps, L, 2) === 6 && capped.steps[8].notes[0] === 48, "roll: a length stops before the next note");
  r = E.rollSetNote(r.steps, 2, 1, { lvl: 1, rat: 2 });
  r = E.rollSetNote(r.steps, 2, 3, { lvl: 3, rat: 3 });
  r = E.rollSetStep(r.steps, 2, { vel: 90, acc: true, slide: true });
  const st2 = r.steps[2];
  ok(st2.lvl === ((1 << 2) | (3 << 6)) && st2.rat === ((2 << 2) | (3 << 6)) && st2.vel === 90 && st2.flags === 3,
    "roll: a note's level and ratchet in its 2 bits (lvl / rat), the step's velocity, accent, slide");
  const rm = E.rollToggle(r.steps, L, 4, 64);                 /* a click inside the note's length takes it away */
  ok(rm.ok && rm.removed && rm.steps[2].n === 3 && rm.steps[2].notes.slice(0, 3).join() === "60,67,71" && rm.steps[2].lvl === (3 << 4)
    && rm.steps[2].rat === (3 << 4) && rm.steps[3].time === 1, "roll: a click on a note takes it away (the others keep their level / ratchet)");
  const split = E.rollAdd(r.steps, L, 4, 50);
  ok(split.ok && E.rollLen(split.steps, L, 2) === 2 && split.steps[4].time === 0 && split.steps[4].notes[0] === 50 && split.steps[5].time === 2,
    "roll: a note inside another's length: that one ends before it");
  let one = E.rollSetLength(E.rollAdd(empty, L, 0, 36).steps, L, 0, 3);
  one = E.rollToggle(one.steps, L, 1, 36);
  ok(one.removed && [0, 1, 2].every((i) => one.steps[i].time === 2 && one.steps[i].n === 0), "roll: the last note of a step: the step and its ties become rests");
  ok(E.rollChanged(empty, E.rollAdd(empty, L, 5, 40).steps, L).join() === "5" && E.rollGrid("1/16").bar === 16 && E.rollGrid("8T").spb === 3
    && E.rollGrid("1/8").bar === 8, "roll: the steps an edit changed; the bar / beat grid of DIV");
ok(E.DRUM_PAGE === 16 && E.drumPages(1) === 1 && E.drumPages(16) === 1 && E.drumPages(17) === 2 && E.drumPages(64) === 4
,
  "drum grid: pages of 16 steps cover the pattern");
{
  const r = E.drumPageRange(1, 20), r0 = E.drumPageRange(0, 64), r3 = E.drumPageRange(9, 64);
  ok(r.from === 16 && r.to === 20 && r0.from === 0 && r0.to === 16 && r3.from === 48 && r3.to === 64,
    "drum grid: a page shows its 16 steps, the last one only up to LEN (a page beyond it: the last)");
}
  /* the round trip: every changed step written with STEP_SET, read back with STEP_GET, equal field by field */
  const { rq, teardown } = attachMock({});
  await infoOf(rq);
  for (let i = 0; i < L; i++) await rq(E.req.stepSet(i, E.rollRest(i)));
  let want = E.rollSetLength(r.steps, L, 2, 3).steps;
  for (const i of E.rollChanged(empty, want, L)) await rq(E.req.stepSet(i, want[i]));
  const back = [];
  for (let i = 0; i < L; i++) back.push(E.parse[E.CMD.STEP_GET](await rq(E.req.stepGet(i))));
  const same = (a, b) => a.n === b.n && a.time === b.time && a.notes.slice(0, a.n).join() === b.notes.slice(0, b.n).join()
    && (!a.n || (a.flags === b.flags && a.vel === b.vel && a.lvl === b.lvl && a.rat === b.rat));
  back.forEach((b, i) => { if (!same(want[i], b)) console.log("roll mismatch", i, JSON.stringify(want[i]), JSON.stringify(b)); });
  ok(back.every((b, i) => same(want[i], b)) && E.rollNotes(back, L).length === 5 && E.rollNotes(back, L)[0].len === 3 && back[8].notes[0] === 48,
    "roll: add / length / level / ratchet / velocity round trip through STEP_SET / STEP_GET (the mock as the firmware)");
  teardown();
}

/* --------------------------------- the CZ collection and Casio CZ .syx (Casio CZ-1 MIDI Specification) ------------ */
function czTone(seed, name) {                       /* a CZ-1 tone in range (czSyx.valid), its name */
  let x = 99 + seed * 7919;
  const b = Array.from({ length: 128 }, () => ((x = (x * 1103515245 + 12345) >>> 0) >>> 16) & 255);
  b[0] = seed % 3; b[1] = seed & 1; b[2] = (seed * 4) & 0xFC; b[3] = seed % 48;
  for (const o of [0, 57]) { b[16 + o] = (seed % 15) << 4 | 5; b[18 + o] = 3; for (const j of [20, 37, 54]) b[j + o] &= 0xF7; }
  return E.czSyx.named(b, name);
}
async function editorCZ() {
  const S = E.czSyx, t1 = czTone(1, "BRASS 1"), t2 = czTone(2, "SOFT PAD"), t3 = czTone(3, "");
  const m1 = S.message(t1);
  ok(m1.length === 296 && m1[5] === 0x21 && m1[6] === 0x60 && S.valid(t1) && eq(S.parse(Uint8Array.from(m1))[0], t1) && S.name(t1) === "BRASS 1",
    "CZ .syx: one CZ-1 tone out (F0 44 00 00 70 21 60, 296 bytes) and back the same 144 bytes");
  const bk = S.bank([t1, null, t2, t3]), back = S.parse(Uint8Array.from(bk));
  ok(bk.length === 3 * 296 && back.length === 3 && eq(back[0], t1) && eq(back[1], t2) && eq(back[2], t3) && bk[296 + 6] === 0x22,
    "CZ .syx: a bank (empty slots skipped, pp 20 + slot) and back, tone by tone");
  const c101 = [0xF0, 0x44, 0, 0, 0x73, 0x20, 0x60, ...t1.slice(0, 128).flatMap((v) => [v & 15, v >> 4]), 0xF7];
  const r101 = S.parse(Uint8Array.from(c101))[0];
  ok(c101.length === 264 && r101 && S.valid(r101) && eq(r101.slice(0, 16), t1.slice(0, 16)) && (r101[16] >> 4) === 0 && r101[19] === E.CZ.KW1[3]
    && (r101[20] >> 4) === 15 && (r101[57 + 54] >> 4) === 15 && S.name(r101) === "",
    "CZ .syx: a CZ-101 tone (cmd 20, 128 bytes, channel 4) gets the CZ-1's level / key follow / velocity bytes");
  const c30 = [0xF0, 0x44, 0, 0, 0x70, 0x30, ...t2.flatMap((v) => [v & 15, v >> 4]), 0xF7];
  const bad = S.message(t1.map((v, i) => (i === 3 ? 60 : v)));   /* (detune note 60: out of range) */
  const junk = [1, 2, 0xF0, 0x43, 0, 9, 0xF7, ...S.message(t2).slice(0, 100), 0xF0, ...bad, ...c30];
  const rj = S.parse(Uint8Array.from(junk));
  ok(rj.length === 1 && eq(rj[0], t2) && !S.parse(Uint8Array.from(bad)).length && !S.valid(t1.slice(0, 143)),
    "CZ .syx: cmd 30 read; other SysEx, a cut message and an out-of-range tone skipped");

  /* against the mock (ed_cz.c's command 66) */
  const { m, rq, ev, teardown } = attachMock({});
  const C = E.CMD;
  let cz = await E.czRead(rq);
  ok(cz.length === 26 && cz.every((x) => x === null), "CZ 66: the device's 26 slots read, all empty");
  let r = E.parse[C.CZ_BANK](await rq(E.req.czPut(4, t1)));
  cz = await E.czRead(rq);
  ok(!r.rc && r.slot === 4 && eq(cz[4], t1) && cz.filter(Boolean).length === 1, "CZ 66: PUT slot 5, read back the same tone (nibbles low first)");
  m.state.playing = true;
  r = E.parse[C.CZ_BANK](await rq(E.req.czPut(4, null)));
  m.state.playing = false;
  ok(r.rc === 3 && m.state.cz[4], "CZ 66: the transport plays: rc 3, kept");
  r = E.parse[C.CZ_BANK](await rq(E.req.czPut(4, null)));
  ok(!r.rc && !(await E.czRead(rq))[4], "CZ 66: erase");
  r = E.parse[C.CZ_BANK](await rq(E.req.czGet(26)));
  ok(r.rc === 1 && !r.raw, "CZ 66: slot 27 (none): rc 1");
  teardown();
  const old = attachMock({ cz: false });
  const err = await E.czRead(old.rq).then(() => null, (e) => e.message);
  ok(err && old.ev.timeouts >= 1, "CZ 66: a build without the collection does not answer (the panel stays hidden)");
  old.teardown();
  ok(/id="czbox" hidden/.test(html) && /accept="\.syx"/.test(html) && ev.timeouts === 0, "CZ: the panel next to the FM6 voices, .syx import");
}

/* protocol v12: a synth step's carry flag (hi bit 2) and each note's own end (4 bytes after rat; WATCH bit 4: in the STEPS
   push too); the piano roll draws each note as long as it sounds (noteSpan: TIEs, carry steps, its own end) */
function editorNoteEnds() {
  const C = E.CMD;
  const st = E.parse[C.STEP_GET]([6, 2, 64, 60, 0, 0, 0, 0, 100, 0, 4, 0, 0, 52, 0, 0]);
  ok(st.flags === 0x80 && js(st.ends) === js([0, 52, 0, 0]), "v12: a step's carry flag (hi bit 2) and its notes' own ends");
  const old = E.parse[C.STEP_GET]([6, 1, 60, 0, 0, 0, 0, 0, 100, 0, 0, 0]);
  ok(old.ends === undefined && old.flags === 0, "v12: an older firmware's step: no own ends, no carry");
  const w = E.req.stepSet(6, { n: 2, notes: [64, 60, 0, 0], time: 0, flags: 0x80, vel: 100, lvl: 0, rat: 0, ends: [0, 52, 0, 0] })[1];
  ok(w.length === 16 && w[7] === 0 && w[10] === 4 && js(w.slice(12)) === js([0, 52, 0, 0]),
    "v12: STEP_SET sends the carry flag (hi bit 2) and the own ends after rat");
  ok(E.req.stepSet(1, { n: 0, notes: [], time: 2, flags: 0, vel: 0 })[1].length === 9, "v12: a plain step: as before (9 bytes)");
  const b11 = [1, 60, 0, 0, 0, 0, 0, 100, 0, 0, 0], b15 = [2, 64, 60, 0, 0, 0, 0x80 & 0x7F, 100, 0, 4, 0, 0, 52, 0, 0];
  const p11 = E.parse[C.STEPS]([0, 4, 1, ...b11], { ntrk: 4 }), p15 = E.parse[C.STEPS]([0, 5, 2, ...b11, 0, 0, 0, 0, ...b15], { ntrk: 4 }, true);
  ok(p11.steps.length === 1 && p11.steps[0].ends === undefined && p15.steps.length === 2 && p15.steps[1].index === 6 &&
     js(p15.steps[1].ends) === js([0, 52, 0, 0]) && p15.steps[1].flags === 0x80, "v12: STEPS: 11 bytes a synth step, 15 with WATCH ENDS");
  ok(E.WATCH.ENDS === 16 && js(E.req.watch(31)) === js([22, [31]]) && E.watchCaps(31).ends && !E.watchCaps(15).ends,
    "v12: WATCH bit 4 asks for the own ends in the STEPS push");
  /* A 60 at 2 over B 64 at 4 (the recording of seq.c rec_own_end): 4 a carry step {64 60}, 6 {64 60} with A's own end
     52 / 128, 7 {64} a carry step, 8 a TIE */
  const R = (i) => ({ index: i, n: 0, notes: [0, 0, 0, 0], time: 2, flags: 0, vel: 0, lvl: 0, rat: 0 });
  const N = (i, notes, carry, ends) => ({ index: i, n: notes.length, notes: [...notes, 0, 0, 0, 0].slice(0, 4), time: 0,
    flags: carry ? 0x80 : 0, vel: 100, lvl: 0, rat: 0, ...(ends ? { ends } : {}) });
  const T = (i) => ({ index: i, n: 0, notes: [0, 0, 0, 0], time: 1, flags: 0, vel: 0, lvl: 0, rat: 0 });
  const steps = Array.from({ length: 16 }, (_, i) => R(i));
  steps[2] = N(2, [60]); steps[3] = T(3); steps[4] = N(4, [64, 60], true); steps[5] = T(5);
  steps[6] = N(6, [64, 60], true, [0, 52, 0, 0]); steps[7] = N(7, [64], true); steps[8] = T(8);
  const ns = E.rollNotes(steps, 16), a = ns.find((n) => n.pitch === 60), b = ns.find((n) => n.pitch === 64);
  ok(ns.length === 2 && a.step === 2 && Math.abs(a.span - (4 + 52 / 128)) < 1e-9 && b.step === 4 && b.span === 5,
    "piano roll: A 2 .. 6 + 52/128 (its own end), B 4 .. 8 through the carry steps; carried notes not drawn twice");
  ok(E.noteSpan(steps, 16, 2, 60).last === 6 && E.noteSpan(steps, 16, 4, 64).last === 8, "noteSpan: the step each ends in");
}
/* ============ the editor's screens (tabs) and its English strings ============ */
function editorTabs() {   /* the screens, the popups and the strings */
  const all = (re) => Array.from(html.matchAll(re));
  const tabs = all(/<button role="tab" data-tab="(\w+)"/g).map(([, name]) => name);
  const panels = all(/<section class="panel" id="p-(\w+)" data-tab="(\w+)"/g).map(([, id, tab]) => [id, tab]);
  const TABS = JSON.parse((/const SCREENS = (\[[^\]]*\]);/.exec(html) || [])[1] || "[]");
  ok(tabs.length === 13 && js(tabs.slice(0, 2)) === js(["install", "sim"]) && js(tabs.slice(2)) === js(TABS) && js(panels.map((x) => x[1])) === js(TABS) && panels.every(([a, b]) => a === b) && TABS[0] === "mixer"
    && /id="p-build" data-tab="build"/.test(html),
    `editor: ${tabs.length} screens, one panel each, the mixer first, Build inside Firmware (no tab of its own) (${tabs.join(" ")})`);
  {   /* the full backup is its own screen, after Projects: not inside the Projects panel; lite firmware shows it, the not-connected state hides it */
    const sec = (id) => (new RegExp(`<section class="panel" id="p-${id}"[\\s\\S]*?</section>`).exec(html) || [""])[0];
    const css = html.slice(0, html.indexOf("</style>"));
    ok(tabs.indexOf("backup") === tabs.indexOf("projects") + 1 && TABS.includes("backup") && /<div id="backup"><\/div>/.test(sec("backup")) && /id="bkprog"/.test(sec("backup"))
      && !/id="backup"|id="bkprog"/.test(sec("projects")) && /id="slots"/.test(sec("projects")) && /id="libr"/.test(sec("projects"))
      && /:not\(\[data-tab=backup\]\)/.test(css) && /\[data-lib\]\) #tabs > button\[data-tab=projects\]/.test(css)
      && /tab = d\.info\.lib \? "projects" : "backup"/.test(html) && /backup: "backup" \}\[where\]/.test(html),
      "editor: Backup is its own tab after Projects (not in the Projects panel); a backup-only FM-1 lands on it; Projects only with the librarian");
  }
  const pops = [...html.matchAll(/<section class="panel pp" id="p-(\w+)" data-pop="(\w+)"/g)].map((x) => x[2]);
  ok(js(pops) === js(["sound", "sequence", "lane", "kitstore", "dyn"]) && html.includes('<dialog id="pop"') && html.includes('id="popx"'),
    "editor: the popup panels (Sound, Sequence, a drum sound, the kit store, built ones) and the one dialog with its close button");
  const remembers = [/localStorage\.setItem\(TAB_KEY/, /try \{ localStorage/, /history\.replaceState\([^)]*"#" \+ name\)/, /addEventListener\("hashchange"/];
  ok(remembers.every((re) => re.test(html)), "editor: the last tab kept in localStorage (inside try/catch) and in the URL hash");
  /* every string key used has its English text; English only (no language switch, no Japanese) */
  const textFrom = html.indexOf("const TEXT = {");
  const tb = html.slice(textFrom, html.indexOf("\n};", textFrom) + 2);
  const TEXT = vm.runInNewContext(`(${tb.slice("const TEXT =".length)})`);
  const used = new Set(all(/data-t="(\w+)"|\bt\("(\w+)"\)|setStatusKey\("(\w+)"|hint = "(\w+)"/g).map((mt) => mt.slice(1).find(Boolean)));
  /* keys the page builds at run time, so the scan above cannot see them */
  "needDevice smpNone bankConnect bankNone selectedTrack selectTrack drumHelp notesHelp live polling".split(" ").forEach((k) => used.add(k));
  const miss = [...used].filter((k) => typeof TEXT[k] !== "string");
  ok(!miss.length && !("ja" in TEXT) && !("en" in TEXT), `editor: every string has its English text (${used.size} used${miss.length ? ", missing " + miss : ""})`);
  ok(TEXT.sl24 === "SLOOP (kept)" && TEXT.keptSlot.includes("(SLOOP)") && !/2\.4/.test(TEXT.sl24 + TEXT.keptSlot),
    "editor: a kept SLOOP 2.4 / 2.5 / 2.6 project slot says SLOOP");
  const jp = /[\u3040-\u30ff\u4e00-\u9fff]/, inst0 = readFileSync(join(HERE, "installer", "installer.js"), "utf8") + readFileSync(join(HERE, "installer", "index.html"), "utf8");
  ok(!jp.test(html) && !jp.test(inst0) && !/id="lang"/.test(html) && !/id="lang"/.test(inst0) && /<html lang="en"[ >]/.test(html),
    "editor + installer: English only (no Japanese text, no language switch)");
  /* the page's script must compile, as a browser would parse it */
  const script = html.slice(html.indexOf("<script>") + "<script>".length, html.lastIndexOf("</script>"));
  const err = (() => {
    try { new vm.Script(script); return ""; } catch (e) { return e.message; }
  })();
  ok(err === "", `editor: the page script compiles${err ? ` (${err})` : ""}`);
  const hid = html.indexOf("[hidden]"), newStyles = html.slice(hid - 6000, hid).replace(/:root[^}]*\}/g, "");
  ok(!/#[0-9a-f]{3,6}\b/i.test(newStyles),
    "editor: the newer styles use no colour but the black / white tokens");
}

/* ------------------------------- the master strip: one icon + knob per FX, Settings without mixer parameters --- */
async function masterStrip() {
  const m = E.makeMockDevice({});
  const [inp] = m.access.inputs.values(), [out] = m.access.outputs.values();
  const link = new E.FrameLink((bytes) => out.send(bytes), { timeout: 300 });
  inp.onmidimessage = (ev) => link.receive(ev.data);
  const info = E.parse[E.CMD.INFO](await link.request(E.req.info()));
  const G = [];
  for (let i = 0; i < info.gcount; i++) G.push(E.parse[E.CMD.DESC](await link.request(E.req.desc(1, i))).label);
  const fxs = E.MASTER_FX, strip = html.slice(html.indexOf("function buildMaster()"), html.indexOf("function updateMaster()"));
  const help = JSON.parse(/const PARAM_HELP = (\{.*\});/.exec(html)[1]);   /* (the editor's copy of tools/param_help.json: checked equal elsewhere) */
  const pc = readFileSync(join(HERE, "../firmware/src/core/params.c"), "utf8");
  /* the strip: no Settings button (the transport bar and the comma key keep it); one icon + knob per FX, one popup each */
  ok(!/settings/i.test(strip) && !/showTab/.test(strip) && !/iconBtn\("master"/.test(strip) && /showTab\("settings"\)/.test(html)
    && /iconBtn\(f\.icon, withKey\(/.test(strip) && (strip.match(/iconBtn\(/g) || []).length === 1 && fxs.length === 4
    && fxs.every((f) => E.NAV[f.id] && E.NAV[f.id].strip === "master" && E.NAV[f.id].opener === `[data-pop=${f.id}]`) && /"data-pop": f\.id/.test(strip),
    "master strip: no Settings button, no single Master FX button; one icon button + return knob per FX (Delay, Reverb, Chorus, Comp)");
  /* the popups: each FX's own parameters; the labels are the device's globals (params.c), in the ids the fallback names */
  const popOk = fxs.every((f) => f.labels.every((l, n) => G[f.dflt[n]] === l) && f.labels.includes(f.ret) && f.dflt.every((i) => G[i])
    && f.labels.every((l) => (f.pages || [f.page]).some((pg) => help.page[pg] && help.page[pg][l])));
  ok(popOk && js(fxs.map((f) => f.labels.join("/"))) === js(["TIME/FDBK/FREQ/MIX", "SIZE/DAMP", "CRT/CDP", "THRS/RATIO/ATK/REL/GAIN/CEIL"])
    && /\{"COMP", FAM_GLO, SC_GLOBAL, GR_NONE, \{G_CTHR, G_CRAT, G_CATK, G_CREL\}\}/.test(pc)
    && /\{"LIMIT", FAM_GLO, SC_GLOBAL, GR_NONE, \{G_CGAIN, G_CCEIL, 0xFF, G_CGR\}\}/.test(pc)
    && /\{"DLY", FAM_FX, SC_GLOBAL, GR_NONE, \{G_DTIME, G_DFDBK, G_DCOLOR, G_DMIX\}\}/.test(pc)
    && /\{"REV\/CHO", FAM_FX, SC_GLOBAL, GR_NONE, \{G_RSIZE, G_RDAMP, G_CRATE, G_CDEPTH\}\}/.test(pc),
    "master strip: Delay TIME FDBK FREQ MIX, Reverb SIZE DAMP, Chorus CRT CDP, Comp THRS RATIO ATK REL GAIN CEIL (== params.c), each with its shared help line");
  /* the strip shows every parameter inline up to FX_INLINE_MAX, else the FX's main knobs (data-driven from the labels list) */
  const inl = (labels, main) => E.fxInline({ labels, main }).join("/");
  ok(E.FX_INLINE_MAX === 4 && fxs.filter((f) => f.labels.length <= 4).every((f) => js(E.fxInline(f)) === js(f.labels))
    && fxs.filter((f) => f.labels.length > 4).every((f) => E.fxInline(f).length === 3 && E.fxInline(f).every((l) => f.labels.includes(l)))
    && inl(["A", "B", "C", "D"]) === "A/B/C/D" && inl(["A", "B", "C", "D", "E"]) === "A/B/C" && inl(["A", "B", "C", "D", "E", "F"], ["A", "B", "F"]) === "A/B/F"
    && /fxInline\(f\)\.map/.test(strip) && /class: "fxk"/.test(strip),
    "master strip: an FX with up to 4 parameters shows them all inline; more: its 3 main knobs (the popup has all)");
  /* the Comp: its knob THRS (0 reads OFF, as the device), its popup the six values in the firmware's order and names */
  const cmp = fxs.find((f) => f.id === "fxcomp"), thr = { label: "THRS", fmt: E.F.INT, min: -30, max: 0, def: 0, unit: "dB" };
  const rat = /N_CRAT\[\] = \{([^}]*)\}/.exec(pc), cei = /N_CCEIL\[\] = \{([^}]*)\}/.exec(pc);
  ok(cmp && cmp.ret === "THRS" && cmp.icon === "comp" && js(E.fxInline(cmp)) === js(["THRS", "RATIO", "GAIN"]) && E.KEYS.some((k) => k.id === "fxcomp" && k.key === "o")
    && js(E.formatValue(thr, 0)) === js(["OFF", ""]) && js(E.formatValue(thr, -12)) === js(["-12", "dB"])
    && rat && G.indexOf("RATIO") === 33 && cei && G.indexOf("CEIL") === 37 && G.indexOf("THRS") === 32,
    "master strip: Comp: THRS RATIO GAIN inline (its main knobs; THRS 0 = OFF), key O, its six globals G_CTHR..G_CCEIL at 32..37 (after the 32 a project stores)");
  /* the strip's knob beside each icon: the delay's MIX (fx.c dmix), the reverb's SIZE, the chorus' CDP. The firmware's FX
     returns (2026-10-12: CRET DRET RRET, G_CRET.., the device's mixer MASTER row) are not on the strip yet: DLY RET scales
     dmix, CHO / REV RET their wet (fx.c) */
  const fxc = readFileSync(join(HERE, "../firmware/src/fx/fx.c"), "utf8");
  ok(js(fxs.map((f) => f.ret)) === js(["MIX", "SIZE", "CDP", "THRS"]) && /dmix = .*song\.g\[G_DMIX\] \* 258.*RET_LVB?\(1\)/.test(fxc) && /dly_blk\(dly_buf, .*in, y, n, dl, &f, fb, dmix/.test(fxc)
    && /song\.g\[G_RRET\]/.test(fxc) && /song\.g\[G_CRET\]/.test(fxc) && /MASTER_BUS = \["DUST", "DUCK", "FILT"\]/.test(html),
    "master strip: Delay MIX, Reverb SIZE, Chorus CDP beside the icons; the firmware's FX returns (DLY RET in dmix, CHO / REV RET) not on the strip yet");
  /* Settings: only true settings; every parameter that left it is in the mixer */
  const l0 = html.indexOf("const A2_PAGES"), l1 = html.indexOf("\n];", html.indexOf("const LAYOUT = ")) + 3;
  const LAYOUT = vm.runInNewContext(html.slice(l0, l1) + "; LAYOUT");
  const fxPages = LAYOUT(info.pe0, false).find((g) => g.t === "FX").pages;          /* (older firmware: the editor's own layout) */
  ok(js(fxPages.map((p) => p[0])) === js(["FX", "SLICER", "BYPASS"]) && fxPages.every((p) => p[1] === 0),
    "sound: the track's FX group (older firmware's layout): its own FX, SLICER, BYPASS; the global DLY / REV/CHO pages are only the master strip's popups");
  const lay = LAYOUT(info.pe0, false).filter((g) => g.tab === "setgroups");
  const inSet = new Set(lay.flatMap((g) => g.pages.flatMap((p) => p[2])).map((i) => G[i]));
  const mixer = new Set([...E.MASTER_BUS, ...fxs.flatMap((f) => f.labels), "LVL", "REV", "BPM"]);   /* (LVL: the drum strip; REV: the retired G_DRREV, never shown; BPM: the transport bar) */
  const OLD = [0, 1, 2, 3, 13, 24, 25, 26, 27, 28, 29, 30];          /* the old setgroups: GLOBAL, MIDI CLOCK, DRUMS, MASTER */
  const gone = OLD.map((i) => G[i]).filter((l) => !inSet.has(l));
  ok(js(gone) === js(["LVL", "REV", "DUST", "DUCK", "FILT"]) && gone.every((l) => mixer.has(l))
    && ["SWING", "CLICK", "TUNE", "SYNC", "CH", "ROLL"].every((l) => inSet.has(l)) && !E.MASTER_BUS.concat(fxs.flatMap((f) => f.labels)).some((l) => inSet.has(l)),
    "settings: no FX / mixer parameter (" + gone.join(" ") + " moved to the mixer); nothing is unreachable (the mixer shows every one)");
  ok(!/setDrumRev|gDrRev|drrev/.test(html) && /gDrLvl\(\)/.test(html) && /\["LVL", "REV"\]\.includes\(l\)/.test(html),
    "settings: the drums' LVL on the drum strip; the retired REV (G_DRREV) nowhere: the sounds' sends are on the strip");
  /* no theme picker anywhere: the page follows the system */
  ok(!/id="theme"|id="appearance"|id="appearbox"|data-t="theme"|applyTheme|THEMES/.test(html) && /matchMedia\("\(prefers-color-scheme: light\)"\)\.addEventListener\("change"/.test(html)
    && !["installer.js", "installer.css", "index.html"].some((f) => /data-theme|prefers-color-scheme/.test(readFileSync(join(HERE, "installer", f), "utf8"))),
    "theme: no selector or toggle anywhere (the editor follows prefers-color-scheme, live)");
  /* the editor look: JetBrains Mono inlined (its licence shipped with the editor), the side bar, the tracks on top, the steps as tiles */
  const lic = existsSync(join(HERE, "JETBRAINSMONO-LICENSE.txt")) ? readFileSync(join(HERE, "JETBRAINSMONO-LICENSE.txt"), "utf8") : "";
  ok(!/@font-face \{ font-family: "(JetBrains Mono|SLOOP Terminus)"/.test(html) && /--font: system-ui/.test(html),
    "look: the editor's text is the system's own sans-serif (no font data inlined)");
  ok(/<div class="menubar" id="side"/.test(html) && !/<aside/.test(html) && !/id="toptracks"/.test(html) && (html.match(/class="navh"/g) || []).length === 2 && !/data-t="nav(Play|Lib|Sys)"/.test(html) && !["navTrack", "navFx"].some((k) => html.includes(`data-t="${k}"`))
    && [...html.matchAll(/data-go="(\w+)"/g)].every((m) => E.NAV[m[1]]) && /function drawTiles\(/.test(html) && /--t1: #da92cc; --t2: var\(--t1\); --t3: var\(--t1\); --t4: var\(--t1\);/.test(html) && !/data-sel="\d"\] \{ --trk/.test(html),
    "look: a menu bar on top with the pages that are not in the mixer (library, projects, ..., settings, help; no editor buttons, no tab row: the strips' heads select), the step tiles, one colour (the accent) for every track");
  /* the Samples page in three steps (SLOOP 2.4's): the slot, the sound (files with the key map, or CHOP), send + play on a track */
  ok(/function smpUseOn\(/.test(html) && /function drawKeymap\(/.test(html) && /function smpSendPage\(/.test(html) && /id="smpslots"/.test(html) && !/cutSend\(k\)\ \}, `USR/.test(html)
    && /\["files", "smpModeFiles"\], \["chop", "smpModeChop"\]/.test(html) && /isod89\/sloop-fm1 v2\.4 \(8d3823f\)/.test(html),
    "samples page: three steps (slot, sound: files or CHOP, send and play on a track), credited");
  /* the Drum kit page (SLOOP 2.4's, onto our lanes): a screen, shown with drum lanes and sample slots; pads sorted by name, sent into a USR slot and the lanes */
  ok(E.SCREENS.includes("drumkit") && /const hasKitPage = \(\) => !!dev && !!dev\.dl && !!dev\.smp;/.test(html) && /function kpSend\(/.test(html) && /function kpPlace\(/.test(html)
    && /ofs\[0\] = pads\[l\]\.tune; ofs\[7\] = pads\[l\]\.gain;/.test(html) && /isod89\/sloop-fm1 v2\.4 \(8d3823f\)/.test(html),
    "kit page: a Drum kit screen (with drum lanes and sample slots), pads sent into a USR slot, pitch / gain as the lane's TUNE / LEVEL, credited");
}

/* ------------------------------------------- the Reverb popup's TYPE (INFO tag 0x52, rev_type.c) --- */
async function reverbType() {
  const run = async (rev) => {
    const o = attachMock({ rev });
    const info = E.parse[E.CMD.INFO](await o.rq(E.req.info()));
    const rt = await E.readReverbType(o.rq, info);
    let after = null;
    if (rt) {                                          /* a change: SET, the device's value back */
      const v = E.parse[E.CMD.SET](await o.rq(E.req.set(rt.scope, rt.id, rt.names.length - 1))).value;
      after = { v, get: E.parse[E.CMD.GET](await o.rq(E.req.get(rt.scope, rt.id))).value };
    }
    o.teardown();
    return { info, types: E.revTypes(info), rt, after };
  };
  const all = await run(15), two = await run(3), one = await run(1), plate = await run(4), old = await run(null);
  ok(all.info.reverb && all.info.reverb.mask === 15 && all.info.reverb.scope === 9 && all.info.reverb.id === 0 &&
    js(all.types.built) === js(["ROOM", "SPRING", "PLATE", "FDN8"]) && js(all.rt.names) === js(["ROOM", "PLATE", "FDN8", "SPRING"]) &&
    all.rt.value === 0 && all.after.v === 3 && all.after.get === 3,
    "reverb TYPE: four built: INFO tag 52 (mask, scope 9, id 0), the selector lists them as the device does, SET / GET");
  ok(js(two.rt && two.rt.names) === js(["ROOM", "SPRING"]) && two.after.v === 1,
    "reverb TYPE: ROOM + SPRING: two choices (the device's SPRNG shown as SPRING)");
  ok(one.info.reverb && one.info.reverb.scope === 127 && one.types === null && one.rt === null &&
    plate.types === null && plate.rt === null && old.info.reverb === null && old.rt === null,
    "reverb TYPE: one algorithm built (ROOM, or PLATE alone) or an older firmware: no selector");
  /* the popup: dynFx(fxreverb) adds revTypeCtl, which is there only with dev.rtype (readReverbType at connect) */
  const dyn = html.slice(html.indexOf("function dynFx("), html.indexOf("/* no transport: PLAY / STOP, REC"));
  ok(/const type = id === "fxreverb" \? revTypeCtl\(\) : null/.test(dyn) && /const r = dev && dev\.rtype;\s+if \(!r\) return null;/.test(dyn) &&
    /d\.rtype = await readReverbType\(/.test(html) && E.revName("SPRNG") === "SPRING",
    "reverb TYPE: the Reverb popup shows it only when the device has two or more (dev.rtype)");
  /* the firmware's side: the tag, its mask bits and the scope (editor.c, rev_type.c) */
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8"), rtc = readFileSync(join(HERE, "../firmware/src/fx/reverb/rev_type.c"), "utf8");
  ok(/ed_b\(0x52\); ed_b\(3\);/.test(ed) && /#define ED_SC_RTYPE 9u/.test(ed) && /enum \{ RT_ROOM, RT_SPRING, RT_PLATE, RT_FDN8, RT_AIRWIN, RT_N \}/.test(rtc) &&
    js(E.REV_ALGOS) === js(["ROOM", "SPRING", "PLATE", "FDN8", "VTINY"]),
    "reverb TYPE: the editor's mask bits and scope are the firmware's (editor.c, rev_type.c)");
}


/* ------------------------------------ the MIDI settings (INFO tag 0x54, seq_midi.c, SLOOP 2.4 phase 3) --- */
async function midiSettings() {
  const o = attachMock({ midi: true });
  const info = E.parse[E.CMD.INFO](await o.rq(E.req.info()));
  const list = await E.readMidiSettings(o.rq, info);
  let after = null;
  if (list) {
    const ch = list[1];                                  /* TRACK 2 */
    const v = E.parse[E.CMD.SET](await o.rq(E.req.set(ch.scope, ch.id, 7))).value;
    after = { v, get: E.parse[E.CMD.GET](await o.rq(E.req.get(ch.scope, ch.id))).value };
  }
  o.teardown();
  const o2 = attachMock({});
  const old = await E.readMidiSettings(o2.rq, E.parse[E.CMD.INFO](await o2.rq(E.req.info())));
  o2.teardown();
  ok(info.midiSet && info.midiSet.mask === 7 && info.midiSet.scope === 9 && info.midiSet.id === 5 && list && list.length === 6 &&
    js(list.map((r) => r.label)) === js(["TRACK 1", "TRACK 2", "TRACK 3", "DRUMS", "MIDI OUT", "MIDI IN"]) &&
    list[0].value === 1 && list[3].value === 10 && list[0].names.length === 17 && js(list[4].names) === js(["KEYS", "BOTH", "SEQ", "OFF"]) &&
    after.v === 7 && after.get === 7 && old === null,
    "MIDI settings: INFO tag 54 (mask, scope 9, id 5), six rows by DESC / GET, a channel SET / GET; older firmware: none");
  const ed = readFileSync(join(HERE, "../firmware/src/io/editor/editor.c"), "utf8");
  ok(/ed_b\(0x54\); ed_b\(3\);/.test(ed) && /ed_b\(BPS_CH0\);/.test(ed) && /function midiSetGroup\(\)/.test(html) &&
    /const mg = midiSetGroup\(\); if \(mg\) groups\.setgroups\.push\(mg\)/.test(html),
    "MIDI settings: the tag and the first id are the firmware's; the Settings tab gets a MIDI group");
}

/* the protocol document: the device names (FM1-XXXX) and the Wi-Fi ops of this week agree with the firmware (ed_wifi.c, usb.c, ble_cfg.h) */
{
  const doc = readFileSync(join(HERE, "EDITOR_PROTOCOL.md"), "utf8"), wf = readFileSync(join(HERE, "../firmware/src/io/editor/ed_wifi.c"), "utf8");
  ok(/FM1-XXXX/.test(doc) && !/MIDI port is still named "Felucca"/.test(doc) && /"Felucca"/.test(doc) && /7 JANK where/.test(doc) && /\| 9 GROUP \|/.test(doc) && /EDWF_JANK 1/.test(wf) && /\| 5 AP KEY \|/.test(doc),
    "protocol doc: the device is FM1-XXXX (older names still found), Wi-Fi MODE takes 7 JANK, GROUP is op 9, AP KEY is op 5");
}

/* ------------------------------------------------- the mixer's keyboard (KEYS, keyPlan) --- */
function editorKeys() {
  {   /* the drum strip: a click on a sound selects it (no popup), a double click opens it; the send row: the selected sound's */
    const strip = html.slice(html.indexOf("function assembleStrip("), html.indexOf("function fxBlock("));
    const fx = html.slice(html.indexOf("function fxBlock("), html.indexOf("function refreshStrip("));
    const pick = html.slice(html.indexOf("function pickLane("), html.indexOf("function setLaneSend("));
    const set = html.slice(html.indexOf("function setLaneSend("), html.indexOf("\n}\n", html.indexOf("function setLaneSend(")));
    ok(/class: "ln", "data-pop": "lane", "data-l": l, onclick: \(\) => pickLane\(l\), ondblclick: \(\) => openPop\("lane", i, l\)/.test(strip)
      && !/openPop/.test(pick) && /kl\.sel = l & 15/.test(pick) && /refreshStrip/.test(pick),
      "drum strip: a sound's button selects it on a click (no popup), opens it on a double click");
    ok(/setLaneSend\(kl\.sel, id\[j\], v, final\)/.test(fx) && /\["rev", "cho", "dly", "rev"\]/.test(fx) && /classList\.add\("na", "dst"\)/.test(fx)
      && /laneSend\(l, false\)/.test(set) && /ln\.snd = \{ \.\.\.\(ln\.snd \|\| emptySnd\(\)\), \[f\]: v \}/.test(set) && /laneSendsShow\(c\)/.test(html)
      && /c\.fxl\.textContent = laneName\(kl\.sel\)/.test(html) && /classList\.toggle\("lsel", l === kl\.sel && !kl\.acc\)/.test(html),
      "drum strip: its send row is the selected sound's CHO DLY REV (DST greyed), named; a turn writes that lane (DRUM_LANE v2)");
  }
  const K = E.KEYS, keys = K.map((k) => k.key);
  ok(new Set(keys).size === keys.length && !keys.some((k) => E.KEY_FIXED.includes(k)) && keys.every((k) => k.length === 1 && !/[\s]/.test(k)),
    `keys: ${keys.length} element keys, no duplicates, none on Space / Escape / the arrows, no Ctrl / Cmd combos`);
  ok(E.keyFor("sound") === "i" && E.keyFor("sequence") === "q" && E.keyFor("loadpreset") === "l" && E.keyFor("savepreset") === "p"
    && E.keyFor("kit") === "k" && E.keyFor("kitstore") === "u" && E.keyFor("fxdelay") === "d" && E.keyFor("fxreverb") === "r" && E.keyFor("fxchorus") === "c" && E.keyFor("fxins") === "" && E.keyFor("fxmst") === "" && E.keyFor("fxret") === "" && E.keyFor("master") === "" && E.keyFor("help") === "h"
    && E.keyFor("lane", 0) === "1" && E.keyFor("lane", 9) === "0" && E.keyFor("lane", 10) === "", "keys: the final map (I Q L P, K U 1-0, D R C for the FX, H, comma; the inserts are on the strips: no key)");
  ok(K.every((k) => (k.id && E.NAV[k.id]) || k.screen === "settings") && E.keyLabel(" ") === "Space" && E.keyLabel("i") === "I" && E.keyLabel("ArrowLeft") === "←",
    "keys: every key opens a known popup (NAV) or Settings");
  const nav = (pop) => ({ screen: "mixer", pop }), ev = (key, o = {}) => ({ key, ...o });
  const st = (sel, pop = null, o = {}) => ({ nav: nav(pop), sel, ntrk: 4, ...o });
  const P = (s, e) => JSON.stringify(E.keyPlan(s, e));
  /* <- / ->: previous / next track, stopping at the ends */
  ok(P(st(1), ev("ArrowRight")) === '{"select":true,"track":2}' && P(st(1), ev("ArrowLeft")) === '{"select":true,"track":0}'
    && P(st(0), ev("ArrowLeft")) === "null" && P(st(3), ev("ArrowRight")) === "null", "keys: <- / -> select the previous / next track, stop at the ends");
  ok(P(st(1, { id: "sound", track: 1, lane: 0 }), ev("ArrowRight")) === "null" && P({ ...st(1), nav: { screen: "library", pop: null } }, ev("ArrowRight")) === "null"
    && P({ ...st(1), ntrk: 0 }, ev("ArrowRight")) === "null", "keys: arrows only on the mixer with no popup open (and with tracks)");
  /* each key opens its popup for the selected track; the drum track's ones only on the drum track */
  const open = (s, k) => { const p = E.keyPlan(s, ev(k)); return p && p.open ? `${p.id}:${p.track}:${p.lane}` : JSON.stringify(p); };
  ok(open(st(2), "i") === "sound:2:0" && open(st(2), "q") === "sequence:2:0" && open(st(0), "l") === "loadpreset:0:0" && open(st(1), "p") === "savepreset:1:0"
    && open(st(2), "I") === "sound:2:0", "keys: I Q L P open Sound / Sequence / Load / Save for the selected track (Caps Lock too)");
  ok(open(st(3), "q") === "sequence:3:0" && open(st(3), "k") === "kit:3:0" && open(st(3), "u") === "kitstore:3:0",
    "keys: on the drum track Q K U open the sequence / kit / user kits");
  ok(P(st(3), ev("5")) === '{"pick":true,"track":3,"lane":4}' && P(st(3, null, { lane: 2 }), ev("0")) === '{"pick":true,"track":3,"lane":9}'
    && open(st(3, null, { lane: 4 }), "5") === "lane:3:4" && open(st(3), "1") === "lane:3:0"
    && open(st(3, null, { lane: 6 }), "Enter") === "lane:3:6" && P(st(1), ev("Enter")) === "null" && P(st(3, { id: "kit", track: 3, lane: 0 }), ev("Enter")) === "null",
    "keys: 1-9 0 SELECT drum sound 1-10 (no popup); the selected one's digit again, or Enter, opens it");
  ok(open(st(3), "i") === "null" && open(st(3), "l") === "null" && open(st(3), "p") === "null" && open(st(1), "k") === "null" && open(st(1), "u") === "null"
    && open(st(0), "3") === "null", "keys: the synth keys are ignored on the drum track, the drum keys on a synth track");
  ok(open(st(1), "d") === "fxdelay:0:0" && open(st(3), "r") === "fxreverb:0:0" && open(st(2), "c") === "fxchorus:0:0" && open(st(1), "m") === "null"
    && open(st(1), "h") === "help:0:0" && open(st(1), ",") === '{"screen":"settings"}',
    "keys: D / R / C = Delay / Reverb / Chorus (from any track), H = help, comma = Settings");
  ok(open(st(2), "f") === "null" && open(st(3), "F") === "null" && open(st(0), "e") === "null" && open(st(0), "b") === "null" && open(st(2), "s") === "song:0:0" && open(st(2), "t") === "tools:2:0" && open(st(3), "t") === "tools:3:0" ,
    "keys: no key opens an inserts / returns popup (the slots are on the strips); S Song and T Tools stay");
  /* the same key again closes; another key does not stack a popup; no modifiers */
  const pp = (id, lane = 0) => ({ id, track: 1, lane });
  ok(P(st(1, pp("sound")), ev("i")) === '{"close":true}' && P(st(1, pp("sound")), ev("q")) === "null" && P(st(3, pp("lane", 2)), ev("3")) === '{"close":true}'
    && P(st(3, pp("lane", 2)), ev("4")) === '{"pick":true,"track":3,"lane":3}' && P(st(3, pp("kit")), ev("4")) === "null"
    && P(st(1, pp("help")), ev("h")) === '{"close":true}' && P(st(1, pp("sound")), ev(",")) === "null",
    "keys: the same key again closes its popup (a lane: its own digit; another digit: that sound in it), another key does nothing while a popup is open");
  {   /* the drum track as a group: its sounds are member strips; <- / -> walk them (Ableton Live's group), A = the ACCENT lane */
    const ids = Array.from({ length: 17 }, (_, l) => l), lm = (mode, focus, extra = {}) => ({ mode, focus, ids, shown: mode === "all" ? ids : mode === "one" ? [extra.at ?? 0] : [] });
    const L = (s, k, mode, focus, lane = 0, extra = {}) => P({ ...st(3, null, { lane }), lm: lm(mode, focus, extra), ...s }, ev(k));
    ok(L({}, "ArrowRight", "collapsed", false) === "null" && L({}, "ArrowLeft", "collapsed", false) === '{"select":true,"track":2}',
      "keys (group): folded, <- / -> are the tracks' (T4 stops at the right end; < goes to T3)");
    ok(L({}, "ArrowRight", "all", false) === '{"pick":true,"focus":true,"track":3,"lane":0}' && L({}, "ArrowRight", "all", true, 4) === '{"pick":true,"focus":true,"track":3,"lane":5}'
      && L({}, "ArrowRight", "all", true, 16) === "null" && L({}, "ArrowLeft", "all", true, 4) === '{"pick":true,"focus":true,"track":3,"lane":3}'
      && L({}, "ArrowLeft", "all", true, 0) === '{"unfocus":true,"track":3}' && L({}, "ArrowLeft", "all", false) === '{"select":true,"track":2}',
      "keys (group): unfolded, -> enters the first member sound and walks them to the ACCENT lane, <- walks back, out of the first onto the group, then T3");
    ok(L({}, "ArrowRight", "one", false, 6, { at: 6 }) === '{"pick":true,"focus":true,"track":3,"lane":6}' && L({}, "ArrowRight", "one", true, 6, { at: 6 }) === '{"pick":true,"focus":true,"track":3,"lane":7}'
      && L({}, "ArrowLeft", "one", true, 6, { at: 6 }) === '{"pick":true,"focus":true,"track":3,"lane":5}' && L({}, "ArrowRight", "one", true, 16, { at: 16 }) === "null",
      "keys (group): one sound at a time, -> / <- step the shown sound (previous / next), never past the ACCENT lane");
    ok(P(st(3), ev("a")) === '{"pick":true,"track":3,"lane":16}' && P(st(3, null, { lane: 16 }), ev("a")) === '{"open":true,"id":"lane","track":3,"lane":16}' && P(st(1), ev("a")) === "null"
      && E.keyFor("lane", 16) === "a", "keys: A picks the ACCENT lane (lane 16) on the drum track, again opens its popup; nothing on a synth track");
  }
  ok(["ctrlKey", "metaKey", "altKey"].every((m) => ["i", "q", "ArrowRight", ","].every((k) => P(st(1), ev(k, { [m]: true })) === "null")),
    "keys: nothing with Ctrl / Cmd / Alt (the browser's shortcuts stay)");
  /* the page: typing, tabs, sliders, the chop canvas keep their keys; ours is one listener; Escape and Space stay the page's */
  const h = html.slice(html.indexOf("let selWant = null;"), html.indexOf('$("bpm").addEventListener("change"'));
  ok(/spaceIsTyping\(tg\)/.test(h) && /closest\("#tabs"\)/.test(h) && /closest\("\[role=slider\]"\)/.test(h) && /ownSpace/.test(h) && /e\.defaultPrevented/.test(h)
    && /selectTrack\(plan\.track/.test(h) && /closePop\(\)/.test(h) && /openPop\(plan\.id, plan\.track, plan\.lane\)/.test(h),
    "keys: ignored while typing and on the tabs / sliders / chop canvas; <- / -> call selectTrack (as the title bar), a key opens / closes the popup");
  ok(!/e\.code !== "Space"/.test(html) && /addEventListener\("cancel", \(e\) => \{ e\.preventDefault\(\); closePop\(\); \}\)/.test(html)
    && /\$\("tabs"\)\.addEventListener\("keydown"/.test(html), "keys: no Space (no transport); Escape (close) and the tabs' arrows are still there");
  /* shortcuts everywhere: the tooltips end with the key; the help lists them all, from the same table */
  const strip = html.slice(html.indexOf("function assembleStrip("), html.indexOf("function fxBlock("));
  ok(/const withKey = /.test(html) && /iconBtn\(id, withKey\(/.test(html) && /b\.title = withKey\(/.test(html) && /iconBtn\(f\.icon, withKey\(/.test(html)
    && /showTab\("settings"\)/.test(html) && /\$\(id\)\.title = withKey\(t\(k\), key\)/.test(html) && /seqBtn/.test(strip),
    "keys: every strip button's tooltip and aria-label end with its key (Sound (Track 1) · I)");
  const help = html.slice(html.indexOf("function helpKeys()"), html.indexOf("/* the track's sound into a user preset slot"));
  ok(/\.\.\.LANE_KEYS/.test(help) && ["sound", "sequence", "loadpreset", "savepreset", "kit", "kitstore", "fxdelay", "fxreverb", "fxchorus", "help"].every((id) => help.includes(`one("${id}"`))
    && /ArrowLeft", "ArrowRight"/.test(help) && /k\.screen/.test(help) && !/row\(\[" "\]/.test(help) && /row\(\["Escape"\]/.test(help) && /keysTitle/.test(help),
    "keys: the help has a Keyboard shortcuts section: <- ->, every element key, 1-0, Esc (no Space: no transport)");
  {   /* the mixer's order and the group's fold state (the DOM: site/e2e_daw.mjs) */
    const rm = html.slice(html.indexOf("function drawMixer()"), html.indexOf("/* ---- the per-track patterns"));
    const sl = html.slice(html.indexOf("function syncLaneStrips()"), html.indexOf("/* what the member strips show"));
    ok(/box\.replaceChildren\(\.\.\.m\.tracks\.map\(\(_, i\) => assembleStrip\(i\)\), \.\.\.sends, master\);/.test(rm) && /syncLaneStrips\(\);/.test(rm)
      && /prev\.after\(c\.strip\)/.test(sl) && /\[\.\.\.\(dev\.info\.fxp\.usb \? \[FXP\.USB\] : \[\]\), \.\.\.\[0, 1, 2\]\.map\(\(r\) => FXP\.RET0 \+ r\)\]/.test(html),
      "mixer order: T1 T2 T3 T4, the drum sounds right after T4, USB IN, R1 R2 R3, MASTER (the device's order: op_mixer.c, the USB input after the drum track)");
    const sv = html.slice(html.indexOf("const MIXLANES_KEY"), html.indexOf("const accOn ="));
    ok(/mode: "collapsed"/.test(sv) && /try \{[^}]*localStorage\.getItem\(MIXLANES_KEY\)[\s\S]*?\} catch/.test(sv) && /try \{ localStorage\.setItem\(MIXLANES_KEY[\s\S]*?\} catch/.test(sv),
      "mixer group: folded by default; fold / mode / sound kept per browser in localStorage, every access in try / catch");
  }
  /* the layout: row 1 the group (Sound, Load, Save | Kit, User kits), row 2 Sequence */
  ok(/const pops = drum \? \[\.\.\.\(fxpOn\(\) \? \[\] : \[popBtn\("kit"[^\]]*\]\), popBtn\("kitstore"[^\]]*\]\s*: \[popBtn\("loadpreset"[^\]]*popBtn\("savepreset"/.test(strip)
    && /tools: el\("div", \{ class: "pops"[^\n]*\.\.\.pops\), seq: seqBtn,/.test(strip) && /\.strip \.pops \{[^}]*border: 1px solid/.test(html),
    "keys: the strip: one bordered group (Load, Save; drums User kits: Sound and Kit open from the instrument widget), the Sequence button below");
}

/* ================= the icons: Fukiai glyphs ================= */
function editorIcons() {   /* names, font file, licence */
  const g0 = html.indexOf("const GLYPH = {");
  const glyphBlock = html.slice(g0, html.indexOf("};", g0));
  const names = new Set(Array.from(glyphBlock.matchAll(/(\w+): 0x[0-9A-F]{4}/g), (mt) => mt[1]));
  const ICON_REF = /data-ic="(\w+)"|ic: "(\w+)"|: "((?:waveform|function|symbol|control|port|ui|note)_\w+)"/g;
  const used = new Set(Array.from(html.matchAll(ICON_REF), (mt) => mt[1] ?? mt[2] ?? mt[3]));
  const missing = Array.from(used).filter((name) => !names.has(name));
  ok(names.size > 0 && missing.length === 0, `editor: each icon name used is in GLYPH (${used.size} used${missing.length ? ", missing " + missing : ""})`);
  const font = join(HERE, "fukiai.ttf"), licence = join(HERE, "FUKIAI-LICENSE.txt");
  const ttf = existsSync(font) ? readFileSync(font) : null;
  ok(ttf !== null && ttf.readUInt32BE(0) === 0x00010000 && existsSync(licence) && html.includes('href="FUKIAI-LICENSE.txt"'),
    "editor: fukiai.ttf and its FUKIAI-LICENSE.txt sit beside editor.html");
  ok(html.includes("html:not(.fk) .ic { display: none }") && html.includes('classList.add("fk")'), "editor: the icons stay hidden until the font has loaded");
}

/* ------------------------------------------- parameter tooltips: the shared help table --- */
/* tools/param_help.json is the device's help line and these tooltips: the editor's copy equals the table, every
   parameter control takes its line (title + aria-description) by the device's rules (engine values by engine, the
   rest by page title), and every knob the editor makes carries one */
function editorParamHelp() {
  const a = html.indexOf("/* ------------------------------------------------------------ param help --- */");
  const b = html.indexOf("/* ---------------------------------------------------------------- knobs --- */");
  ok(a > 0 && b > a, "editor: the param help section is there");
  const ctx = { dev: null, LAYOUT: () => [] };
  const H = vm.runInNewContext(html.slice(a, b) + ";({ PARAM_HELP, phText, paramHelp, setHelp, setDev: (d) => { dev = d; } })", ctx);
  const table = JSON.parse(py("import sys; sys.path.insert(0, 'tools'); import json, gen_param_help as g; "
    + "print(json.dumps(g.editor_table(g.load()), sort_keys=True))").toString());
  ok(JSON.stringify(H.PARAM_HELP, Object.keys(H.PARAM_HELP).sort()) !== "" &&
     JSON.stringify(sortDeep(H.PARAM_HELP)) === JSON.stringify(sortDeep(table)), "editor: PARAM_HELP is tools/param_help.json's table");
  H.setDev({ info: { pe0: 67, engines: ["ANALOG", "DIGITAL"] }, dump: { engine: 1 },
    pages: [{ title: "LFO", scope: 0, ids: [9, 10, 11, 12] }, { title: "ARP", scope: 0, ids: [17, 18, 19, 20] },
            { title: "DLY", scope: 1, ids: [4, 5, 6, 7] }] });
  ok(H.paramHelp(0, 9, { label: "RATE" }) === table.page.LFO.RATE && H.paramHelp(0, 18, { label: "RATE" }) === table.page.ARP.RATE &&
     table.page.LFO.RATE !== table.page.ARP.RATE, "editor: a label on two pages: each its page's line (LFO / ARP RATE)");
  ok(H.paramHelp(1, 4, { label: "TIME" }) === table.page.DLY.TIME, "editor: a global by its page (DLY TIME)");
  ok(H.paramHelp(0, 71, { label: "IDX" }) === table.eng.DIGITAL.IDX && H.paramHelp(0, 67, { label: "ALG" }) === table.eng.DIGITAL.ALG,
    "editor: an EDIT value by the track's engine (DIGITAL IDX, ALG)");
  ok(H.paramHelp(0, 1, { label: "ATK" }, "ENV") === table.page.ENV.ATK, "editor: by the page title given (ENV ATK)");
  ok(H.paramHelp(0, 5, { label: "NO SUCH" }) === "", "editor: no line for a label no page has");
  const node = { attrs: {}, setAttribute(k, v) { this.attrs[k] = v; } };
  H.setHelp(node, "Filter cutoff");
  ok(node.title === "Filter cutoff" && node.attrs["aria-description"] === "Filter cutoff", "editor: setHelp: title and aria-description");
  const knobs = [...html.matchAll(/\bknob\(\{|\bkn\(\{/g)].map((m) => html.slice(m.index, html.indexOf("\n", m.index)));
  ok(knobs.length >= 10 && knobs.every((l) => /help: /.test(l)), `editor: every knob takes its help line (${knobs.length} knobs)`);
  ok(/box\.title = o\.help \|\|/.test(html) && /setAttribute\("aria-description", o\.help\)/.test(html), "editor: a knob's tooltip is its help line");
  ok(/setHelp\(input, paramHelp\(s, id, d, title\)\)/.test(html) && /paramKnob\(s, id, title\) : paramRow\(s, id, title\)/.test(html),
    "editor: the Sound tab's rows and menus take their page's line");
}
function sortDeep(o) { return o && typeof o === "object" ? Object.fromEntries(Object.keys(o).sort().map((k) => [k, sortDeep(o[k])])) : o; }

/* ============ user samples: the editor's JS against tools/sampleio.py ============ */
/* a RIFF/WAVE file: `frames` frames of `ch` channels, f(frame, channel) in -1..1, as PCM 8/16/24 bit or float 32 */
function wav(rate, channels, bits, float, frames, sampleAt) {
  const width = bits >> 3;
  const data = Buffer.alloc(frames * channels * width);
  const put = (v, at) => {
    if (float) return data.writeFloatLE(v, at);
    switch (bits) {
      case 8: data[at] = Math.min(255, Math.max(0, Math.round(128 + 127 * v))); break;
      case 16: data.writeInt16LE(Math.round(32000 * v), at); break;
      case 24: data.writeIntLE(Math.round(8000000 * v), at, 3); break;
    }
  };
  let at = 0;
  for (let i = 0; i < frames; i++) {
    for (let c = 0; c < channels; c++, at += width) put(sampleAt(i, c), at);
  }
  const fmtBody = Buffer.alloc(16);
  [[float ? 3 : 1, 0, 2], [channels, 2, 2], [rate, 4, 4], [rate * channels * width, 8, 4], [channels * width, 12, 2], [bits, 14, 2]]
    .forEach(([v, off, size]) => (size === 2 ? fmtBody.writeUInt16LE(v, off) : fmtBody.writeUInt32LE(v, off)));
  const le32 = (n) => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; };
  const chunk = (tag, payload) => Buffer.concat([Buffer.from(tag, "ascii"), le32(payload.length), payload]);
  const wave = Buffer.concat([Buffer.from("WAVE", "ascii"), chunk("fmt ", fmtBody), chunk("data", data)]);
  return chunk("RIFF", wave);
}

function samplesMatch() {   /* four WAV formats into one slot, both ways */
  const work = mkdtempSync(join(tmpdir(), "felucca-web-"));
  const decay = (k, tau) => Math.exp(-k / tau);
  const inputs = {
    "tone_A4.wav": wav(44100, 1, 16, false, 9000, (i) => Math.sin(0.0627 * i) * decay(i, 4000)),
    "pad C3.wav": wav(48000, 2, 24, false, 7000, (i, c) => 0.7 * Math.sin(i * (c === 0 ? 0.0313 : 0.031))),
    "Bb2 float.wav": wav(22050, 1, 32, true, 5000, (i) => 0.5 * ((i % 97) / 48 - 1)),
    "BD1 lofi.wav": wav(96000, 1, 8, false, 12000, (i) => Math.sin(0.01 * i) * decay(i, 3000)),
  };
  const files = Object.entries(inputs).map(([name, bytes]) => {
    const path = join(work, name);
    writeFileSync(path, bytes);
    return path;
  });
  const zones = files.map((path) => {
    const { x, sr } = E.parseWav(readFileSync(path));
    const base = path.slice(path.lastIndexOf("/") + 1).replace(/\.[^.]*$/, "");
    return { s: E.normalize(E.resample(x, sr, E.SMP.RATE)), root: E.rootFromName(base) };
  });
  const NAME = "Mix ä 12345";
  const mine = E.buildSlot(NAME, zones);
  execFileSync(PYTHON, [join(HERE, "..", "tools", "fm1_sample_upload.py"), "build", NAME, join(work, "slot"), ...files]);
  const [pyHdr, pyData] = ["slot.hdr", "slot.bin"].map((f) => readFileSync(join(work, f)));
  ok(eq(mine.hdr, pyHdr) && eq(mine.data, pyData), `samples: the editor's slot == sampleio.py's (${files.length} WAV formats, ${mine.data.length} B)`);
}

/* ================ CHOP: its pure helpers ================ */
function chopTests() {   /* detection, snapping, grids, zones, files */
  const R = E.SMP.RATE, N = 4 * R;
  /* a drum break: 8 hits, kick-like and snare-like, loud and ghost, over a faint noise floor (a fixed LCG: repeatable) */
  let lcg = 7;
  const rnd = () => {
    lcg = (lcg * 1103515245 + 12345) >>> 0;   /* (plain float math: the sequence the fixture was made with) */
    return (lcg / 2 ** 32) * 2 - 1;
  };
  const x = Float64Array.from({ length: N }, () => 0.002 * rnd());
  const HITS = [0.10, 0.52, 0.93, 1.31, 1.80, 2.26, 2.70, 3.33].map((sec) => Math.round(sec * R));
  const LEVEL = [1, 0.8, 0.25, 0.9, 1, 0.3, 0.85, 0.7];
  for (let k = 0; k < HITS.length; k++) {
    const snare = k % 2 === 1, tau = snare ? 1500 : 3000;
    for (let i = 0; i < 0.3 * R && HITS[k] + i < N; i++) {
      const env = LEVEL[k] * Math.exp(-i / tau);
      x[HITS[k] + i] += env * (snare ? 0.8 * rnd() : 0.9 * Math.sin((2 * Math.PI * 60 * i) / R) + 0.1 * rnd());
    }
  }
  const novelty = E.chopNovelty(x), hits = E.chopHits(x, novelty, 5);
  const near = (a, b, ms) => Math.abs(a - b) <= (ms * R) / 1000;
  const attack = (k) => HITS[k] - E.CHOP.PRE;
  ok(hits.length === HITS.length && hits.every((h, k) => near(h, attack(k), 3)),
    `chop: the hits found (${hits.length} of ${HITS.length}, each within 3 ms of its attack)`);
  const soft = E.chopHits(x, novelty, 1).length;
  ok(soft >= 4 && soft < HITS.length, "chop: a low sensitivity keeps only the hard hits");
  const late = E.chopSnap(x, novelty, HITS[3] + 0.035 * R), early = E.chopSnap(x, novelty, HITS[4] - 0.03 * R);
  const none = E.chopSnap(x, novelty, 1.1 * R);
  ok(near(late, attack(3), 3) && near(early, attack(4), 3) && none === Math.round(1.1 * R),
    "chop: a TAP 35 ms late or 30 ms early snaps to its hit; away from any hit it stays put");
  const beat = (R * 60) / 90;
  const grid = E.chopGrid(0, Math.round(beat * 16), 90, 1);
  ok(grid.length === 16 && grid[1] === Math.round(beat) && String(E.chopEqual(100, 900, 4)) === "100,300,500,700",
    "chop: the grid (16 beats at 90 BPM) and equal parts");
  const spans = (cs) => cs.map(({ start, end }) => start + "-" + end).join();
  ok(spans(E.chopList([10, 50, 400], 1000, 100)) === "10-50,50-150,400-500", "chop: a chop ends at the next marker or at the max length");
  const cuts = E.chopList(hits, N), zones = E.chopZones(x, cuts, 60, 0);
  const peak = (s) => { let top = 0; for (const v of s) top = Math.max(top, Math.abs(v)); return top; };
  ok(zones.length === 8 && zones.every((z, k) => z.root === 60 + k && z.lo === z.root && z.hi === z.root && z.s[0] === 0)
    && Math.abs(peak(zones[2].s) / peak(zones[0].s) - 0.25) < 0.05 && zones[0].fname + zones[1].fname === "CHOP01_C4.wavCHOP02_C#4.wav",
    "chop: one key each from C4 up, levels kept (the ghost stays quiet), faded in");
  const [one, ...rest] = E.chopZones(x, cuts, 60, 1, 3);
  ok(rest.length === 0 && one.root === 60 && one.lo === 0 && one.hi === 127 && one.fname === "CHOP04_C4.wav",
    "chop: a single chop across the whole keyboard");
  const slot = E.buildSlot("BREAK", zones), view = new DataView(slot.hdr.buffer);
  const zoneAt = (z, off) => slot.hdr[32 + 28 * z + off];
  ok(slot.hdr[6] === 8 && zoneAt(0, 25) === 60 && zoneAt(0, 26) === 60 && zoneAt(7, 25) === 67 && view.getInt16(52, true) === 960
    && slot.data.length <= E.SMP.MAX_DATA, "chop: the slot header (8 zones, a key each)");
  const readBack = E.parseWav(E.wavFile(zones[1].s));
  ok(readBack.sr === R && readBack.x.length === zones[1].s.length && Math.abs(32768 * readBack.x[100] - zones[1].s[100]) < 2, "chop: the WAV writer reads back");
  const zipDir = mkdtempSync(join(tmpdir(), "sloop-chop-")), zp = join(zipDir, "c.zip");
  const three = zones.slice(0, 3);
  writeFileSync(zp, E.zipStore(three.map(({ fname, s }) => ({ name: `BREAK/${fname}`, data: E.wavFile(s) }))));
  const listing = py([
    "import sys, zipfile",
    "z = zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None",
    "print(','.join(f'{i.filename}:{i.file_size}' for i in z.infolist()))",
  ].join("\n"), zp).toString().trim();
  ok(listing === three.map((z) => `BREAK/${z.fname}:${44 + 2 * z.s.length}`).join(), "chop: a ZIP of the WAVs that Python reads");

  /* keep / leave out, own lengths, fit: a recording longer than a slot (CHOP of any length, SLOOP 2.3) */
  const opt = [null, { off: true }, { len: 30 }];
  const kl = E.chopList([10, 50, 400], 1000, 100, opt);
  ok(kl.map((c) => `${c.start}-${c.end}${c.off ? "x" : ""}/${c.full}`).join() === "10-50/50,50-150x/400,400-430/1000"
    && E.chopList([10, 400], 1000, 0, [{ len: 9999 }])[0].end === 400,
    "chop: options (left out, own length over the max, never past the next marker)");
  const kz = E.chopZones(x, E.chopList(hits, N, 0, [{}, { off: true }, {}, { off: true }]), 60, 0);
  ok(kz.length === 6 && kz.map((z) => z.root).join() === "60,61,62,63,64,65" && kz[1].fname === "CHOP03_C#4.wav" && kz[2].fname === "CHOP05_D4.wav",
    "chop: left-out chops: the kept ones on consecutive keys, files keep their numbers");
  const L = R * 20, long = new Float64Array(L);
  for (let i = 0; i < L; i++) long[i] = Math.sin(i * 0.05) * 0.5;
  const marks = E.chopEqual(0, L, 40), room = E.SMP.MAX_DATA * 2;
  const all = E.chopList(marks, L), pick = E.chopPick(all);
  ok(pick.length === 16 && pick[15].i === 15 && E.chopPick(all, 1, 7)[0].i === 7, "chop: 40 chops: the first 16 kept go to the slot; mode 1 the selected");
  ok(E.chopPick([], 1).length === 0, "chop: nothing to pick without chops");
  const lo = E.chopList(marks, L, 0, marks.map((_, i) => ({ off: i % 4 !== 0 })));   /* keep 10 of 40 (each 0.5 s) */
  ok(E.chopPick(lo).length === 10 && E.chopFit(E.chopPick(lo), room) === Infinity, "chop: 20 s recording, 10 chops kept: they fit");
  const many = E.chopPick(E.chopList(marks, L, 0, marks.map((_, i) => ({ off: i >= 16 })))), Lf = E.chopFit(many, room - many.length);
  const fitted = many.map((c) => ({ ...c, end: Math.min(c.end, c.start + Lf) }));
  let built = null;
  try { built = E.buildSlot("LONG", E.chopZones(long, fitted, 60, 0)); } catch (e) { built = null; }
  ok(Lf < R * 0.5 && Lf > R * 0.4 && built && built.data.length <= E.SMP.MAX_DATA && built.hdr[6] === 16,
    `chop: Fit to slot: 16 x 0.5 s cut to ${(Lf / R).toFixed(3)} s each, the slot builds`);
  ok(E.chopFit([{ start: 0, end: 100 }, { start: 0, end: 300 }], 250) === 150, "chop: fit keeps short chops whole, cuts the long ones");
}

/* ============ firmware packages: fm1pkg.js against Python ============ */
async function packages() {   /* needs build/felucca.fwsc */
  const pkg = join(HERE, "..", "build", "felucca.fwsc");
  if (!existsSync(pkg)) return void console.log("packages: skipped (run ./build.sh first)");
  const bytes = readFileSync(pkg);
  /* the logical image: the first 20 records of 48 bytes lose their last byte, the rest stays as it is */
  const logical = py([
    "import sys",
    "blob = open(sys.argv[1], 'rb').read()",
    "head = b''.join(blob[48 * k:48 * k + 47] for k in range(20))",
    "sys.stdout.buffer.write(head + blob[960:])",
  ].join("\n"), pkg);
  ok(eq(logicalImage(bytes), logical), "fm1pkg.js: logicalImage == Python's");
  ok(/^FM-1_([79]\d\d|(79|709)\d{2,7})$/.test(productOf(bytes)), "fm1pkg.js productOf");
  ok(["ota-FM-1_700", "ota-FM-1_712", "ota-FM-1_900", "ota-FM-1_906"].every((text) => OUR_LOADER({ text })) &&
     !["ota-FM-1_015", "ota-FM-1_500", "ota-FM-1", "FM-1_700"].some((text) => OUR_LOADER({ text })),
     "fm1ota.js OUR_LOADER: Optimist (7XX) and SLOOP / Felucca (9XX) loaders, no other");
}

/* ============ the update protocol (fm1ota.js) against a fake FM-1 ============ */
/* the fake (site/installer/mock_fm1.js, the installer e2e's device too) speaks WebMIDI: its identity, then reads of the
   image that the device asks for and the host answers */

async function updater() {   /* every outcome of install() and resume() */
  const image = new Uint8Array(0x2000).map((_, k) => (7 * k) % 256);
  const failure = (p) => p.then(() => null, (err) => err);
  const run = new FakeFM1(image);
  const progress = [];
  const product = await new OptimistUpdater(run.access).install(image, "FM-1_900", (step) => progress.push(step));
  ok(product === "FM-1_900" && !run.bad && progress.includes("write") && progress[progress.length - 1] === "done",
    `fm1ota.js: install goes running firmware -> loader -> Felucca (${run.served} reads)`);

  ok(run.stopsFirst === 1 && run.stops === 1, "fm1ota.js: one MIDI STOP (0xFC) goes out before the first update command");

  const fromRecovery = new FakeFM1(image);
  fromRecovery.boot("FM-1_000", "Felucca");
  const recovered = await new OptimistUpdater(fromRecovery.access).install(image, "FM-1_900");
  ok(recovered === "FM-1_900" && !fromRecovery.bad, "fm1ota.js: from recovery mode -> loader -> the normal firmware");
  const intoRecovery = new FakeFM1(image, { finalIdentity: "FM-1_000" });
  const seen = [];
  const bootError = await failure(new OptimistUpdater(intoRecovery.access).install(image, "FM-1_900", (step) => seen.push(step)));
  ok(bootError?.code === "mismatch" && !seen.includes("done"), "fm1ota.js: ending up in recovery is not called a successful install");

  const pulled = new FakeFM1(image, { unplugAfter: 3 });
  pulled.boot("ota-FM-1_900", "Felucca Update");
  const started = Date.now();
  const finished = await new OptimistUpdater(pulled.access).resume(image);
  ok(finished === false && Date.now() - started < 6000, "fm1ota.js: unplugged mid-write -> it stops right away");

  const early = await failure(new OptimistUpdater(new FakeFM1(image, { unplugAfter: 2 }).access).install(image, "FM-1_900"));
  ok(early?.code === "lost", "fm1ota.js: unplugged in step 1 -> error code 'lost'");
  const nobody = await failure(new OptimistUpdater({ inputs: new Map(), outputs: new Map() }).install(image, "FM-1_900"));
  ok(nobody?.code === "notfound", "fm1ota.js: no device at all -> error code 'notfound'");
  const theirs = new FakeFM1(image);
  theirs.boot("ota-FM-1_015", "FM-1 Update");
  const foreign = await failure(new OptimistUpdater(theirs.access).resume(image));
  ok(foreign?.code === "foreign" && foreign.detail === "ota-FM-1_015" && theirs.served === 0, "fm1ota.js: a loader of another firmware is never resumed ('foreign')");

  /* return to the official V15 (installer page, after Felucca 1.0.1): our firmware stages the official
   * loader, which writes V15; an interrupted return is resumed with the official loader only on request */
  const back = new FakeFM1(image, { identity: "FM-1_700", loaderIdentity: "ota-FM-1_015", finalIdentity: "FM-1_015" });
  const v15 = await new OptimistUpdater(back.access).install(image, "FM-1_015");
  ok(v15 === "FM-1_015" && back.bad === 0, "fm1ota.js: Optimist -> official loader -> V15 (return to stock)");
  const half = new FakeFM1(image);
  half.boot("ota-FM-1_015", "FM-1 Update");
  const resumed = await new OptimistUpdater(half.access).resume(image, null, undefined, OFFICIAL_LOADER);
  ok(resumed === true && half.bad === 0, "fm1ota.js: resume(image, step, OFFICIAL_LOADER) finishes an interrupted return to V15");
  /* SLOOP 2.3: a resumed return is checked once the FM-1 is back, as install() checks it */
  const half2 = new FakeFM1(image, { finalIdentity: "FM-1_015" });
  half2.boot("ota-FM-1_015", "FM-1 Update");
  const steps2 = [];
  const resumed2 = await new OptimistUpdater(half2.access).resume(image, (k, a) => steps2.push(`${k}:${a ?? ""}`), "FM-1_015", OFFICIAL_LOADER);
  ok(resumed2 === true && steps2.includes("done:FM-1_015"), "fm1ota.js: resume(..., product) waits for the FM-1 and checks it reports FM-1_015");
  const half3 = new FakeFM1(image, { finalIdentity: "FM-1_000" });
  half3.boot("ota-FM-1_015", "FM-1 Update");
  const e4 = await new OptimistUpdater(half3.access).resume(image, null, "FM-1_015", OFFICIAL_LOADER).then(() => null, (x) => x);
  ok(e4?.code === "mismatch" && e4.detail === "FM-1_000", "fm1ota.js: a resumed return that comes back as something else is reported ('mismatch')");
  ok(OFFICIAL_LOADER({ text: "ota-FM-1_015" }) && !OFFICIAL_LOADER({ text: "ota-FM-1_700" }) && !OFFICIAL_LOADER({ text: "ota-FM-1_905" }),
     "fm1ota.js OFFICIAL_LOADER: the stock loader (ota-FM-1_0XX), not ours");
  const notStock = await validateStockPackage(new Uint8Array(699956)).then(() => null, (x) => x);
  ok(notStock instanceof Error, "fm1pkg.js validateStockPackage: refuses anything but the official V15 file");
  const v15path = process.env.FM1_V15;
  if (v15path && existsSync(v15path)) {
    const s = await validateStockPackage(new Uint8Array(readFileSync(v15path)));
    ok(s.product === "FM-1_015" && s.sha256 === STOCK_V15_SHA256 && s.image.length > 0x93000,
       "fm1pkg.js validateStockPackage: the official FM-1.fwsc (FM1_V15)");
  }
  /* the V15 this tree keeps (site/stock/, Apache-2.0) and its voice banks, written back to a running V15 */
  const kept = new Uint8Array(readFileSync(join(HERE, "stock", "FM-1_015.fwsc")));
  const keptOk = await validateStockPackage(kept).then((s) => s.product === "FM-1_015", () => false);
  ok(keptOk, "site/stock/FM-1_015.fwsc: M-VAVE's V15, unchanged (validateStockPackage)");
  const banks = await stockBanks(kept);
  ok(banks.length === STOCK_BANKS_SIZE && String.fromCharCode(...banks.subarray(118, 125)) === "PIANO 1",
     "fm1pkg.js stockBanks: V15's four voice banks (16 KiB, SHA-256 checked; the first voice PIANO 1)");
  const v15dev = new FakeFM1(image, { identity: "FM-1_015" });
  const prog = [];
  await new OptimistUpdater(v15dev.access).restoreBanks(banks, (n) => prog.push(n));
  const ops = v15dev.bankOps.join("");
  ok(v15dev.banks.every((b, i) => b === banks[i]) && ops === ("33" + "34".repeat(8)).repeat(4) && prog.at(-1) === 16384,
     "fm1ota.js restoreBanks: per bank an erase (33), eight 512 B writes (34), each acknowledged: the banks as V15 has them");
  /* fm1base's own features, through our updater: a port under any name (Try), the address of the last read, m-bootloader */
  const odd = new FakeFM1(image, { name: "My Synth" });
  const oddUp = new OptimistUpdater(odd.access);
  const none = await oddUp.find(), listed = oddUp.ports();
  const probed = await oddUp.probe("My Synth");
  ok(none === null && listed.join() === "My Synth" && probed?.text === "FM-1_015" && (await oddUp.find())?.name === "My Synth",
    "fm1ota_optimist.js: a port with an unusual name is listed, asked with Try (probe) and then found (fm1base's discovery)");
  const bt = new FakeFM1(image, { name: "FM-1 Bluetooth" });
  ok(await new OptimistUpdater(bt.access).find() === null && new OptimistUpdater(bt.access).ports().length === 0, "fm1ota_optimist.js: a Bluetooth MIDI port is never asked or listed");
  const tracked = new FakeFM1(image), upT = new OptimistUpdater(tracked.access), addrs = [];
  await upT.install(image, "FM-1_900", (k) => { if (k === "write") addrs.push(upT.lastAddr); });
  ok(addrs.length > 1 && addrs.every((a) => a % 512 === 0 && a < image.length) && addrs.includes(512), `fm1ota_optimist.js: lastAddr follows the write (${addrs.join(" ")})`);
  // the fast install (docs/INSTALL-SPEED.md): the same frames as tools/fm1_install.py and the app's FlashProtocol
  const vec = Uint8Array.from({ length: 8192 }, (_, i) => ((i * 31) ^ (i >> 8)) & 0xFF);
  ok(Buffer.from(OPT_FAST_HELLO).toString("hex") === "f0003245190000400000203807f7" &&
     Buffer.from(optSectorTable(vec, 0, 2)).toString("hex") === "6204a25f925f5cc59b283583" &&
     optParseFast([0xF0, ...otaPack7([0, 0x59, 0x31, 3, 0, 0, 1, 0, 16, ~17 & 0xFF]), 0xF7]) === 4096,
     "fm1ota_optimist.js: the fast install's word and table are the Python host's and the loader's (vectors)");
  const big = Uint8Array.from({ length: 0x6000 }, (_, i) => (i * 7) & 0xFF);
  const fastDev = new FakeFM1(big, { fast: true }), upF = new OptimistUpdater(fastDev.access);
  ok(await upF.install(big, "FM-1_900") === "FM-1_900" && upF.fast && fastDev.fastOn && !fastDev.bad && fastDev.served >= 8,
     `fm1ota_optimist.js: a fast loader gets the table and 4 KiB reads, no pause (${fastDev.served} answers)`);
  const oldDev = new FakeFM1(image), upO = new OptimistUpdater(oldDev.access);
  ok(await upO.install(image, "FM-1_900") === "FM-1_900" && !upO.fast && oldDev.fastWords === 1 && !oldDev.bad,
     "fm1ota_optimist.js: an older loader ignores the word and gets fm1base's write (today's protocol)");
  const withBoot = new FakeFM1(image, { identity: "FM-1_720", loaderIdentity: "FM-1_720" });
  const bootSteps = [];
  const bootBack = await new OptimistUpdater(withBoot.access).installBoot(image, "FM-1_720", (k) => bootSteps.push(k));
  ok(bootBack === "FM-1_720" && bootSteps.join() === "bootstart,bootwrite,bootdone" && !withBoot.bad, "fm1ota_optimist.js: installBoot (m-bootloader) goes through fm1base's steps");
  const openFw = new FakeFM1(image, { identity: "FM1_OFFICIAL_OPEN" });
  const eOpen = await new OptimistUpdater(openFw.access).install(image, "FM-1_720").then(() => null, (x) => x);
  ok(eOpen?.code === "open" && openFw.served === 0, "fm1ota_optimist.js: M-VAVE's Open firmware takes only the official firmware (open), nothing is written");
  const notV15 = new FakeFM1(image, { identity: "FM-1_720" });
  const e5 = await new OptimistUpdater(notV15.access).restoreBanks(banks).then(() => null, (x) => x);
  ok(e5?.code === "notfound" && !notV15.bankOps, "fm1ota.js restoreBanks: only an FM-1 running V15 (FM-1_015)");
  const cs = await INST.checkStock(kept);
  ok(cs.stock && cs.banks && cs.banks.length === STOCK_BANKS_SIZE, "installer: checkStock: the V15 with its voice banks (the restore after the install)");
}

/* the cable dropped mid-install (2026-11-01): resumable() says so, then looks for the FM-1 BY ITSELF (the user: "the flasher
   should automatically resume") and goes on: step 2 on the loader (only the sectors left), step 1 again on the same running
   firmware; Cancel stops it; anything else stops (tools/fm1_install.py install_resumable, the app's installResumable) */
async function dropped() {
  const IR = await import("./install_route.js");
  const big = Uint8Array.from({ length: 0x6000 }, (_, i) => (i * 7) & 0xFF), n = big.length / 4096;
  const failure = (p) => p.then(() => null, (err) => err);
  const P = IR.resumePlan, L = { text: "ota-FM-1_900" };
  ok(P("write", null, "FM-1_900", "FM-1_015") === "absent" && P("write", L, "FM-1_900", "FM-1_015") === "write" && P("check", L, "FM-1_900", "FM-1_015") === "write"
     && P("check", { text: "FM-1_015" }, "FM-1_900", "FM-1_015") === "restart" && P("write", { text: "FM-1_015" }, "FM-1_900", "FM-1_015") === "unexpected"
     && P("write", { text: "FM-1_900" }, "FM-1_900", "FM-1_015") === "done" && P("check", { text: "FM-1_905" }, "FM-1_900", "FM-1_015") === "unexpected"
     && P("write", { text: "ota-FM-1_015" }, "FM-1_900", "FM-1_015") === "foreign" && P("write", { text: "XY-9_001" }, "FM-1_900", "FM-1_015") === "unexpected",
     "drop: resumePlan (fm1_install.py resume_plan): loader -> write, same firmware after step 1 -> restart, the package after step 2 -> done, else stop");
  ok(IR.DROPPED === "Connection dropped. Check the cable: the install continues by itself when the FM-1 is back. Do not power off the FM-1.", "drop: the sentence (no Resume to press; do not power off)");
  ok(INST.errorText({ code: "unexpected", detail: "FM-1_015" }) === "The FM-1 came back as FM-1_015, not the one being updated: nothing more was sent. Check which FM-1 this is, then press Install again."
     && INST.errorText({ code: "cancelled", detail: "write" }) === "Cancelled. Nothing more was sent. The FM-1 stays in update mode: keep it on and press Install again to finish."
     && INST.errorText({ code: "cancelled", detail: "check" }) === "Cancelled. Nothing was written." && INST.TEXT.dropped === IR.DROPPED
     && INST.TEXT.checking === "Checking what is already on the FM-1…" && INST.TEXT.noPowerOff === "Do not power off the FM-1.",
     "drop: the page's words (the Mirror app's FlashResume / FlashError: the same sentences)");
  const back = (identity = "ota-FM-1_900", name = "Felucca Update", ms = 300, more = 0) => [identity, name, ms, more];
  const go = (dev, cancelled = () => false, running = "FM-1_015") => {
    const up = new OptimistUpdater(dev.access), drops = [];
    const p = up.resumable(() => up.install(big, "FM-1_900"), (e) => drops.push(e.code),
      { image: big, product: "FM-1_900", running, plan: IR.resumePlan, pollMs: 50, cancelled });
    return { up, drops, p };
  };
  let dev = new FakeFM1(big, { fast: true, unplugAfter: 4 + 1 + 2, comesBack: [back()] }), r = go(dev);
  let got = await r.p;
  ok(got === "FM-1_900" && r.drops.join() === "lost" && dev.sectorReads === n && !dev.bad && dev.upgradesSeen === 3,
    `drop in step 2: said once, back by itself: the loader writes on, only the ${n - 2} sectors left (${dev.sectorReads} of ${n} in all), step 1 once`);
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6, comesBack: [back(undefined, undefined, 300, 2), back()] }); r = go(dev);
  got = await r.p;
  ok(got === "FM-1_900" && r.drops.length === 2 && dev.sectorReads === n && !dev.bad, "two drops: said each time, back by itself each time, done");
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6 });
  let looks = 0;
  const cancel = await failure(go(dev, () => ++looks > 3).p);
  ok(cancel?.code === "cancelled" && cancel.detail === "write" && looks === 4 && dev.upgradesSeen === 2, "drop, Cancel while it waits: 'cancelled' (in step 2: the FM-1 stays in update mode), nothing more sent");
  dev = new FakeFM1(big, { unplugAfter: 2, comesBack: [back("FM-1_015", "FM-1")] });
  got = await go(dev).p;
  ok(got === "FM-1_900" && dev.upgradesSeen === 3 && !dev.bad, "drop in step 1, back running: step 1 again by itself, then done");
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6, comesBack: [back("FM-1_015", "FM-1")] });
  const odd = await failure(go(dev).p);
  ok(odd?.code === "unexpected" && odd.detail === "FM-1_015" && dev.upgradesSeen === 2, "drop in step 2, back running the old firmware: stops ('unexpected'), nothing sent");
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6, comesBack: [back("ota-FM-1_015", "FM-1 Update")] });
  const theirs = await failure(go(dev).p);
  ok(theirs?.code === "foreign" && dev.upgradesSeen === 2, "drop, back as another firmware's loader: stops ('foreign'), nothing sent");
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6, comesBack: [back("FM-1_900", "Felucca")] });
  got = await go(dev).p;
  ok(got === "FM-1_900" && dev.upgradesSeen === 2, "drop as the loader finished (back running the package): done, nothing sent");
  /* the FM-1 on 2026-11-01: the loader kept its fast session over the replug, never heard the new hello, asked its 4 KiB reads on */
  dev = new FakeFM1(big, { fast: true, unplugAfter: 6, comesBack: [back()], keepsSession: true });
  const steps = [];
  r = (() => { const up = new OptimistUpdater(dev.access); return { up, p: up.resumable(() => up.install(big, "FM-1_900", (k) => steps.push(k)), () => {},
    { image: big, product: "FM-1_900", running: "FM-1_015", plan: IR.resumePlan, pollMs: 50, onStep: (k) => steps.push(k) }) }; })();
  got = await failure(r.p).then((e) => e || "FM-1_900");
  ok(got === "FM-1_900" && dev.unheard === 2 && r.up.kept && steps.includes("kept") && dev.sectorReads === n && !dev.bad,
    `drop, the loader still in its fast session (the new hello unheard): served on in 4 KiB reads, done (${got?.code || got})`);
  /* two FM-1s: the page's view without the others (installer.js viewOf, notChosen) */
  ok(IR.notChosen("FM1-9C0D", "FM1-1A2B", new Set(["FM1-9C0D"])) && IR.notChosen("FM1-9C0D Update", "FM1-1A2B", new Set())
     && IR.notChosen("FM-1", "FM1-1A2B", new Set(["FM-1"])) && !IR.notChosen("Felucca Update", "FM1-1A2B", new Set(["FM-1"]))
     && !IR.notChosen("FM1-1A2B Update", "FM1-1A2B", new Set(["FM-1"])), "two FM-1s: notChosen: the others' keys, another FM1-XXXX; a port without a token stays");
  const a = new FakeFM1(big, { fast: true, unplugAfter: 6, name: "FM1-1A2B", comesBack: [back()] }), b = new FakeFM1(big, { identity: "ota-FM-1_900", name: "FM-1" });
  const others = new Set(["FM-1"]), keep = (m) => new Map([...m].filter(([, p]) => !IR.notChosen(p.name, "FM1-1A2B", others)));
  const both = (k) => new Map([...a.access[k], ...b.access[k]]);
  const view = { get inputs() { return keep(both("inputs")); }, get outputs() { return keep(both("outputs")); } };
  const upAB = new OptimistUpdater(view);
  let bAsked = 0; const rxB = b.rx.bind(b); b.rx = (m) => { bAsked++; return rxB(m); };
  got = await upAB.resumable(() => upAB.install(big, "FM-1_900"), () => {}, { image: big, product: "FM-1_900", running: "FM-1_015", plan: IR.resumePlan, pollMs: 50 });
  ok(got === "FM-1_900" && a.sectorReads === n && bAsked === 0, "two FM-1s: resumed on the chosen one, the other (in update mode too) never asked");
}

/* after step 1 the loader is looked for at once, every OPT_LOADER.pollMs (no blind 3 s wait, 2026-11-01) */
async function loaderPoll() {
  const M = await import("./fm1ota_optimist.js");
  const img = new Uint8Array(0x2000).map((_, k) => (7 * k) % 256), dev = new FakeFM1(img, { fast: true }), t = {};   /* (fast: the loader's first step comes at once) */
  const got = await new OptimistUpdater(dev.access).install(img, "FM-1_900", (k) => { t[k] = t[k] || Date.now(); });
  ok(got === "FM-1_900" && t.checking - t.loader < 1000 && M.OPT_LOADER.pollMs === 200 && M.OPT_LOADER.waitMs === 33000,
    `after step 1 the loader is looked for at once, every 200 ms (its first step ${t.checking - t.loader} ms after; fm1base waited 3 s blind)`);
}

/* step 2 of a fast install: the bar moves while the loader checks what is on the FM-1 (its 0x32 frames, else an estimate by
   time behind it), then the first read's address at once, then the write; never back (installer.js progressOf's scale) */
async function checkBar() {
  const M = await import("./fm1ota_optimist.js");
  const img = Uint8Array.from({ length: 0x10000 }, (_, i) => (i * 5) & 0xFF), n = img.length / 4096;
  const fr = (body) => [0xF0, ...otaPack7([0, 0x59, 0x32, 4, 0, 0, ...body, ~body.reduce((x, y) => x + y, 0) & 0xFF]), 0xF7];
  ok(JSON.stringify(M.optParseCheck(fr([3, 0, 16, 0]))) === '{"checked":3,"total":16}' && M.optParseCheck(fr([17, 0, 16, 0])) === null
     && M.optParseCheck(OPT_FAST_HELLO) === null, "check bar: the 0x32 frame [checked, total] read (fm1_install.py parse_check); others not");
  const saved = { ...M.OPT_CHECK };
  Object.assign(M.OPT_CHECK, { framesMs: 150, tickMs: 20, sectorMs: 60 });
  const run = async (checkFrames) => {
    const dev = new FakeFM1(img, { identity: "ota-FM-1_900", name: "Felucca Update", fast: true, checkFrames, checkTime: 30, finalIdentity: "FM-1_900" });
    for (let k = 0; k < 10; k++) dev.written.add(k * 4096);           /* 10 sectors right already: the first read is sector 10 */
    const up = new OptimistUpdater(dev.access), seen = [];
    let pct = 0;
    await up.resume(img, (k, a) => { const r = INST.progressOf(k, a, up.lastAddr, img.length, pct); pct = r.pct; seen.push([k, pct]); }, "FM-1_900");
    return { dev, seen, checking: seen.filter(([k]) => k === "checking").map(([, p]) => p), bars: seen.filter(([k]) => k === "checking" || k === "write").map(([, p]) => p) };
  };
  const firstReal = 15 + (10 * 4096 / img.length) * 80;
  let r = await run(true);
  const firstWrite = r.seen.find(([k]) => k === "write");
  ok(r.dev.checkSeen.length && r.checking.length > 3 && r.bars.every((v, i) => !i || v >= r.bars[i - 1]) && r.checking.at(-1) >= firstReal - 8,
    `check bar, a loader with 0x32 frames: the bar moves while it checks (${r.checking.map(Math.round).join(" ")}), never back`);
  ok(firstWrite && firstWrite[1] >= firstReal && r.bars.at(-1) >= 90 && !r.dev.bad, `... at the first read (sector 10 of ${n}) the bar is there at once (${Math.round(firstWrite?.[1])}), then the write`);
  r = await run(false);
  ok(!r.dev.checkSeen.length && r.checking.length > 3 && r.bars.every((v, i) => !i || v >= r.bars[i - 1]) && Math.max(...r.checking) < firstReal,
    `check bar, an older loader (no frames): an estimate by time moves (${r.checking.map(Math.round).join(" ")}), behind the loader, never back`);
  Object.assign(M.OPT_CHECK, saved);
}

/* ------------------------------------------- the installer module (site/installer/installer.js) --- */
async function installerModule() {
  const T = INST.TEXT;
  const d = (text) => INST.describeIdentity({ text, model: text.split("_")[0], version: 0 });
  ok(d("FM-1_015") === "the official firmware V15 (FM-1_015)" && d("FM-1_720") === "Optimist (FM-1_720)" && d("FM-1_000") === "Optimist in USB rescue (FM-1_000)"
    && d("FM-1_905") === "SLOOP, Felucca or X0X (FM-1_905)" && d("ota-FM-1_720") === "in update mode (ota-FM-1_720)" && d("FM-1_050") === "another firmware (FM-1_050)",
    "installer: an identity in words (official V15, Optimist, USB rescue, SLOOP / Felucca, update mode, another)");
  const raw = fakePackage("FM-1_720");
  const sha = createHash("sha256").update(raw).digest("hex");
  const p = await INST.checkPackage(raw, { product: "FM-1_720", sha256: sha });
  ok(p.product === "FM-1_720" && p.sha256 === sha && !p.stock && p.image.length === raw.length - 20, "installer: checkPackage: the site's package (identity, sha256, the image)");
  const code = (pr) => pr.then(() => "none", (e) => e.code);
  ok(await code(INST.checkPackage(raw, { product: "FM-1_720", sha256: "0".repeat(64) })) === "badpkg"
    && await code(INST.checkPackage(raw, { product: "FM-1_721", sha256: sha })) === "badpkg",
    "installer: checkPackage: a download that is not the site's (checksum, identity) is refused");
  const hurt = (at) => { const b = fakePackage("FM-1_905"); b[at] ^= 0x01; return b; };
  ok(await code(INST.checkPackage(fakePackage("FM-1_905"))) === "none" && await code(INST.checkPackage(hurt(0x10))) === "damaged"
    && await code(INST.checkPackage(hurt(0x2000))) === "damaged" && await code(INST.checkPackage(hurt(0xF000))) === "damaged",
    "installer: checkPackage: a damaged package (header, flash.bin, ota.bin CRC-16s, fm1pkg.js checkUfw) refused before anything is sent");
  const own = await INST.checkPackage(fakePackage("FM-1_905"));
  const noLoader = fakePackage("FM-1_720");
  noLoader.fill(0, 0x1000, 0x1010);
  ok(own.product === "FM-1_905" && await code(INST.checkPackage(fakePackage("FM-1_015"))) === "notours" && await code(INST.checkPackage(noLoader)) === "noloaderpkg"
    && await code(INST.checkPackage(new Uint8Array(100))) === "notours",
    "installer: checkPackage: a file of yours: Optimist / SLOOP packages with the loader; nothing else (not the stock identity, no loader, too short)");
  const fm1b = [];
  for (const id of ["FM-1_7900", "FM-1_79000300", "FM-1_70900", "FM-1_709000400"]) fm1b.push((await INST.checkPackage(fakePackage(id))).product === id);
  ok(fm1b.every(Boolean) && await code(INST.checkPackage(fakePackage("FM-1_79012"))) === "notours",
    "installer: checkPackage: a cloud build or a release on fm1-base (FM-1_7900, FM-1_709..) is taken (issue 259: every cloud build was refused)");
  let prev = 0;
  const seq = [["start"], ["verify", 10], ["verify", 74], ["loader"], ["write", 1, 0], ["write", 9, 0x8000], ["write", 2, 0x100], ["write", 99, 0xFE00], ["reboot"], ["done"]]
    .map(([k, a, addr]) => (prev = INST.progressOf(k, a, addr, 0x10000, prev).pct));
  const phases = ["start", "verify", "loader", "write", "reboot", "done"].map((k) => INST.progressOf(k, 1, 0, 0x10000, 0).phase);
  ok(seq.every((v, i) => i === 0 || v >= seq[i - 1]) && seq[2] === 10 && seq.at(-1) === 100 && seq[7] === 95 && JSON.stringify(phases) === "[0,0,1,2,3,4]",
    `installer: the bar only goes forward, the write fills 15-95 by address (${seq.join(" ")})`);
  const codes = ["notfound", "model", "stopped", "noloader", "lost", "noreturn", "mismatch", "badreq", "foreign", "denied", "badpkg", "notours", "noloaderpkg", "open", "bootrefused", "resbad", "cancelled", "unexpected"];
  const ota = readFileSync(join(HERE, "fm1base", "fm1ota.js"), "utf8") + readFileSync(join(HERE, "fm1ota_optimist.js"), "utf8").replaceAll("optFail(", "fail(");
  const thrown = [...new Set([...ota.matchAll(/fail\("(\w+)"/g), ...ota.matchAll(/fail\(s\d?\.lost \? "(\w+)" : "(\w+)"/g)].flatMap((m) => m.slice(1)).filter(Boolean))];
  ok(thrown.length >= 8 && thrown.every((c) => codes.includes(c)) && codes.every((c) => typeof T[c] === "string" && !INST.errorText({ code: c }).startsWith(T.error)),
    `installer: every error fm1ota.js throws has its own message (${thrown.join(" ")})`);
  ok(INST.errorText({ code: "mismatch", detail: "FM-1_000" }) === T.rescueBack && INST.errorText({ code: "mismatch", detail: "FM-1_905" }).endsWith("FM-1_905")
    && INST.errorText(new Error("x")) === T.error + "x", "installer: back in USB rescue after a write is said plainly; an unknown error keeps its message");
  /* the texts: what the docs say (the site's "Your first install" in site/site_about.py, the site's manual, site/manual/getting-back.html; the firmware) */
  const about = readFileSync(join(HERE, "site_about.py"), "utf8"), man = readFileSync(join(HERE, "manual/getting-back.html"), "utf8");
  const rec = readFileSync(join(HERE, "../firmware/src/system/recovery.c"), "utf8"), guard = readFileSync(join(HERE, "../firmware/src/system/bootguard.h"), "utf8");
  ok(/hold <strong>OCT−<\/strong> alone while switching on \(<em>OPTIMIST USB RESCUE<\/em>\)/.test(man) && rec.includes('"OPTIMIST USB RESCUE"') && /\(buttons & 3u\) == 1u/.test(guard)
    && T.r2.includes("Hold OCT− alone while switching the FM-1 on") && T.r2.includes("OPTIMIST USB RESCUE") && T.notfoundHelp.some((l) => l.includes("hold OCT− alone")),
    "installer: USB rescue = OCT− alone at power-on, OPTIMIST USB RESCUE (site/manual/getting-back.html, recovery.c, bootguard.h)");
  ok(/#define BOOTGUARD_HOLD_MS 3000u/.test(guard) && /OCT− \+ OCT\+<\/strong> while switching on and keep them held for <strong>3 s<\/strong>/.test(man) && /3 seconds/.test(T.r3) && /UBOOT/.test(T.r3),
    "installer: UBOOT = OCT− + OCT+ held 3 s at power-on (bootguard.h, site/manual/getting-back.html)");
  ok(/an install writes only the firmware area/.test(about) && T.what.includes("An install writes only the firmware area") && /Back up first/.test(T.what)
    && /SLOOP 2\.7 data is kept/.test(about) && T.what.includes("SLOOP's data is kept") && !/minute|seconds? to install/i.test(Object.values(T).flat().join(" ")),
    "installer: what is kept is what the site's first install says (only the firmware area written; back up; SLOOP 2.7 kept); no timing promised");
  ok(/Safari and the browsers on iPhone and iPad do not have Web MIDI/.test(T.nomidi) && /Chrome or Edge/.test(T.connectHow), "installer: Chrome or Edge; no Web MIDI on Safari, iPhone, iPad, said plainly");
  /* the page and the style */
  const page = readFileSync(join(HERE, "installer", "index.html"), "utf8"), css = readFileSync(join(HERE, "installer", "installer.css"), "utf8");
  ok(["/*OPTIMIST-CSS*/", "<!--OPTIMIST-HEADER-->", "/*INSTALLER*/", "/*META*/"].every((m) => page.split(m).length === 2) && /mountInstaller\(document\.getElementById\("installer"\), \{ \.\.\.site, heading: false \}\)/.test(page),
    "installer page: a thin wrapper (the shared style and header, the module, the site's packages)");
  ok(!/#[0-9a-f]{3,8}\b|rgba?\(|hsl/i.test(css.replace(/\/\*[\s\S]*?\*\//g, "")) && /var\(--(panel|off|line)\)/.test(css) && !/var\(--(on-track|t[1-4]|trk)\)/.test(css) && !/--t[1-4]/.test(readFileSync(join(HERE, "installer", "installer.js"), "utf8")) && !/\.tile|\.tiles/.test(css + page),
    "installer style: colours only from the shared tokens (no colour of its own), no SLOOP track colours, no SLOOP tiles");
  ok(/--accent: #da92cc/.test(readFileSync(join(HERE, "style", "optimist.css"), "utf8")) && !/--t[1-4]|--ok:/.test(readFileSync(join(HERE, "style", "optimist.css"), "utf8")),
    "web style: Optimist's part of the shared style is the accent alone (the one colour of every page; the rest are the shared tokens)");
  /* the site's packages by release (make_site.py: releases first, newest first, then the development build) */
  const pk = (release, date) => ({ title: "x", release, date });
  const rg = INST.releaseGroups([pk("v0.2", "2026-10-15T00:00:00Z"), pk("v0.2", "2026-10-15T00:00:00Z"), pk("v0.1", "2026-10-01T00:00:00Z"), pk("", ""), pk("", "")], "85258b5c1234");
  ok(rg.length === 3 && rg[0].key === "v0.2" && rg[0].label === "v0.2 \u00b7 2026-10-15" && JSON.stringify(rg[0].idx) === "[0,1]"
    && rg[1].key === "v0.1" && rg[2].key === "" && rg[2].label === "Development build (85258b5)" && JSON.stringify(rg[2].idx) === "[3,4]"
    && INST.releaseGroups([]).length === 0 && INST.releaseGroups([pk("", "")], "")[0].label === "Development build",
    "installer: the packages by release (each tag with its date, newest first; then the development build with its commit)");
  /* the cloud builds (the cloud-builds branch's index.json, tools/cloud_build.py shelf) */
  const cid = "e1fb1e6cc99a2056", cstem = `optimist-synth-${cid}`, csha = "1".repeat(40);
  const good = { id: cid, key: cid + "0".repeat(48), stem: cstem, name: "Synth", commit: "a".repeat(40), date: "2026-10-18T06:25:00Z", sha256: "e".repeat(64),
    sizes: { flash: 526224 }, fwsc: `${cstem}.fwsc`, ui: `${cstem}-ui.zip`, config: `${cstem}.config` };
  const other = { ...good, id: "abcd000000000000", stem: "optimist-x0x-drums-abcd000000000000", name: "x0x drums",
    fwsc: "optimist-x0x-drums-abcd000000000000.fwsc", config: "optimist-x0x-drums-abcd000000000000.config" };
  const cb = INST.cloudBuilds({ builds: [good, other, { ...good, stem: "../../x" }, { ...good, fwsc: "../a.fwsc" }, { ...good, sha256: "" }, null] });
  ok(cb.length === 2 && cb[0].flash === 526224 && cb[0].fwsc === `${cstem}.fwsc` && INST.cloudBuilds(null).length === 0,
    "installer: cloud builds: only well-formed entries of the index (stem, files, sha256), the flash size");
  const withSim = INST.cloudBuilds({ builds: [{ ...good, sim: `${cstem}.wasm` }, { ...other, sim: "../evil.wasm" }] });
  ok(withSim[0].sim === `${cstem}.wasm` && withSim[1].sim === null && cb[0].sim === null,
    "installer: cloud builds: a build's simulator only as <stem>.wasm (the Simulator tab's try it)");
  const calls = [];
  const fakeFetch = (routes) => async (url) => { calls.push(url); const r = routes[url];
    return r === undefined ? { ok: false, status: 404 } : { ok: true, status: 200, json: async () => r }; };
  const api = "https://api.github.com/repos/me/o/branches/cloud-builds";
  const lc = await INST.loadCloud("me/o", fakeFetch({ [api]: { commit: { sha: csha } }, [`https://raw.githubusercontent.com/me/o/${csha}/index.json`]: { builds: [good] } }));
  const none = await INST.loadCloud("me/o", fakeFetch({}));
  let limit = "";
  try { await INST.loadCloud("me/o", async () => ({ ok: false, status: 403 })); } catch (e) { limit = e.message; }
  ok(lc.sha === csha && lc.builds.length === 1 && calls.includes(`https://raw.githubusercontent.com/me/o/${csha}/index.json`)
    && none.builds.length === 0 && /limit/.test(limit) && INST.cloudFileUrl("me/o", csha, `${cstem}.fwsc`).endsWith(`/${csha}/${cstem}.fwsc`),
    "installer: cloud list: the branch's commit from the API, index.json and the files from raw by that commit; no branch = none; the rate limit said");
  const mod = readFileSync(join(HERE, "installer", "installer.js"), "utf8");
  ok(/export function mountInstaller\(container, opts = \{\}\)/.test(mod) && !/innerHTML/.test(mod) && !/confirm\(/.test(mod) && /showModal\(\)/.test(mod),
    "installer module: mountInstaller(container, opts); no innerHTML (the manifest's words stay text), a real dialog, not confirm()");
}

/* the Mirror tab (106 MIRROR, ED_MIRROR): the editor's decoder (mirrorFrame) gives the fixture's pixels from its frames (the iOS app's
   fixture, tests/mirror_test.c MIRROR_FIXTURE; the reference decoder tests/mirror_dec.h); the reply told from the pushes; the tab */
async function editorMirror() {
  const m = /const mir = \{[\s\S]*?\n\}\nfunction mirrorStart/.exec(html);
  ok(!!m, "mirror: the decoder in the page");
  if (!m) return;
  const src = m[0].replace(/\nfunction mirrorStart$/, "").replace("const mirrorOn", "var mirrorOn");
  const { mir, mirrorFrame } = new Function("requestAnimationFrame", "$", "dev", src + "\nreturn { mir, mirrorFrame };")(() => 0, () => null, null);
  mir.img = { data: new Uint8ClampedArray(240 * 240 * 4) };
  const fx = new URL("../ios/OptimistMirror/Tests/Fixtures/", import.meta.url);
  const sx = readFileSync(new URL("screen.sysex", fx)), px = readFileSync(new URL("screen.rgb565", fx));
  let start = -1, frames = 0, bad = 0, diff = 0;
  for (let i = 0; i < sx.length; i++) {
    if (sx[i] === 0xF0) start = i;
    if (sx[i] === 0xF7 && start >= 0) { frames++; if (!mirrorFrame(Array.from(sx.subarray(start + 5, i)))) bad++; start = -1; }
  }
  for (let k = 0; k < 240 * 240; k++) {
    const c = px[2 * k] | (px[2 * k + 1] << 8), d = mir.img.data;
    diff += d[4 * k] !== Math.round(((c >> 11) & 31) * 255 / 31) || d[4 * k + 1] !== Math.round(((c >> 5) & 63) * 255 / 63) || d[4 * k + 2] !== Math.round((c & 31) * 255 / 31);
  }
  ok(frames > 50 && !bad && !diff, `mirror: ${frames} frames decoded to the fixture's screen (${bad} bad, ${diff} pixels off)`);
  ok(!mirrorFrame([3, 0, 0]) && !mirrorFrame([1, 0, 0]), "mirror: an unknown op or a short BLIT refused");
  {   /* SUMS (opti_mirsum_1, ed_mirror_sum.h): the fixture's band hashes made here (the murmur3 finaliser written again), the
       picture compared: none differ; a pixel of band 3 changed: band 3 asked; a damaged SUMS ignored */
    const fm = (p, c) => { let h = ((p << 16) | c) >>> 0; h ^= h >>> 16; h = Math.imul(h, 0x85EBCA6B); h ^= h >>> 13; h = Math.imul(h, 0xC2B2AE35); return (h ^ (h >>> 16)) >>> 0; };
    const g = [7, 9, 127, 127, 127, 127, 3];
    for (let b = 0; b < 30; b++) {
      let h = 0;
      for (let k = b * 1920; k < (b + 1) * 1920; k++) h = (h + fm(k, px[2 * k] | (px[2 * k + 1] << 8))) >>> 0;
      g.push(h & 127, (h >>> 7) & 127, (h >>> 14) & 127);
    }
    let x = 0, y = 0;
    for (const b of [0x7D, 0x46, 0x4C, 106, ...g]) { x += b; y += x; }
    const sums = [...g, x & 127, y & 127];
    mir.haveSeq = true; mir.seq = 9; mir.broken = false; mir.fixLo = -1; mir.bands = 0;
    const same = mirrorFrame(sums) && mir.bands === 0;
    mir.fb[3 * 1920 + 77] ^= 1;
    mirrorFrame(sums);
    const one = mir.bands === 8;
    mir.bands = 0;
    const bad = sums.slice(); bad[20] ^= 1; mirrorFrame(bad);
    mir.fb[3 * 1920 + 77] ^= 1;
    ok(same && one && mir.bands === 0 && /opti\("mirsum"\) && \(mir\.bands/.test(html), "mirror: SUMS (opti_mirsum_1): the fixture's bands match, a changed pixel's band asked again, a damaged SUMS ignored");
  }
  {   /* checked frames (106 bit 3; ed_mirror_enc.h ops 8..10, 2026-11-01): the fixture's pushes as the firmware sends them checked */
    const pushes = [];
    for (let i = 0, st = -1; i < sx.length; i++) {
      if (sx[i] === 0xF0) st = i;
      if (sx[i] === 0xF7 && st >= 0) { pushes.push(Array.from(sx.subarray(st + 5, i))); st = -1; }
    }
    let seq = 0;
    const chk = pushes.map((a) => {
      if (a[0] > 2 || (a.length === 6 && a[0] <= 1 && a[1] >= 1)) return a;
      const g = [a[0] + 8, ...a.slice(1), seq];
      seq = (seq + 1) & 127;
      let x = 0, y = 0;
      for (const b of [0x7D, 0x46, 0x4C, 106, ...g]) { x += b; y += x; }
      return [...g, x & 127, y & 127];
    });
    mir.img.data.fill(0); mir.haveSeq = false; mir.broken = false; mir.lost = 0;
    let cbad = 0, cdiff = 0;
    for (const a of chk) if (!mirrorFrame(a)) cbad++;
    for (let k = 0; k < 240 * 240; k++) {
      const c = px[2 * k] | (px[2 * k + 1] << 8), d = mir.img.data;
      cdiff += d[4 * k] !== Math.round(((c >> 11) & 31) * 255 / 31) || d[4 * k + 1] !== Math.round(((c >> 5) & 63) * 255 / 63) || d[4 * k + 2] !== Math.round((c & 31) * 255 / 31);
    }
    ok(!cbad && !cdiff && mir.lost === 0, `mirror: checked frames decoded to the fixture's screen (${cbad} bad, ${cdiff} pixels off)`);
    const k = chk.findIndex((a, i) => a[0] === 9 && chk[i + 1] && chk[i + 1][0] === 10 && a.length > 40);
    const zeroed = chk[k].slice(); for (let i = 15; i < 25; i++) zeroed[i] = 0;
    const before = Uint8ClampedArray.from(mir.img.data), l0 = mir.lost;
    ok(k >= 0 && !mirrorFrame(zeroed) && !mirrorFrame(chk[k + 1]) && mir.lost > l0 && mir.img.data.every((v, i) => v === before[i]),
      "mirror: a checked BLIT with bytes zeroed dropped, its MORE after it dropped too, nothing drawn (the whole panel asked again)");
    mir.haveSeq = false; mir.broken = false;
    ok(mirrorFrame(chk[k]) && mirrorFrame(chk[k + 1]), "mirror: ... the same frames whole drawn");
    mir.haveSeq = false; mir.broken = false; mir.fixLo = -1;
    chk.slice(0, k).forEach((a) => mirrorFrame(a));
    const sq = (a) => a[a.length - 3];
    ok(!mirrorFrame(chk[k + 1]) && mir.fixLo === sq(chk[k]) && mir.fixHi === sq(chk[k + 1]) && !mirrorFrame(chk[k + 1]),
      "mirror: a lost BLIT and its MORE dropped: their seqs kept to ask for (106 bit 4); the MORE again ignored");
  }
  {   /* the AA token (opti_miraa_1): 10 pages captured from the FM-1 (fm1-base's anti-aliased text) and the same writes with the
         token (tests/mirror_pages_test.c, the firmware's encoder): the same pixels page by page; asked only when INFO lists it */
    const pages = (name) => {
      const b = readFileSync(new URL(name, fx)), shots = [];
      mir.img.data.fill(0); mir.haveSeq = false; mir.broken = false;
      let st = -1, nbad = 0;
      for (let i = 0; i < b.length; i++) {
        if (b[i] === 0xF0) st = i;
        if (b[i] !== 0xF7 || st < 0) continue;
        const a = Array.from(b.subarray(st + 5, i));
        if (a[0] === 0 && a.slice(1, 9).join() === "0,0,0,0,112,1,112,1" && st > 0) shots.push(Uint8ClampedArray.from(mir.img.data));
        if (!mirrorFrame(a)) nbad++;
        st = -1;
      }
      shots.push(Uint8ClampedArray.from(mir.img.data));
      return { shots, nbad, bytes: b.length };
    };
    const v2 = pages("mirror_pages.sysex"), aa = pages("mirror_pages_aa.sysex");
    const off = aa.shots.map((s, p) => v2.shots[p] ? s.reduce((n, v, k) => n + (v !== v2.shots[p][k]), 0) : -1);
    ok(v2.shots.length === 10 && aa.shots.length === 10 && !v2.nbad && !aa.nbad && off.every((d) => d === 0),
      `mirror: the AA token: 10 pages decoded to the same pixels as the FM-1's own frames (${v2.bytes} -> ${aa.bytes} B; ${aa.nbad} bad, values off ${off})`);
    ok(/if \(opti\("miraa"\)\) args\.push\(1\);/.test(html) && /miraa: 1, panelx/.test(html),
      "mirror: 106's last byte (the AA token) asked only when INFO lists opti_miraa_1");
  }
  ok(/f\.cmd === CMD\.MIRROR && !\(f\.a\.length === 6 && f\.a\[0\] <= 1 && f\.a\[1\] >= 1\)\) \{ this\.onMirror\(f\.a\)/.test(html) && /onMirror: \(a\) => mirrorFrame\(a\),/.test(html)
    && /MIRROR: 106/.test(html) && /id === 0x65 && n >= 1 && a\[r\.i\] >= 1\) o\.mirror/.test(html) && /dev\.info\.mirror\.v === MIRROR_V/.test(html)
    && /<button role="tab" data-tab="mirror"[^>]* hidden>/.test(html) && /b\.hidden = !mirrorOn\(\)/.test(html)
    && /:not\(\[data-tab=mirror\]\)/.test(html),
    "mirror: pushes routed apart from the reply, INFO tag 65, the tab (hidden unless built; offered on a backup-only firmware)");
  ok(/addEventListener\("dblclick", mirrorFull\)/.test(html) && /function mirrorFull\(\)/.test(html) && /#p-mirror:fullscreen \{/.test(html) && /const c = \$\("p-mirror"\)/.test(html) && /wakeLock\.request\("screen"\)/.test(html),
    "mirror: a double click on the screen: full screen and back, the phone kept awake meanwhile");
  /* the Mirror page's keys (108 PANEL, the app's PanelKeys.swift) and touch buttons (109 NAV, the app's NavState.swift) */
  const pk = (k, sh = false) => JSON.stringify(E.panelKey(k, sh));
  ok(pk("x") === '{"held":[0,0]}' && pk(" ") === '{"held":[0,10]}' && pk("ArrowLeft") === '{"held":[0,12]}' && pk("ArrowRight") === '{"held":[0,13]}'
    && pk("a") === '{"held":[1,0]}' && pk("K", true) === '{"held":[1,25]}' && pk("[") === '{"knob":[0,-1]}' && pk("8") === '{"knob":[6,1]}'
    && pk("m") === "null" && pk("Enter") === "null" && E.panelKeyName("A") === E.panelKeyName("a"),
    "mirror: the computer keys: buttons by label, the note keys (Shift an octave up), knob pairs; others not the panel's");
  const nz = (str) => [...str].map((c) => c.charCodeAt(0)).concat(0);
  const st = E.navParse([0, 0, 1, 2, 1, 3, ...nz("A"), ...nz("DECAY"), ...nz("C"), 2, 1]);
  ok(st && !st.refused && st.screen === 1 && st.mode === 2 && st.row === 1 && JSON.stringify(st.rows) === '["A","DECAY","C"]' && st.track === 2
    && st.knobs.length === 4 && st.knobs[3].x === 180 && E.navKnobAt(st.knobs, 200, 40) === 3 && E.navKnobAt(st.knobs, 200, 100) === -1,
    "mirror: NAV STATE parsed: screen, family, cursor, rows, track, the 1x4 cards");
  const l3 = E.navParse([1, 1, 9, 127, 0, 0, 127, 3, 50, 20]);
  ok(l3 && l3.refused && l3.track === 127 && l3.knobs[2].y === 90 && l3.knobs[2].w === 240 && E.navParse([0, 0, 1, 2, 0, 1, 65]) === null
    && JSON.stringify(E.navTracksParse([4, 0, 3, ...nz("RET A"), ...nz("MASTER"), ...nz("T1")])) === '["RET A","MASTER","T1"]',
    "mirror: NAV: the four lines, a refusal, a short reply refused; TRACKS' names");
  ok(/tabMirror: "Mirror"/.test(html) && /RENAMED_TABS = \{ screen: "mirror" \}/.test(html) && /rq\(\[CMD\.PANEL, seq \? \[\.\.\.x, mnav\.seq\] : x\]/.test(html)
    && /case CMD\.PANEL: return a\[0\] === args\[0\] && \(args\.length < 4 \|\| a\[2\] === args\[3\]\)/.test(html) && /case CMD\.NAV: return a\[0\] === args\[0\]/.test(html)
    && /openPop\("sequence", st\.track - MNAV\.ROW_T1\)/.test(html) && /if \(tab === "mirror"\) nav = \{ \.\.\.nav, screen: "mirror" \}/.test(html),
    "mirror: the tab named Mirror (an old #screen opens it), PANEL and NAV replies matched, STEPS' piano roll over the mirrored screen");
  ok(/retries: seq \? 2 : 0/.test(html) && /if \(opti\("panelx"\) && mnav\.held\.size\) mirPress\(\[4, 0, 0\]\)/.test(html) && /panelx: 1 \}/.test(html),
    "mirror: with opti_panelx_1 a press carries a seq and is sent again when its answer is lost (done once); letting go is one request");
  /* the track bar: one rule for the app and the web (the shared cases in the app's Tests/Fixtures/nav_track_bar.json, its unit test reads the same) */
  const barCases = JSON.parse(readFileSync(join(HERE, "../ios/OptimistMirror/Tests/Fixtures/nav_track_bar.json"), "utf8")).cases;
  ok(barCases.every((c) => { const b = E.navBar(c.names); return JSON.stringify(b.lanes.map((i) => c.names[i])) === JSON.stringify(c.lanes) && JSON.stringify(b.bottom.map((i) => c.names[i])) === JSON.stringify(c.bottom); }),
    "mirror: the track bar: the lanes alone on line 1; line 2 T1 T2 T3 DR, RET A B C, MASTER (the same cases as the app's Nav.bar)");
  /* INFO over Bluetooth: replies an FM-1 sent there (the app's Tests/Fixtures/bt_info_frames.json, its BtInfoTests read the same): the
     whole one taken (opti_btproj_1 seen), a damaged one refused or taken only with the whole one's features; asked before the mirror */
  const bi = JSON.parse(readFileSync(join(HERE, "../ios/OptimistMirror/Tests/Fixtures/bt_info_frames.json"), "utf8"));
  const biParse = (hex) => E.parse[E.CMD.INFO](Array.from(Buffer.from(hex, "hex")).slice(5, -1));
  const biWhole = biParse(bi.whole[0]), biBad = bi.damaged.map(biParse);
  ok(html.includes('nodevicebt: "No FM-1 found over Bluetooth. Is SYSTEM > BT MIDI on, and the FM-1 close by?"'),
   "editor: the no-FM-1-over-Bluetooth line is the Mirror app's (BluetoothState.swift, BtAdvice.noFM1): same words");
ok(E.btInfoOk(biWhole) && biWhole.opti.opti_btproj === 1 && biWhole.opti.opti_mirror === 2
    && biBad.every((i) => !E.btInfoOk(i) || JSON.stringify(i.opti) === JSON.stringify(biWhole.opti)) && biBad.filter((i) => !E.btInfoOk(i)).length > biBad.length / 2,
    "bluetooth: a whole INFO taken (opti_btproj_1), a damaged one (bytes zeroed or lost while the screen streams) refused, as the app");
  ok(/for \(let k = 0; k < BT_INFO_TRIES && !btInfoOk\(info\); k\+\+\)/.test(html), "bluetooth: loadBt asks INFO again until a whole one comes (BT_INFO_TRIES)");
  /* the greyed-out buttons and the one screen size (the user, 2026-10-29): the lanes' buttons are always built (the kit's names, else the
     default lanes'), disabled off the drum track; the screen is sized as if their rows were there, with or without them */
  const mr = /function mirRender\(force = false\) \{[\s\S]*?\n\}\n/.exec(html)[0];
  ok(/dim: !lanes/.test(mr) && /laneNames = n > MNAV\.DRUM_ROW \+ 1 \? mnav\.tracks\.slice\(MNAV\.DRUM_ROW \+ 1\) : DRUM_LANES\.map/.test(mr) && !/\.\.\.\(lanes \?/.test(mr)
    && /disabled: dim/.test(/function mirButton[\s\S]*?\n\}/.exec(html)[0]) && /\.mirb:disabled \{ opacity/.test(html) && /disabled: !onTrack/.test(mr) && /dim: dimT/.test(mr),
    "mirror: the lanes' buttons always built (the kit's names, else the default lanes'), disabled and dimmed off the drum track; the tracks too with no track; the favourite on a track");
  ok(!/classList\.toggle\("lanes"/.test(html) && !/\.mirwrap\.lanes/.test(html) && /\.mirlanes \{ min-height: 68px; \}/.test(html) && !/\.mirlanes[^{]*\{[^}]*display: none/.test(html)
    && /\.mirwrap \{ --ms: calc\(100vh - var\(--menubar-h, 48px\) - 210px\)/.test(html) && /#p-mirror:fullscreen \.mirwrap \{ --ms: calc\(100vh - 220px\)/.test(html),
    "mirror: the screen one size with or without the lanes (their rows always reserved, no .lanes class)");
}

/* every check in order; the synchronous ones too (awaiting undefined is harmless) */
const SUITE = [
  editorMock, editorMirror, editorLibrarian, editorFM6Engine, editorDX7, editorDX7Transfer,
  editorFM6Sysex, editorCZ, editorLive, editorTracks, editorMixer, editorTrackParam, editorV5,
  editorDrums, editorKitEditor, editorMixSends, editorPages, editorFxSlots, editorFxp,
  editorV13Optional, editorMacro, editorAuto, editorWifi, editorWifiUsb, editorV14, editorStepx, editorDaw, editorBackup,
  editorSnapshots, editorPatterns, editorV9, editorNoteEnds,
  editorTabs, editorKeys, editorSetGate, masterStrip, reverbType, midiSettings, editorUiPass,
  editorPianoRoll, editorIcons, editorParamHelp, samplesMatch, chopTests, packages, updater, dropped, checkBar, loaderPoll,
  installerModule,
];
for (const check of SUITE) await check();
/* the simulator's panel: a drawn button finds its firmware button by name (github issue 9: OCT+ drew as OCT-) */
{
  const names = ["OCT-", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"];
  ok(findButton(names, "OCT-") === 0 && findButton(names, "OCT−") === 0 && findButton(names, "OCT+") === 1,
    "sim: OCT- / OCT+ (and the drawn OCT−) find their own buttons, not both the first");
  ok(findButton(names, "PLAY") === 12 && findButton(names, "PLAY/STOP") === 12 && findButton(names, "NOPE") === -1,
    "sim: PLAY/STOP found by its 3-letter prefix; an unknown label is -1");
}
/* the simulator's builds: the latest release's first (make_site.py lists the releases first; built from the tag), main's
   development build named as such, a simulator alone by its title */
{
  const SIM = await import("./sim/sim.js");
  const src = readFileSync(join(HERE, "sim", "sim.js"), "utf8");
  ok(SIM.siteLabel({ release: "v0.2", title: "Synths", pkg: "x" }) === "v0.2 · Synths" && SIM.siteLabel({ release: "", title: "Synths", pkg: "x" }) === "main (development) · Synths"
    && SIM.siteLabel({ id: "local", title: "Local build: synth", sim: "x.wasm" }) === "Local build: synth"
    && /st\.choice \|\| \(packages\.length \? "site:0" : null\)/.test(src) && /\.\.\.\(p\.release \? \{ profile: p\.id \} : \{ flavour: p\.id \}\)/.test(src),
    "sim: the first site build is the default (the latest release's, listed first); main's labelled development; a release's Configuration opens its profile");
}
/* ===== the install's layout warning (site/install_route.js, the user 2026-10-31: "when we flash a different layout, we warn the
   user to backup their data first"): the same line as tools/flash_layout.py switch_warning for every pair of known ends ===== */
{
  const IR = await import("./install_route.js");
  const ends = IR.LAYOUT_ENDS.map((r) => r[0]);
  const want = JSON.parse(py(`import json, sys; sys.path.insert(0, "tools"); import flash_layout as L
e = list(L.known_ends()); print(json.dumps({f"{o}/{n}": L.switch_warning(None if o == -1 else o, n) for o in [-1, *e] for n in e}))`).toString());
  const got = {};
  for (const o of [-1, ...ends]) for (const n of ends) got[`${o}/${n}`] = IR.switchWarning(o === -1 ? null : o, n);
  ok(JSON.stringify(got) === JSON.stringify(want), "install: the layout warning is flash_layout.py's, every pair of ends and an unknown one");
  ok(IR.installedEndOf({ appEnd: 0xB5000, bits: [] }) === 0xB5000 && IR.installedEndOf(null) === null
     && IR.installedEndOf({ bits: new Array(70).fill(0) }) === 0x93000
     && IR.installedEndOf({ bits: Object.assign(new Array(70).fill(0), { [Math.floor(410 / 7)]: 2 ** (410 % 7) }) }) === null,
     "install: the installed layout from bk_caps: its app end; an older normal build by its LAYOUT bit off; else not known");
}
{
  /* which FM-1 (tools/fm1_install.py fm1_devices): one key per unit, Bluetooth and generic names left out */
  const IR = await import("./install_route.js");
  const d = IR.fm1Devices;
  ok(JSON.stringify(d(["FM1-A1B2", "FM1-A1B2 MIDI 2", "FM1-C3D4"])) === JSON.stringify(["FM1-A1B2", "FM1-C3D4"]), "pick: two units (several ports each) are two devices, by their FM1-XXXX");
  ok(d(["fm1-a1b2", "FM1-A1B2 Port 2"]).length === 1 && d(["FM1-A1B2", "Bluetooth FM1-A1B2"]).length === 1 && d(["FM1-A1B2", "FM1-A1B2 Bluetooth"]).length === 1, "pick: a Bluetooth port of the same unit counts as one");
  ok(d(["USB-MIDI", "composite", "Bluetooth FM1-C3D4", "IAC Driver Bus 1"]).length === 0 && d(["FM-1", "USB-MIDI"]).length === 1 && d(["Optimist"]).length === 1, "pick: generic names and Bluetooth alone are no FM-1; one FM-1 stays one");
  ok(d(["FM-1", "Optimist"]).length === 2 && IR.fm1Key("Felucca Update") === "Felucca Update" && IR.fm1Key("USB-MIDI") === "", "pick: without a token the port name is the key");
}
{
  /* a -5 from Optimist's updater (m-bootloader installed, an M-VAVE package): the installer falls back to download mode */
  const IR = await import("./install_route.js");
  const v15 = { kind: "v15" }, own = { kind: "optimist" };
  ok(IR.headRefused("optimist", v15, "noloader") && IR.headRefused("ambig000", { kind: "stock" }, "stopped") && !IR.headRefused("optimist", own, "noloader")
     && !IR.headRefused("felucca", v15, "noloader") && !IR.headRefused("optimist", v15, "lost"), "install: -5 from Optimist on an M-VAVE package is spotted, nothing else is");
  ok(/OCT- and OCT\+ for 5 s/.test(IR.refusedStep("a.fwsc")) && /REC/.test(IR.refusedStep()) && /M-Flasher/.test(IR.refusedStep()) && /-5/.test(IR.refusedStep()),
     "install: the -5 message gives the download-mode keys and M-Flasher");
}
{
  /* the running Optimist's word on its bootloader (INFO tag 0x68; tools/fm1_route.py boot_of_info): asked over the link the
     identity came on, Optimist's identities only; m-bootloader asked for is download mode with either bootloader there (an older one is updated) */
  const IR = await import("./install_route.js");
  const reply = (w) => [0xF0, 0x7D, 0x46, 0x4C, 1, ...Buffer.from("FELUCCA 0.2"), 0x66, 2, 0x61, 0x62, ...(w ? [0x68, 5 + w.length, ...Buffer.from("boot=" + w)] : []), 0xF7];
  ok(IR.bootOfInfo(reply("mboot")) === "mboot" && IR.bootOfInfo(reply("stock")) === "stock" && IR.bootOfInfo(reply("unknown")) === "unknown"
     && IR.bootOfInfo(reply(null)) === null && IR.bootOfInfo([0x68, 3, ...Buffer.from("boot=mboot")]) === null, "install: INFO tag 0x68 read, a wrong length or none: null");
  const link = (answer) => { const L = { sent: [], q: [], drain() { L.q.length = 0; }, send(b) { L.sent.push(b); if (answer) L.q.push(answer); return true; }, async read() { return L.q.shift() || null; } }; return L; };
  const a = link(reply("mboot")), b = link(reply("mboot")), c = link(reply(null));
  ok(await IR.askBoot(a, "FM-1_7900", 50) === "mboot" && a.sent.length === 1 && await IR.askBoot(b, "FM-1_905", 50) === null && b.sent.length === 0
     && await IR.askBoot(c, "FM-1_700", 50) === null, "install: an Optimist is asked (another firmware is not); an older Optimist: no word");
  const own = { kind: "optimist", flashLen: 0x93000, ownLoader: true };
  const there = IR.chooseRoute("optimist", own, "m-bootloader", "", IR.mbootPresentOf("mboot")), stock = IR.chooseRoute("optimist", own, "m-bootloader", "", IR.mbootPresentOf("stock"));
  ok(there.method === "download" && there.wantsMboot && stock.method === "download" && stock.wantsMboot && IR.chooseRoute("optimist", own, "keep", "", false).method === "loader",
     "install: m-bootloader asked for, one there or M-VAVE's: download mode, with the keep-the-bootloader update offered beside it");
  const said = IR.nextStep(there, "p.fwsc", "m-bootloader-9.9.boot"), plain = IR.nextStep({ ...there, wantsMboot: false }, "p.fwsc", "m-bootloader-9.9.boot");
  ok(/p\.fwsc --install-mboot/.test(said) && /bootloader --file m-bootloader-9\.9\.boot/.test(said) && !/--install-mboot|--file/.test(plain),
     "install: m-bootloader asked for: the steps install it, from the page's own file; else they do not name it");
  ok(IR.bootloaderChoice("m-bootloader", false).choice === "keep" && IR.bootloaderChoice("m-bootloader", true).choice === "m-bootloader"
     && IR.chooseRoute("optimist", own, IR.bootloaderChoice("m-bootloader", false).choice, "FM-1_700", null).method === "loader"
     && IR.chooseRoute("optimist", own, IR.bootloaderChoice("m-bootloader", false).choice, "FM-1_700", IR.mbootPresentOf("stock")).method === "loader",
     "install: BOOTLOADER=1 and no token or boot=stock: USB-MIDI; only the explicit m-bootloader is download mode");
}
{
  /* the MEMORY layouts (bk_caps' app end and projects bytes; USR capacity 0 = the slot is gone): 0 slots / 4 projects and 2 slots / 16 projects */
  const lay = async (caps) => { const r = attachMock({ caps }); const L = await E.bkListAll(r.rq); const sm = E.parse[E.CMD.SMP_INFO](await r.rq(E.req.smpInfo())); r.teardown(); return { L, sm }; };
  const a = await lay({ appEnd: 0xB5000, projects: 4, usrCap: [0, 0, 0] });
  ok(a.L.caps.projects === 4 && a.L.caps.appEnd === 0xB5000 && a.L.caps.usrCap.every((v) => v === 0), "layout 0 slots / 4 projects: bk_caps' projects, app end and slot capacities read");
  const b = await lay({ appEnd: 0x93000, projects: 16, usrCap: [81920, 81920, 65536] });
  ok(b.L.caps.projects === 16 && b.L.caps.appEnd === 0x93000 && b.L.caps.usrCap.every((v) => v > 0), "layout 2 slots / 16 projects: read");
  const c = await lay({});
  ok(c.L.caps.projects === undefined && c.L.caps.appEnd === undefined, "an older firmware (no MEMORY bytes): projects not reported (the page keeps 16)");
  ok(/const pjCount = \(\) => \(dev && dev\.bk && dev\.bk\.caps && dev\.bk\.caps\.projects != null \? Math\.min\(16, dev\.bk\.caps\.projects\) : 16\)/.test(html)
    && /Array\.from\(\{ length: n \}, \(_, p\) =>/.test(html), "projects: the page lists as many as bk_caps says, 16 without");
  ok(/b\.hidden = !dev\.smp\.has\[k\]/.test(html) && /\.dest\.slots4 button\[hidden\]/.test(html), "samples: a slot with capacity 0 is hidden");
  const f = E.pjfPack({ slot: 1, family: "FUNB", name: "SONG 2", data: Uint8Array.from([1, 2, 3, 250]) });
  const u = E.pjfUnpack(f);
  ok(u.slot === 1 && u.family === "FUNB" && u.name === "SONG 2" && Array.from(u.data).join() === "1,2,3,250", "project file: pack and unpack round trip (.fm1proj)");
  const bad = (fn) => { try { fn(); return false; } catch (e) { return true; } };
  const g = Uint8Array.from(f); g[4] = 2;
  const h = Uint8Array.from(f); h[PJF_HEAD()] ^= 1;
  ok(bad(() => E.pjfUnpack(g)) && bad(() => E.pjfUnpack(h)) && bad(() => E.pjfUnpack(f.slice(0, f.length - 1))) && bad(() => E.pjfUnpack(Uint8Array.from([1, 2, 3]))), "project file: another format version, a damaged, cut or foreign file is refused");
  function PJF_HEAD() { return E.PJF.HEAD; }
  {
    const L = E.pjLibMake(E.pjLibMem());
    const a = await L.add({ slot: 0, family: "FUNB", name: "SONG A", data: Uint8Array.from([1, 2, 3]) }, 1000);
    const b = await L.add({ slot: 1, family: "FUNB", name: "SONG A", data: Uint8Array.from([9]) }, 2000);
    let l = await L.list();
    ok(l.length === 2 && l[0].id === b && l[1].id === a && l[0].date === 2000 && l[1].size === E.PJF.HEAD + 3 + 4, "project library: add keeps same-named projects apart, newest first, with date and size");
    ok(Array.from((await L.read(a)).data).join() === "1,2,3", "project library: read gives the project back");
    await L.rename(a, "LIVE");
    ok((await L.list()).some((e) => e.id === a && e.name === "LIVE") && (await L.read(a)).name === "LIVE", "project library: rename changes the list and the file's own name");
    const c = await L.addFile(E.pjfPack({ slot: 2, family: "FUNB", name: "FROM FILE", data: Uint8Array.from([5]) }));
    let refused = false; try { await L.addFile(Uint8Array.from([1, 2, 3])); } catch (e) { refused = true; }
    ok(refused && (await L.list()).length === 3 && (await L.read(c)).name === "FROM FILE", "project library: add from file takes a project file and refuses another");
    await L.del(b);
    ok((await L.list()).length === 2, "project library: delete");
    const order = [];
    await E.pjSwap(async () => { order.push("save"); }, async () => { order.push("load"); });
    let loaded = false; try { await E.pjSwap(async () => { throw new Error("x"); }, async () => { loaded = true; }); } catch (e) { /* expected */ }
    ok(order.join() === "save,load" && !loaded, "project library: a swap saves the slot first and never loads after a failed save");
  }
}
const verdict = failed === 0 ? "web tests passed" : `WEB TESTS FAILED (${failed})`;
console.log(verdict);
process.exit(failed === 0 ? 0 : 1);
