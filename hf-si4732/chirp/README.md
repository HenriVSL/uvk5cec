# CHIRP driver for the HENE_1.0 firmware (Quansheng UV-K5 + SI4732)

`uvk5_hene.py` lets [CHIRP](https://chirpmyradio.com) program a Quansheng UV-K5 / UV-K5(8) / UV-5R Plus
running the **HENE_1.0** firmware (KD8CEC CEC 0.51HF fork with the SI4732-A10 HF receiver mod).

HENE keeps the egzumer EEPROM layout, so the driver builds on CHIRP's egzumer UV-K5 driver and adds:

- Detection: the radio answers ` HENE_1.0`; CHIRP picks this driver automatically, or choose
  vendor **Quansheng**, model **UV-K5**, variant **HENE**.
- An **HF receiver (SI4732)** settings page: power on into HF, mode, FM and AM/SSB frequency, AGC,
  SSB and AM filters, Line NR, AM and SSB steps, soft mute, AVC, seek level, CW tone, HF dual watch
  and its volume.
- CW channels: mode **CW**, plus a "CW variant" column for the firmware's CWF (FM with Morse keying)
  and CWN (CW receive only).
- Side key actions as HENE has them, including **HF radio (SI4732)**.
- Unlock settings with HENE's labels (Tx 200, Tx1270, Tx 900, Tx1260).
- Menu items HENE does not have (DTMF sending, power on message, roger, mic bar, ChDisp, ...) are hidden.

Upload writes 0x0000-0x1DFF: channels, settings, the HF block at 0x0F20 and the KD8CEC block at 0x1D50.
Calibration (0x1E00 and up) is only written when "Upload calibration" is ticked.

## Using it in CHIRP

1. In CHIRP: **Help → Developer Mode**, then restart CHIRP.
2. **File → Load Module…** and pick `uvk5_hene.py`. Do this again each time CHIRP starts.
3. Turn the radio on normally, then **Radio → Download from radio**.

Save a download of your radio before your first upload.

## Finnish channel plan

`HENE_finland.csv` is the plan ready to use: open your radio's download in CHIRP and
**File → Import** it (it works for any radio CHIRP supports).

`build_plug_fi.py` fills the 200 channels with OH simplex around the calling channels (145.500 and
433.500, scan list 1) and every FM repeater on air in an [automatic.sral.fi](https://automatic.sral.fi)
JSON export (scan list 2). VFO A starts on 145.500, VFO B on 433.500. Settings and calibration come from
a raw dump of the radio.

```sh
CHIRP=~/chirp ~/chirp/.venv/bin/python build_plug_fi.py radio.raw automatic_stations.json HENE_finland.img
```

It also writes `HENE_finland.csv`. Open the image in CHIRP (with the module loaded) and upload it.
Repeaters without CTCSS need the 1750 Hz burst: hold SIDE2 while transmitting.

## Tests

```sh
cp uvk5_hene.py ~/chirp/chirp/drivers/
cp Quansheng_UV-K5_HENE.img ~/chirp/tests/images/
cd ~/chirp && python -m pytest tests/test_drivers.py -k HENE
```
