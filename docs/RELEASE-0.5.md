# Optimist 0.5

## New

- **Launchpad X on the FM-1**: plug a Launchpad X into the USB port and it plays and edits the sequencer, no computer and no ESP32 needed.
  - Note mode with 4 tracks, the drum quadrant on the drum track, parts and lanes on the drum pads.
  - Step view follows the active section; the step mode follows the track.
  - Chords: hold a step, press keys, up to 4 notes.
  - Loop selector: the loop in steps, clips up to 64 steps, a block pad pages the 32-step window.
  - Record arms the FM-1's own record, Delete, Undo and Redo, grid speed, Mute and Solo scenes.
  - Pad messages show full screen on the FM-1.
- **USB port mode is automatic**: no SYSTEM > USB MODE / DEVICE rows.

## Changed

- Based on fm1-base upstream main (2026-12-01).
- The Launchpad repaints 32 lights a pass (16 before).

## Fixed

- A Launchpad write no longer flashes the FM-1 screen black.
- A step held 400 ms or more with no key no longer toggles the step.
- A step (note) mute on the Launchpad says nothing; lane and track mutes keep their message.
- No select-overlay glitch; the loop selector's lights match the loop.
- The editor's help texts no longer list the removed USB MODE / DEVICE rows.

## Before installing

Same as 0.4: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
