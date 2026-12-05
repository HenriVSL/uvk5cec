# Quansheng UV-K5 driver for the HENE_1.0 firmware
# (KD8CEC CEC 0.51HF fork with the SI4732 HF receiver mod)
#
# Built on CHIRP's egzumer UV-K5 driver: HENE keeps the egzumer EEPROM
# layout and adds the HF receiver settings at 0x0F20 and the KD8CEC block
# at 0x1D50.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.

import logging

from chirp import bitwise, directory
from chirp.drivers import uvk5, uvk5_egzumer as egz
from chirp.settings import RadioSetting, RadioSettingGroup, \
    RadioSettingValueBoolean, RadioSettingValueFloat, \
    RadioSettingValueInteger, RadioSettingValueList

LOG = logging.getLogger(__name__)

HF_FORMAT = """
#seekto 0xf20;
struct {
  ul16 fm_freq;
  ul16 am_freq;
  u8 agc_att:7,
     agc_off:1;
  u8 mode:4,
     ssb_filter:4;
  u8 am_filter:4,
     am_step:4;
  u8 unused:3,
     line_nr:1,
     ssb_step:4;
  u8 soft_mute;
  u8 avc;
  u8 seek_level;
} hf;

"""

CEC_FORMAT = """
#seekto 0x1d50;
struct {
  u8 live_seek;
  u8 cw_key_type;
  u8 cw_wpm;
  u8 cw_tone;
  u8 cw_tx_delay;
  u8 hf_boot;
  u8 hf_dual_vol;
  u8 hf_dual_watch;
} cec;

"""


def _build_format():
    fmt = egz.MEM_FORMAT
    for anchor, block in (("#seekto 0xf40;", HF_FORMAT),
                          ("struct {\n    struct {\n        #seekto 0x1E00;",
                           CEC_FORMAT)):
        if fmt.count(anchor) != 1:
            raise RuntimeError("uvk5_egzumer MEM_FORMAT changed, "
                               "cannot place %r" % anchor)
        fmt = fmt.replace(anchor, block + anchor)
    return fmt


MEM_FORMAT = _build_format()

# Side key actions, indexed by the firmware's ACTION_OPT_t values. The
# entries for features compiled out of HENE_1.0 are None.
KEYACTIONS = ["None", None, "TX power", "Monitor", "Scan", None, None, None,
              None, "Lock keypad", "Switch main VFO",
              "Switch frequency/memory mode", "Switch demodulation", None,
              "HF radio (SI4732)"]
KEYACTION_NAMES = ["key1_shortpress_action", "key1_longpress_action",
                   "key2_shortpress_action", "key2_longpress_action",
                   "keyM_longpress_action"]

# CEC modulations beyond FM, AM and SSB(USB)
MOD_CW, MOD_CWF, MOD_CWN = 3, 4, 5
CW_VARIANTS = ["Normal", "CWF: FM with Morse keying",
               "CWN: CW receive only"]

# Normal menu items HENE_1.0 does not have, or that do nothing there
HIDDEN = {"auto_keypad_lock", "mic_bar", "channel_display_mode",
          "welcome_mode", "logo1", "logo2", "roger_beep", "int_scren"}
HIDDEN_GROUPS = {"dtmf"}   # DTMF sending is compiled out

UNLOCK_LABELS = {
    "int_200tx": "TX 174-350 MHz (Tx 200)",
    "int_350tx": "TX 1270-1295 MHz (Tx1270)",
    "int_500tx": "TX 902-928 MHz (Tx 900)",
    "int_350en": "TX 1260-1300 MHz, also shows the 350-400 MHz band "
                 "(Tx1260)",
}

FLOCK_DEFAULT = "Default+ (137-174, 400-470 + Tx 200, Tx1270, Tx 900, Tx1260)"

# HF receiver (cec_radio.c)
HF_MODES = ["FM", "AM", "LSB", "USB", "CW"]
HF_SSB_FILTERS = ["1.2 kHz", "2.2 kHz", "3.0 kHz", "4.0 kHz", "0.5 kHz",
                  "1.0 kHz"]
HF_AM_FILTERS = ["1.0 kHz", "1.8 kHz", "2.0 kHz", "2.5 kHz", "3.0 kHz",
                 "4.0 kHz", "6.0 kHz"]
HF_STEPS = ["1 kHz", "5 kHz", "10 kHz", "50 kHz", "100 kHz", "500 kHz",
            "1000 kHz"]
HF_SSB_STEPS = HF_STEPS + ["Fine (BFO)"]
HF_AGC = ["Auto"] + ["ATT %i" % i for i in range(31)]
HF_SOFT_MUTE = ["Off", "8 dB", "16 dB", "32 dB"]
HF_AVC = ["12 dB (off in SSB)", "30 dB", "50 dB", "70 dB", "90 dB"]
HF_SEEK_LEVEL = ["%i dBuV" % i for i in (10, 15, 20, 25, 30, 35)]
CW_TONES = ["%i Hz" % (i * 10) for i in range(30, 121)]


def _index(value, options, default):
    value = int(value)
    return value if value < len(options) else default


