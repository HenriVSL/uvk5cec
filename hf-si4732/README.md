# HENE_1.0: Quansheng UV-K5 firmware with the SI4732 HF receiver

Firmware for the Quansheng UV-K5 / UV-K5(8) with the **SI4732-A10 HF receiver mod**, based on
KD8CEC's `CEC_0.51HF` (this folder of a fork of [phdlee/uvk5cec](https://github.com/phdlee/uvk5cec)).

* HF receiver driven by a setup menu: fill in the blanks frequency entry, AM filters, Line NR,
  seek, AVC, soft mute, SSB passband display, FINE tuning, boot straight into HF.
* Normal VHF/UHF side with a single VFO screen: big frequency, channel name, tones and offset, S meter.
* A [CHIRP driver](chirp/) with the HF settings on their own page, and a Finnish channel plan.

Running on three radios (bootloader 2.00.06, stock 8 KB EEPROM).

## Download

[Releases](https://github.com/HenriVSL/uvk5cec/releases):

| File | Use |
| --- | --- |
| `HENE_1.0.packed.bin` | Firmware for the usual UV-K5 flashers (web flasher, Quansheng updater) |
| `HENE_1.0.bin` | Raw firmware for k5prog |
| `uvk5_hene.py` | CHIRP driver (File → Load Module) |
| `HENE_finland.csv` | Finnish channel plan for CHIRP File → Import |

## Hardware note

Requires the SI4732-A10 hardware modification (BK1080 removed / replaced).  
See: http://www.hamskey.com/

## Flashing

1. Back up the radio first: in CHIRP download it and save the image (the backup holds the factory
   calibration), or `k5prog -r -f backup.raw` with the radio on normally.
2. Turn the radio off, hold PTT and turn it on: it is in flash mode (blank screen).
3. Flash `HENE_1.0.packed.bin` with a UV-K5 flasher, for example the
   [web flasher](https://egzumer.github.io/uvtools/) in Chrome/Edge. With
   [k5prog](https://github.com/sq5bpf/k5prog) on Linux:

   ```bash
   k5prog -Y -D -p /dev/ttyUSB0                          # only reads the bootloader version
   k5prog -F -YYY -b HENE_1.0.bin -p /dev/ttyUSB0        # flash
   ```

4. Turn the radio off and on.

Channels and settings stay: HENE uses the same EEPROM layout as the egzumer and CEC firmwares.

## Build

This tree reuses the parent `external/` directory. The firmware packer needs Python with `crcmod`
(`make MY_PYTHON=/path/to/venv/bin/python`). Output: `firmware.bin` (raw) and `firmware.packed.bin`.

### Windows (cmd)

```bat
mklink /J external ..\external
set PATH=C:\Program Files (x86)\GNU Arm Embedded Toolchain\10 2021.10\bin;%PATH%
set PATH=C:\Program Files (x86)\GnuWin32\bin;%PATH%
make
```

### Linux / macOS

```bash
ln -s ../external external
make
```

Builds are reproducible: the release binaries are `make` output of the tagged source.

## HENE_1.0 firmware : menu driven HF (based on KD8CEC CEC_0.51HF)

This fork replaces the "remember which key does what" HF controls with a setup menu
and on-screen key hints.

Features compiled out by default to make room in flash (set to 1 in the Makefile, or
`make ENABLE_xxx=1`, to bring one back):

| Option | Removes | Saves |
| --- | --- | --- |
| ENABLE_VOX | VOX | ~750 B |
| ENABLE_FLASHLIGHT | Flashlight | ~200 B |
| ENABLE_SCANNER | CTCSS/DCS code scanner (F+*, * in RxCTCS/RxDCS menu) and the F+4 frequency scanner. Channel/VFO scanning stays | ~2.9 KB |
| ENABLE_ROGER | Roger / MDC end of TX beep, Roger menu | ~360 B |
| ENABLE_WELCOME | Power on message / voltage screen, POnMsg menu | ~400 B |
| ENABLE_DTMF_TX | DTMF sending: PTT ID menu, DTMF input with *, keypad tones while transmitting. SIDE2 1750 Hz tone burst during TX stays | ~920 B |

### CHIRP

[`chirp/uvk5_hene.py`](chirp/) is a CHIRP driver for this firmware (Help → Developer Mode, then
File → Load Module). It detects HENE_1.0 and adds:

* an **HF receiver (SI4732)** page: boot into HF, mode, frequencies, AGC, filters, Line NR, steps,
  soft mute, AVC, seek level, CW tone, HF dual watch
* CW channels (CW, CWF, CWN), HENE's side key actions (including HF radio) and TX unlock labels
* hides normal menu items this firmware does not have

Finnish channel plan: [`chirp/HENE_finland.csv`](chirp/HENE_finland.csv) has OH simplex around 145.500 and
433.500 and the 79 FM repeaters on air (automatic.sral.fi, November 2026), with shift, CTCSS and the
town in the comment. Import it with File → Import. [`chirp/build_plug_fi.py`](chirp/) rebuilds it from a
newer automatic.sral.fi export. Details in [chirp/README.md](chirp/README.md).

### Normal (VHF/UHF) main screen

One VFO is shown, with the frequency in big digits in the middle of the screen:

```
[A] CH-012        [RX]  R  C  I II    VFO letter, channel or VFO, RX/TX, reverse, compander, scan lists
           OH2RAA                     channel name
      145.625 00                      frequency
   TSQL 103.5   -0.600                tones (T = TX, R = RX, TSQL = both) and TX offset
S9 ##########.... -73                 S meter while receiving, power bar while transmitting
FM  HIGH  WIDE     12.5K              modulation, power, bandwidth, step
```

* With dual watch on, the screen switches to the other VFO while it holds a signal, then back.
* VFO states (BUSY, TX DISABLE, ...) show as a box on the tone line.
* Too long tone/offset text (different TX and RX tones plus an offset) uses the small font.
* The ChDisp menu setting no longer changes the main screen: name and frequency are always shown.

### Getting into HF mode

* Normal menu, first item **HF Rx**: press MENU to start the HF receiver (MENU, MENU from the main screen).
* Normal menu **HFBoot** = ON: the radio powers on straight into HF. EXIT still returns to the normal radio.
* Side buttons (F1Shrt/F1Long/F2Shrt/F2Long/M Long) can be set to **HF RADIO**.
* F + 0 still works.

### HF main screen

| Key | Action |
| --- | --- |
| 0-9 | Frequency entry, fill in the blanks (below) |
| UP / DOWN | Tune by step (hold to repeat). SSB/CW at step FINE: tune by the Fine step (10-100 Hz) |
| * / SIDE1 | Step up / step down. SSB/CW steps: FINE, 1k ... 1000k |
| SIDE2 (lower) | Seek: short press up, hold down. Any key stops. AM and FM only (the chip can not seek SSB) |
| F | Mode picker: F/UP/DOWN choose, MENU or EXIT applies (no wait while choosing) |
| MENU | HF setup menu |
| EXIT | Back to the normal VHF/UHF radio |

Frequency entry fills in the blanks of `__.___` MHz and accepts by itself when the
last blank is filled: `14230` = 14.230, `07150` = 7.150, `00531` = 0.531 (MW).
`*` jumps past the point (`7*150`). F switches to the FM template `___._`
(`0945` = 94.5, `1011` = 101.1). MENU accepts early, EXIT deletes the last digit
(cancels when empty). HF frequencies typed while in FM switch to the band's usual mode.

Screen: status line has the band (20M HAM / 25M BC), step and AGC. In SSB/CW the
frequency is shown to 10 Hz (`14.229.88` = dial plus BFO fine tune) and the bottom
shows the filter passband next to the carrier, with the bandwidth.

### HF setup menu

UP/DOWN select, MENU edits (UP/DOWN or SIDE keys change the value live; the mode is
only switched when you confirm), MENU or EXIT finishes editing, 1-9 and 0 (= 10) jump to an item,
EXIT closes the menu. The bottom line explains the selected item.
AVC, Soft mute and Seek lvl are stored at EEPROM 0x0F28. FM broadcast uses 50 us
de-emphasis (`HF_FM_DEEMPHASIS` in cec_radio.c, 2 = 75 us for the Americas).

| Item | Values |
| --- | --- |
| Mode | FM, AM, LSB, USB, CW |
| Band | 20 HF bands, each remembers its last frequency; the band mode is applied when you finish editing |
| Step | 1, 5, 10, 50, 100, 500, 1000 kHz, plus FINE in SSB/CW |
| Seek | MENU seeks up from here (same as SIDE2) |
| AGC | AUTO, or ATT 0/1/5/15/26 (AGC off). Now applied in AM and FM too, not only SSB |
| Filter | AM: 1.0, 1.8, 2.0, 2.5, 3.0, 4.0, 6.0 kHz channel filter. SSB/CW: 1.2, 2.2, 3.0, 4.0, 0.5, 1.0 kHz. FM: automatic |
| AVC | Automatic volume control max gain: OFF (SSB off, AM 12 dB), 30, 50, 70, 90 dB. Default 90 (now also on in SSB) |
| Soft mute | Max attenuation of the hiss on weak signals: OFF, 8 (default), 16, 32 dB |
| Line NR | AM power line (mains hum/buzz) noise filter, OFF / ON |
| Seek lvl | Signal (RSSI) a seek stops on: 10-35 dBuV, default 20 |
| Fine step | 10, 25, 50, 100 Hz (UP/DOWN step at step FINE) |
| BFO tune | SSB/CW fine tune below 1 kHz (same as UP/DOWN at step FINE), folds into the dial at +-500 Hz |
| Boot HF | OFF / ON (same setting as HFBoot in the normal menu) |
| Exit HF | MENU leaves HF mode |
