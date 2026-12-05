#!/usr/bin/env python3
"""Build a Finnish channel plan for a UV-K5 running HENE_1.0: OH simplex
around the calling channels plus the FM repeaters on air in an
automatic.sral.fi JSON export.

Usage (with a CHIRP checkout and its venv):
  CHIRP=~/chirp .venv/bin/python build_plug_fi.py base.raw stations.json out.img

base.raw is a raw 8 KB dump of the radio; its settings and calibration are
kept and all 200 channels are replaced. Writes out.img, a CHIRP image to
open with uvk5_hene.py loaded and upload to the radio, and out.csv, the
same channels for File → Import into any radio.
"""
import builtins
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.expanduser(os.environ.get("CHIRP", "chirp")))
sys.path.insert(0, HERE)

builtins._ = lambda s: s  # gettext, normally set up by the CHIRP UI

from chirp import chirp_common, memmap  # noqa: E402
from chirp.drivers import generic_csv  # noqa: E402
import uvk5_hene as k  # noqa: E402

HIGH = k.egz.UVK5_POWER_LEVELS[2]


def memory(freq_hz, name):
    m = chirp_common.Memory()
    m.freq = freq_hz
    m.name = name
    m.mode = "FM"
    m.power = HIGH
    m.comment = ""
    return m


def simplex_plan():
    plan = []
    for prefix, base_khz, start in (("V", 145000, 145450),
                                    ("U", 430000, 433450)):
        for i in range(5):
            f = start + 25 * i
            name = "%s%i" % (prefix, (f - base_khz) * 10 // 125)
            if i == 2:
                name += " CALL"
            plan.append(memory(f * 1000, name))
    return plan


def repeaters(path):
    stations = json.load(open(path, encoding="utf-8"))["stations"]
    out = []
    for st in stations:
        if (st["station_type"] != 1 or st["status"] != "QRV"
                or "FM" not in st["radio_modes"]):
            continue
        freq = chirp_common.parse_freq(st["tx_freq"])
        if not (144e6 <= freq < 146e6 or 430e6 <= freq < 440e6):
            continue
        shift = float(st["rep_shift"])
        access = {a["type_code"]: a["code_value"]
                  for a in st["repeater_access"]}
        m = memory(freq, st["callsign"][:10])
        m.duplex = "-" if shift < 0 else "+"
        m.offset = int(round(abs(shift) * 1e6))
        if "CTCSS" in access:
            m.tmode = "Tone"
            m.rtone = float(access["CTCSS"])
        m.comment = "%s %s%s" % (st["qth_city"], st["channel_number"] or "",
                                 " 1750" if "TONE" in access else "")
        out.append(m)
    # A repeater can be listed twice (e.g. FM and DMR); keep the toned entry
    out.sort(key=lambda m: (m.freq > 300e6, m.name, m.freq, m.tmode == ""))
    return [m for i, m in enumerate(out)
            if not i or (m.name, m.freq) != (out[i - 1].name, out[i - 1].freq)]


def main():
    base, jsonpath, outpath = sys.argv[1:4]
    raw = open(base, "rb").read()[:0x2000]
    radio = k.UVK5RadioHENE(memmap.MemoryMapBytes(raw))
    radio.metadata = {"uvk5_firmware": " HENE_1.0"}

    for n in range(1, 201):
        radio.set_memory(chirp_common.Memory(n, empty=True))

    simplex = simplex_plan()
    plan = simplex + repeaters(jsonpath)
    assert len(plan) <= 200, len(plan)
    # simplex in scan list 1, repeaters in scan list 2
    scanlist = ["1" if i < len(simplex) else "2" for i in range(len(plan))]
    for n, m in enumerate(plan, 1):
        m.number = n
        msgs = radio.validate_memory(m)
        if msgs:
            sys.exit("%s: %s" % (m.name, msgs))
        radio.set_memory(m)
        _att = radio._memobj.channel_attributes[n - 1]
        _att.is_scanlist1 = scanlist[n - 1] == "1"
        _att.is_scanlist2 = scanlist[n - 1] == "2"

    # VFO A on the 2m calling channel, VFO B on the 70cm one, both in
    # channel mode
    _mem = radio._memobj
    _mem.ScreenChannel_A = _mem.MrChannel_A = 2
    _mem.ScreenChannel_B = _mem.MrChannel_B = 7
    _mem.TX_VFO = 0

    radio.save_mmap(outpath)

    csv = generic_csv.CSVRadio(None)
    csv.erase_memory(0)
    for n in range(1, len(plan) + 1):
        m = radio.get_memory(n)
        m.comment = plan[n - 1].comment  # the UV-K5 has no comment field
        csv.set_memory(m)
    csv.save(os.path.splitext(outpath)[0] + ".csv")

    for n in range(1, len(plan) + 1):
        m = radio.get_memory(n)
        tone = "%5.1f" % m.rtone if m.tmode == "Tone" else ""
        print("%3i %-10s %10.4f %s%-4s %-5s L%s %s" % (
            n, m.name, m.freq / 1e6, m.duplex or " ",
            "%.1f" % (m.offset / 1e6) if m.duplex else "",
            tone, scanlist[n - 1], plan[n - 1].comment))


main()
