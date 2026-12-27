# Optimist 0.7

## New

- **Four stereo tracks into the computer**, made for the Fades DJ app: 8 USB audio channels. The computer picks what each pair carries, the FM-1 follows its clock, and the open project can be kept and put back. Builder items, off by default, experimental: USB_AUDIO_8, USB_AUDIO_PC and PROJECT_PC (with BACKUP).
- **Wi-Fi remote** (builder item WIFI_REMOTE): works with USB plugged in too. SAVE on SYSTEM > WI-FI lets a device in.
- **Launchpad with a Digitone II**: scene 7 held + a track pad cues the Digitone's tracks, several at once. In Note mode, pads 1-8 trigger and 9-16 select. New track pad colours.

## Changed

- The compiler is pi32v2-llvm 23.1.8-4: smaller code, miscompile fixes.
- fm1-base's latest.

## Fixed

- USB audio no longer drops out for about 50 ms when the FM-1 saves while playing (LIVE_SAVE).
- Wi-Fi gets its address from slow routers (a Freebox) at once, not after minutes.

## Known

- With 8 channels, USB MIDI went silent once on one FM-1 while the audio went on (cause not found). Turning the FM-1 off and on brings it back.
- A click when the Launchpad switches between the FM-1 and the Digitone.

## Before installing

Same as 0.6: a package with a different memory layout than the one installed **erases** the projects in flash, autosave A and the FM6 voices. **Back up in the web editor first.**