@directory.register
@directory.detected_by(uvk5.UVK5Radio)
class UVK5RadioHENE(egz.UVK5RadioEgzumer):
    """Quansheng UV-K5 (HENE_1.0 HF firmware)"""
    VARIANT = "HENE"
    # also upload the KD8CEC block at 0x1D50 (HF boot, CW tone, HF dual watch)
    prog_size = 0x1E00

    @classmethod
    def k5_approve_firmware(cls, firmware):
        return firmware.strip().startswith("HENE_")

    def process_mmap(self):
        self._check_firmware_at_load()
        self._memobj = bitwise.parse(MEM_FORMAT, self._mmap)

    def get_features(self):
        rf = super().get_features()
        rf.valid_modes = ["FM", "NFM", "AM", "NAM", "USB", "CW"]
        return rf

    # ------------------------------------------------------------ memories

    def _get_mem_mode(self, _mem):
        mod = int(_mem.modulation)
        if mod == 2:
            return "USB"
        if mod in (MOD_CW, MOD_CWN):
            return "CW"
        if mod == MOD_CWF:
            mod = 0
        if mod > 1:
            LOG.error("Modulation %i unsupported", mod)
            mod = 0
        return ["FM", "NFM", "AM", "NAM"][mod * 2 + int(_mem.bandwidth)]

    def _set_mem_mode(self, _mem, mode):
        if mode == "CW":
            _mem.modulation = MOD_CW
            _mem.bandwidth = 1
        elif mode == "USB":
            _mem.modulation = 2
            _mem.bandwidth = 1
        else:
            idx = ["FM", "NFM", "AM", "NAM"].index(mode)
            _mem.modulation = idx // 2
            _mem.bandwidth = idx % 2

    def _channel_index(self, number):
        try:
            return self._get_specials()[number]
        except KeyError:
            return number - 1

    def get_memory(self, number):
        mem = super().get_memory(number)
        _mem = self._memobj.channel[self._channel_index(number)]
        variant = {MOD_CWF: 1, MOD_CWN: 2}.get(int(_mem.modulation), 0)
        val = RadioSettingValueList(CW_VARIANTS, current_index=variant)
        rs = RadioSetting("cw_variant", "CW variant (Demodu CWF/CWN)", val)
        rs.set_doc("CWF needs mode FM or NFM, CWN needs mode CW")
        mem.extra.append(rs)
        return mem

    def set_memory(self, mem):
        super().set_memory(mem)
        if mem.empty or "cw_variant" not in mem.extra:
            return
        _mem = self._memobj.channel[self._channel_index(mem.number)]
        variant = CW_VARIANTS.index(str(mem.extra["cw_variant"].value))
        if variant == 1 and mem.mode in ("FM", "NFM"):
            _mem.modulation = MOD_CWF
        elif variant == 2 and mem.mode == "CW":
            _mem.modulation = MOD_CWN

    # ------------------------------------------------------------ settings

    def _filter_group(self, group):
        """Rebuild @group in order: hide, relabel and replace HENE items"""
        elements = list(group)
        for element in elements:
            del group[element]
        for element in elements:
            name = element.get_name()
            if not isinstance(element, RadioSetting):
                self._filter_group(element)
            elif name in HIDDEN:
                continue
            elif name in UNLOCK_LABELS:
                element.set_shortname(UNLOCK_LABELS[name])
            elif name == "int_flock":
                options = [FLOCK_DEFAULT] + list(egz.FLOCK_LIST[1:])
                element = RadioSetting(
                    name, element.get_shortname(),
                    RadioSettingValueList(options,
                                          current_index=int(element.value)))
            elif name in KEYACTION_NAMES:
                current = _index(self._memobj[name], KEYACTIONS, 0)
                options = [a for a in KEYACTIONS if a]
                element = RadioSetting(
                    name, element.get_shortname(),
                    RadioSettingValueList(options, current_index=options.index(
                        KEYACTIONS[current] or "None")))
            group.append(element)

    def get_settings(self):
        top = super().get_settings()
        for group in list(top):
            if group.get_name() in HIDDEN_GROUPS:
                top.remove(group)
            else:
                self._filter_group(group)
        top.insert(1, self._get_hf_settings())
        return top

    def _get_hf_settings(self):
        hf = self._memobj.hf
        cec = self._memobj.cec
        group = RadioSettingGroup("hf", "HF receiver (SI4732)")

        def add(name, label, value, doc=None):
            rs = RadioSetting(name, label, value)
            if doc:
                rs.set_doc(doc)
            group.append(rs)

        add("hf_boot", "Power on into the HF receiver (HFBoot)",
            RadioSettingValueBoolean(cec.hf_boot == 1))
        mode = int(hf.mode) - 1
        add("hf_mode", "Mode",
            RadioSettingValueList(HF_MODES, current_index=(
                mode if 0 <= mode < len(HF_MODES) else 1)))

        fm = int(hf.fm_freq)
        add("hf_fm_freq", "FM frequency (MHz)",
            RadioSettingValueFloat(70.0, 108.0, (
                fm / 100.0 if 7000 <= fm <= 10800 else 97.0), 0.01, 2))
        am = int(hf.am_freq)
        add("hf_am_freq", "AM/SSB frequency (kHz)",
            RadioSettingValueInteger(150, 30000, (
                am if 150 <= am <= 30000 else 21000)))

        # the firmware turns an attenuation above 30 into AGC off, ATT 0
        agc = 0 if not hf.agc_off else int(hf.agc_att) + 1
        if int(hf.agc_att) > 30:
            agc = 1
        add("hf_agc", "AGC",
            RadioSettingValueList(HF_AGC, current_index=_index(agc, HF_AGC, 0)))
        add("hf_ssb_filter", "SSB filter",
            RadioSettingValueList(HF_SSB_FILTERS, current_index=_index(
                hf.ssb_filter, HF_SSB_FILTERS, 2)))
        add("hf_am_filter", "AM filter",
            RadioSettingValueList(HF_AM_FILTERS, current_index=_index(
                max(int(hf.am_filter) - 1, 0) if hf.am_filter else 2,
                HF_AM_FILTERS, 2)))
        add("hf_line_nr", "AM power line noise filter (Line NR)",
            RadioSettingValueBoolean(
                bool(hf.line_nr) and not hf.unused and
                int(hf.ssb_step) < len(HF_SSB_STEPS)))
        add("hf_am_step", "AM step",
            RadioSettingValueList(HF_STEPS, current_index=_index(
                hf.am_step, HF_STEPS, 2)))
        add("hf_ssb_step", "SSB step",
            RadioSettingValueList(HF_SSB_STEPS, current_index=_index(
                hf.ssb_step, HF_SSB_STEPS, 0)))
        add("hf_soft_mute", "Soft mute",
            RadioSettingValueList(HF_SOFT_MUTE, current_index=_index(
                hf.soft_mute, HF_SOFT_MUTE, 1)),
            "Quiets the noise between weak signals")
        add("hf_avc", "AVC maximum gain",
            RadioSettingValueList(HF_AVC, current_index=_index(
                hf.avc, HF_AVC, 4)),
            "Automatic volume control in AM and SSB")
        add("hf_seek_level", "Seek stop level",
            RadioSettingValueList(HF_SEEK_LEVEL, current_index=_index(
                hf.seek_level, HF_SEEK_LEVEL, 2)))

        tone = int(cec.cw_tone)
        add("cw_tone", "CW tone (CWTone)",
            RadioSettingValueList(CW_TONES, current_index=(
                tone - 30 if 30 <= tone <= 120 else 40)))
        add("hf_dual_watch", "HF dual watch (HFDual)",
            RadioSettingValueBoolean(cec.hf_dual_watch == 1))
        add("hf_dual_vol", "HF dual watch volume (HFDVol)",
            RadioSettingValueInteger(0, 63, min(int(cec.hf_dual_vol), 63)))
        return group

    def _set_hene_setting(self, element):
        """Store one HENE only setting, False if it is not one"""
        name = element.get_name()
        value = element.value
        hf = self._memobj.hf
        cec = self._memobj.cec

        if name in KEYACTION_NAMES:
            self._memobj[name] = KEYACTIONS.index(str(value))
        elif name == "hf_boot":
            cec.hf_boot = int(bool(value))
        elif name == "hf_mode":
            hf.mode = HF_MODES.index(str(value)) + 1
        elif name == "hf_fm_freq":
            hf.fm_freq = int(round(float(value) * 100))
        elif name == "hf_am_freq":
            hf.am_freq = int(value)
        elif name == "hf_agc":
            agc = HF_AGC.index(str(value))
            hf.agc_off = agc != 0
            if agc:
                hf.agc_att = agc - 1
            elif int(hf.agc_att) > 30:
                hf.agc_att = 0
        elif name == "hf_ssb_filter":
            hf.ssb_filter = HF_SSB_FILTERS.index(str(value))
        elif name == "hf_am_filter":
            hf.am_filter = HF_AM_FILTERS.index(str(value)) + 1
        elif name == "hf_line_nr":
            hf.line_nr = int(bool(value))
            hf.unused = 0
        elif name == "hf_am_step":
            hf.am_step = HF_STEPS.index(str(value))
        elif name == "hf_ssb_step":
            hf.ssb_step = HF_SSB_STEPS.index(str(value))
        elif name == "hf_soft_mute":
            hf.soft_mute = HF_SOFT_MUTE.index(str(value))
        elif name == "hf_avc":
            hf.avc = HF_AVC.index(str(value))
        elif name == "hf_seek_level":
            hf.seek_level = HF_SEEK_LEVEL.index(str(value))
        elif name == "cw_tone":
            cec.cw_tone = CW_TONES.index(str(value)) + 30
        elif name == "hf_dual_watch":
            cec.hf_dual_watch = int(bool(value))
        elif name == "hf_dual_vol":
            cec.hf_dual_vol = int(value)
        else:
            return False
        return True

    def set_settings(self, settings):
        for element in settings:
            if not isinstance(element, RadioSetting):
                self.set_settings(element)
            elif not self._set_hene_setting(element):
                super().set_settings([element])
