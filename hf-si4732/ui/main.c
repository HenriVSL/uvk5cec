/* Copyright 2023 Dual Tachyon
 * https://github.com/DualTachyon
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software
 *     distributed under the License is distributed on an "AS IS" BASIS,
 *     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *     See the License for the specific language governing permissions and
 *     limitations under the License.
 */

#include <string.h>
#include <stdlib.h>  // abs()

#include "app/chFrScanner.h"
#include "app/dtmf.h"
#ifdef ENABLE_AM_FIX
	#include "am_fix.h"
#endif
#include "bitmaps.h"
#include "board.h"
#include "driver/bk4819.h"
#include "driver/st7565.h"
#include "external/printf/printf.h"
#include "functions.h"
#include "helper/battery.h"
#include "misc.h"
#include "radio.h"
#include "settings.h"
#include "ui/helper.h"
#include "ui/inputbox.h"
#include "ui/main.h"
#include "ui/ui.h"
#include "ceccommon.h"

center_line_t center_line = CENTER_LINE_NONE;

const int8_t dBmCorrTable[7] = {
			-15, // band 1
			-25, // band 2
			-20, // band 3
			-4, // band 4
			-7, // band 5
			-6, // band 6
			 -1  // band 7
		};

const char *VfoStateStr[] = {
       [VFO_STATE_NORMAL]="",
       [VFO_STATE_BUSY]="BUSY",
       [VFO_STATE_BAT_LOW]="BAT LOW",
       [VFO_STATE_TX_DISABLE]="TX DISABLE",
       [VFO_STATE_TIMEOUT]="TIMEOUT",
       [VFO_STATE_ALARM]="ALARM",
       [VFO_STATE_VOLTAGE_HIGH]="VOLT HIGH"
};

// ***************************************************************************

#ifndef ENABLE_RSSI_BAR
static void DrawSmallAntennaAndBars(uint8_t *p, unsigned int level)
{
	if(level>6)
		level = 6;

	memcpy(p, BITMAP_Antenna, ARRAY_SIZE(BITMAP_Antenna));

	for(uint8_t i = 1; i <= level; i++) {
		char bar = (0xff << (6-i)) & 0x7F;
		memset(p + 2 + i*3, bar, 2);
	}
}
#endif

// meter line of the single VFO screen
#define METER_LINE 5

// 13 segment meter : S0..S9 and +10..+40, drawType 0 = empty scale only
static void DrawLevelBar(uint8_t drawType, uint8_t line, uint8_t level, int16_t drawRssiDbm)
{
	char tmpBuff[8];
	uint8_t *p = gFrameBuffer[line];

	memset(p, 0, LCD_WIDTH);
	for (int i = 0; i < 13; i++)
		memset(p + 20 + i * 7, level > i ? 0x3E : 0x20, 6);

	if (drawType == 0)
		return;

	sprintf(tmpBuff, "%d", drawRssiDbm);
	CEC_DisplaySmallest(tmpBuff, 112, line * 8 + 1, false, true);

	if (level < 10 || drawType == 'A')
		sprintf(tmpBuff, "%c%-2u", drawType, level);
	else
		sprintf(tmpBuff, "+%-2u", (level - 9) * 10);

	UI_PrintStringSmallNormal(tmpBuff, 0, 0, line);
}

#ifdef ENABLE_AUDIO_BAR

unsigned int sqrt16(unsigned int value)
{	// return square root of 'value'
	unsigned int shift = 16;         // number of bits supplied in 'value' .. 2 ~ 32
	unsigned int bit   = 1u << --shift;
	unsigned int sqrti = 0;
	while (bit)
	{
		const unsigned int temp = ((sqrti << 1) | bit) << shift--;
		if (value >= temp) {
			value -= temp;
			sqrti |= bit;
		}
		bit >>= 1;
	}
	return sqrti;
}

void UI_DisplayAudioBar(void)
{
	if (gSetting_mic_bar)
	{
		if(gLowBattery && !gLowBatteryConfirmed)
			return;

		const unsigned int line      = METER_LINE;

		if (gCurrentFunction != FUNCTION_TRANSMIT ||
			gScreenToDisplay != DISPLAY_MAIN
#ifdef ENABLE_DTMF_CALLING
			|| gDTMF_CallState != DTMF_CALL_STATE_NONE
#endif
			)
		{
			return;  // screen is in use
		}

#if defined(ENABLE_ALARM) || defined(ENABLE_TX1750)
		if (gAlarmState != ALARM_STATE_OFF)
			return;
#endif
		const unsigned int voice_amp  = BK4819_GetVoiceAmplitudeOut();  // 15:0

		// make non-linear to make more sensitive at low values
		const unsigned int level      = MIN(voice_amp * 8, 65535u);
		const unsigned int sqrt_level = MIN(sqrt16(level), 124u);
		uint8_t bars = 13 * sqrt_level / 124;

//		uint8_t *p_line = gFrameBuffer[line];
//		memset(p_line, 0, LCD_WIDTH);

		//DrawLevelBar(62, line, bars);
		DrawLevelBar('A', line, bars, gCurrentVfo->TXP_CalculatedSetting);	// 1: MIC

		if (gCurrentFunction == FUNCTION_TRANSMIT)
			ST7565_BlitFullScreen();
	}
}
#endif


void DisplayRSSIBar(const bool now)
{
#if defined(ENABLE_RSSI_BAR)

	const unsigned int line         = METER_LINE;
	uint8_t           *p_line        = gFrameBuffer[line];
	char               str[16];

	const char plus[] = {
		0b00011000,
		0b00011000,
		0b01111110,
		0b01111110,
		0b01111110,
		0b00011000,
		0b00011000,
	};

	if ((gEeprom.KEY_LOCK && gKeypadLocked > 0) || center_line != CENTER_LINE_RSSI)
		return;     // display is in use

	if (gCurrentFunction == FUNCTION_TRANSMIT ||
		gScreenToDisplay != DISPLAY_MAIN
#ifdef ENABLE_DTMF_CALLING
		|| gDTMF_CallState != DTMF_CALL_STATE_NONE
#endif
		)
		return;     // display is in use
	const int16_t s0_dBm   = -gEeprom.S0_LEVEL;                  // S0 .. base level
	const int16_t rssi_dBm =
		BK4819_GetRSSI_dBm()
#ifdef ENABLE_AM_FIX
		+ ((gSetting_AM_fix && gRxVfo->Modulation == MODULATION_AM) ? AM_fix_get_gain_diff() : 0)
#endif
		+ dBmCorrTable[gRxVfo->Band];

	int s0_9 = gEeprom.S0_LEVEL - gEeprom.S9_LEVEL;
	const uint8_t s_level = MIN(MAX((int32_t)(rssi_dBm - s0_dBm)*100 / (s0_9*100/9), 0), 9); // S0 - S9
	uint8_t overS9dBm = MIN(MAX(rssi_dBm + gEeprom.S9_LEVEL, 0), 99);
	uint8_t overS9Bars = MIN(overS9dBm/10, 4);

	DrawLevelBar('S', line, s_level + overS9Bars, rssi_dBm);	//0: RSSI

	if (now)
		ST7565_BlitLine(line);
#else
	int16_t rssi = BK4819_GetRSSI();
	uint8_t Level;

	if (rssi >= gEEPROM_RSSI_CALIB[gRxVfo->Band][3]) {
		Level = 6;
	} else if (rssi >= gEEPROM_RSSI_CALIB[gRxVfo->Band][2]) {
		Level = 4;
	} else if (rssi >= gEEPROM_RSSI_CALIB[gRxVfo->Band][1]) {
		Level = 2;
	} else if (rssi >= gEEPROM_RSSI_CALIB[gRxVfo->Band][0]) {
		Level = 1;
	} else {
		Level = 0;
	}

	uint8_t *pLine = (gEeprom.RX_VFO == 0)? gFrameBuffer[2] : gFrameBuffer[6];
	if (now)
		memset(pLine, 0, 23);
	DrawSmallAntennaAndBars(pLine, Level);
	if (now)
		ST7565_BlitFullScreen();
#endif

}

#ifdef ENABLE_AGC_SHOW_DATA
void UI_MAIN_PrintAGC(bool now)
{
	char buf[20];
	memset(gFrameBuffer[3], 0, 128);
	union {
		struct {
			uint16_t _ : 5;
			uint16_t agcSigStrength : 7;
			int16_t gainIdx : 3;
			uint16_t agcEnab : 1;
		};
    	uint16_t __raw;
	} reg7e;
	reg7e.__raw = BK4819_ReadRegister(0x7E);
	uint8_t gainAddr = reg7e.gainIdx < 0 ? 0x14 : 0x10 + reg7e.gainIdx;
	union {
		struct {
			uint16_t pga:3;
			uint16_t mixer:2;
			uint16_t lna:3;
			uint16_t lnaS:2;
		};
		uint16_t __raw;
	} agcGainReg;
	agcGainReg.__raw = BK4819_ReadRegister(gainAddr);
	int8_t lnaShortTab[] = {-28, -24, -19, 0};
	int8_t lnaTab[] = {-24, -19, -14, -9, -6, -4, -2, 0};
	int8_t mixerTab[] = {-8, -6, -3, 0};
	int8_t pgaTab[] = {-33, -27, -21, -15, -9, -6, -3, 0};
	int16_t agcGain = lnaShortTab[agcGainReg.lnaS] + lnaTab[agcGainReg.lna] + mixerTab[agcGainReg.mixer] + pgaTab[agcGainReg.pga];

	sprintf(buf, "%d%2d %2d %2d %3d", reg7e.agcEnab, reg7e.gainIdx, -agcGain, reg7e.agcSigStrength, BK4819_GetRSSI());
	UI_PrintStringSmallNormal(buf, 2, 0, 3);
	if(now)
		ST7565_BlitLine(3);
}
#endif

void UI_MAIN_TimeSlice500ms(void)
{
	if(gScreenToDisplay==DISPLAY_MAIN) {
#ifdef ENABLE_AGC_SHOW_DATA
		UI_MAIN_PrintAGC(true);
		return;
#endif

		if(FUNCTION_IsRx()) {
			DisplayRSSIBar(true);
		}
	}
}

// ***************************************************************************

// big digits for MHz and kHz, the last two digits small, centered on lines 2-3
// s = "145.50000" (digits or '-' while typing)
static void DrawBigFrequency(char *s)
{
	char *small = strchr(s, '.') + 4;
	const unsigned int digits = small - s - 1;
	const uint8_t x = (111 - 13 * digits) / 2;

	UI_PrintStringSmallNormal(small, x + 13 * digits + 3, 0, 3);
	*small = 0;
	UI_DisplayFrequency(s, x, 2, true);
}

// small font text in an inverted box, x = left edge of the box
static void DrawBadge(const char *s, uint8_t x, uint8_t line)
{
	CEC_DisplaySmallest(s, x + 2, line * 8 + 1, false, true);
	CEC_ReverseScreen(gFrameBuffer[line] + x, strlen(s) * 4 + 3);
}

static char *AppendCode(char *p, const char *label, const FREQ_Config_t *c)
{
	if (c->CodeType == CODE_TYPE_CONTINUOUS_TONE)
		return p + sprintf(p, "%s %u.%u  ", label, CTCSS_Options[c->Code] / 10, CTCSS_Options[c->Code] % 10);

	return p + sprintf(p, "%s D%03o%c  ", label, DCS_Options[c->Code], c->CodeType == CODE_TYPE_DIGITAL ? 'N' : 'I');
}

// single VFO screen
//
//  line 0   : [A] CH-012         [RX]  R  C  I II
//  line 1   :          channel name
//  line 2-3 :        145.500 00
//  line 4   :     TSQL 88.5  -0.600     (tones, TX offset or VFO state)
//  line 5   : S9 ##########...  -73     (meter line)
//  line 6   : FM  HIGH  WIDE     12.5K  (modulation, power, bandwidth, step)
void UI_DisplayMain(void)
{
	char               String[32];

	center_line = CENTER_LINE_NONE;

	// clear the screen
	UI_DisplayClear();

	if(gLowBattery && !gLowBatteryConfirmed) {
		UI_DisplayPopup("LOW BATTERY");
		ST7565_BlitFullScreen();
		return;
	}

	if (gEeprom.KEY_LOCK && gKeypadLocked > 0)
	{	// tell user how to unlock the keyboard
		UI_PrintString("Long press #", 0, LCD_WIDTH, 1, 8);
		UI_PrintString("to unlock",    0, LCD_WIDTH, 3, 8);
		ST7565_BlitFullScreen();
		return;
	}

	// the receiving VFO while dual watch has stopped on it, otherwise the selected one
	const unsigned int vfo_num  = gRxVfoIsActive ? gEeprom.RX_VFO : gEeprom.TX_VFO;
	const VFO_Info_t  *vfoInfo  = &gEeprom.VfoInfo[vfo_num];
	const uint8_t      channel  = gEeprom.ScreenChannel[vfo_num];
	const bool         txNow    = gCurrentFunction == FUNCTION_TRANSMIT;
	const bool         typing   = gInputBoxIndex != 0 && gEeprom.TX_VFO == vfo_num;

	// ************ line 0 : VFO, channel number, RX/TX, channel flags

	DrawBadge(vfo_num ? "B" : "A", 0, 0);

	if (IS_MR_CHANNEL(channel))
	{
		if (typing)
			sprintf(String, "CH-%.3s", INPUTBOX_GetAscii());
		else
			sprintf(String, "CH-%03u", channel + 1);
	}
	else if (IS_FREQ_CHANNEL(channel))
		strcpy(String, "VFO");
#ifdef ENABLE_NOAA
	else
		sprintf(String, "NOAA %u", 1 + channel - NOAA_CHANNEL_FIRST);
#endif
	UI_PrintStringSmallNormal(String, 10, 0, 0);

	if ((txNow
#ifdef ENABLE_ALARM
		&& gAlarmState != ALARM_STATE_SITE_ALARM
#endif
		) || (FUNCTION_IsRx() && gEeprom.RX_VFO == vfo_num))
	{
		DrawBadge(txNow ? "TX" : "RX", 64, 0);
	}

	if (vfoInfo->FrequencyReverse)
		UI_PrintStringSmallNormal("R", 90, 0, 0);

	const ChannelAttributes_t att = MR_ChannelAttributes(channel);
	if (att.compander)
		memcpy(gFrameBuffer[0] + 101, BITMAP_compand, sizeof(BITMAP_compand));
	if (IS_MR_CHANNEL(channel))
	{
		if (att.scanlist1)
			memcpy(gFrameBuffer[0] + 113, BITMAP_ScanList1, sizeof(BITMAP_ScanList1));
		if (att.scanlist2)
			memcpy(gFrameBuffer[0] + 120, BITMAP_ScanList2, sizeof(BITMAP_ScanList2));

		// ************ line 1 : channel name
		UI_PrintStringSmallNormal(vfoInfo->Name, 0, LCD_WIDTH, 1);
	}

	// ************ lines 2-3 : frequency

	const uint32_t frequency = txNow ? vfoInfo->pTX->Frequency : vfoInfo->pRX->Frequency;

	if (typing && IS_FREQ_CHANNEL(channel))
	{	// user entering a frequency
		const char *ascii = INPUTBOX_GetAscii();
		const int   giga  = frequency >= _1GHz_in_KHz;
		sprintf(String, "%.*s.%.*s", 3 + giga, ascii, 5 - giga, ascii + 3 + giga);
	}
	else
		sprintf(String, "%3u.%05u", frequency / 100000, frequency % 100000);
	DrawBigFrequency(String);

	// ************ line 4 : DTMF, VFO state, or tones and TX offset

	enum VfoState_t state = VfoState[vfo_num];

#ifdef ENABLE_ALARM
	if (txNow && gAlarmState == ALARM_STATE_SITE_ALARM)
		state = VFO_STATE_ALARM;
#endif

	if (gDTMF_InputMode
#ifdef ENABLE_DTMF_CALLING
		|| gDTMF_CallState != DTMF_CALL_STATE_NONE || gDTMF_IsTx
#endif
	) {
		char *pPrintStr = "";
#ifdef ENABLE_DTMF_CALLING
		char Contact[16];
		if (!gDTMF_InputMode) {
			// who : on the channel name line
			if (gDTMF_CallState == DTMF_CALL_STATE_CALL_OUT) {
				pPrintStr = DTMF_FindContact(gDTMF_String, Contact) ? Contact : gDTMF_String;
			} else if (gDTMF_CallState == DTMF_CALL_STATE_RECEIVED || gDTMF_CallState == DTMF_CALL_STATE_RECEIVED_STAY){
				pPrintStr = DTMF_FindContact(gDTMF_Callee, Contact) ? Contact : gDTMF_Callee;
			}else if (gDTMF_IsTx) {
				pPrintStr = gDTMF_String;
			}
			memset(gFrameBuffer[1], 0, LCD_WIDTH);
			UI_PrintStringSmallNormal(pPrintStr, 0, LCD_WIDTH, 1);

			pPrintStr = "";
			if (gDTMF_CallState == DTMF_CALL_STATE_CALL_OUT) {
				pPrintStr = (gDTMF_State == DTMF_STATE_CALL_OUT_RSP) ? "CALL OUT(RSP)" : "CALL OUT";
			} else if (gDTMF_CallState == DTMF_CALL_STATE_RECEIVED || gDTMF_CallState == DTMF_CALL_STATE_RECEIVED_STAY) {
				sprintf(String, "CALL FRM:%s", (DTMF_FindContact(gDTMF_Caller, Contact)) ? Contact : gDTMF_Caller);
				pPrintStr = String;
			} else if (gDTMF_IsTx) {
				pPrintStr = (gDTMF_State == DTMF_STATE_TX_SUCC) ? "DTMF TX(SUCC)" : "DTMF TX";
			}
		}
		else
#endif
		{
			sprintf(String, ">%s", gDTMF_InputBox);
			pPrintStr = String;
		}

		// big font over the info and meter lines
		UI_PrintString(pPrintStr, 2, 0, 4, 8);
		center_line = CENTER_LINE_IN_USE;
	}
	else if (state != VFO_STATE_NORMAL)
	{
		if (state < ARRAY_SIZE(VfoStateStr))
			DrawBadge(VfoStateStr[state], (LCD_WIDTH - 3 - 4 * strlen(VfoStateStr[state])) / 2, 4);
	}
	else
	{
		const FREQ_Config_t *pRx = vfoInfo->pRX;
		const FREQ_Config_t *pTx = vfoInfo->pTX;
		const bool sameCode = pRx->CodeType == pTx->CodeType && pRx->Code == pTx->Code;
		const int32_t shift = (int32_t)(pTx->Frequency - pRx->Frequency);
		char *p = String;

#ifdef ENABLE_SCAN_RANGES
		if (gScanRangeStart)
			p += sprintf(p, "SCAN %u.%03u-%u.%03u", gScanRangeStart / 100000, gScanRangeStart / 100 % 1000,
				gScanRangeStop / 100000, gScanRangeStop / 100 % 1000);
		else
#endif
		{
			if (pTx->CodeType != CODE_TYPE_OFF)
				p = AppendCode(p, sameCode ? "TSQL" : "T", pTx);
			if (pRx->CodeType != CODE_TYPE_OFF && !sameCode)
				p = AppendCode(p, "R", pRx);
			if (shift != 0)
			{
				const uint32_t a = abs(shift);
				p += sprintf(p, "%c%u.%03u", shift < 0 ? '-' : '+', a / 100000, a / 100 % 1000);
			}
		}

		while (p > String && p[-1] == ' ')
			p--;
		*p = 0;

		// too long for the normal font : use the small one
		const unsigned int len = p - String;
		if (len <= 18)
			UI_PrintStringSmallNormal(String, 0, LCD_WIDTH, 4);
		else
			CEC_DisplaySmallest(String, (LCD_WIDTH - 4 * len) / 2, 4 * 8 + 1, false, true);
	}

	// ************ line 6 : modulation, power, bandwidth, step

	UI_PrintStringSmallNormal(gModulationStr[vfoInfo->Modulation], 0, 0, 6);

	{
		const char pwr_list[][5] = {"LOW", "MID", "HIGH"};
		UI_PrintStringSmallNormal(pwr_list[vfoInfo->OUTPUT_POWER % 3], 26, 0, 6);
	}

	UI_PrintStringSmallNormal(vfoInfo->CHANNEL_BANDWIDTH == BANDWIDTH_NARROW ? "NARR" : "WIDE", 59, 0, 6);

	{
		const unsigned int step = vfoInfo->StepFrequency;
		if (step % 100 == 0)
			sprintf(String, "%uK", step / 100);
		else if (step % 10 == 0)
			sprintf(String, "%u.%uK", step / 100, step % 100 / 10);
		else
			sprintf(String, "%u.%02uK", step / 100, step % 100);
		UI_PrintStringSmallNormal(String, LCD_WIDTH - 1 - 7 * strlen(String), 0, 6);
	}

#ifdef ENABLE_AGC_SHOW_DATA
	center_line = CENTER_LINE_IN_USE;
	UI_MAIN_PrintAGC(false);
#endif

	if (center_line == CENTER_LINE_NONE)
	{	// we're free to use the middle line

		const bool rx = FUNCTION_IsRx();

#ifdef ENABLE_AUDIO_BAR
		if (gSetting_mic_bar && gCurrentFunction == FUNCTION_TRANSMIT) {
			center_line = CENTER_LINE_AUDIO_BAR;
			UI_DisplayAudioBar();
		}
		else
#endif

#if defined(ENABLE_AM_FIX) && defined(ENABLE_AM_FIX_SHOW_DATA)
		if (rx && gEeprom.VfoInfo[gEeprom.RX_VFO].Modulation == MODULATION_AM && gSetting_AM_fix)
		{
			if (gScreenToDisplay != DISPLAY_MAIN
#ifdef ENABLE_DTMF_CALLING
				|| gDTMF_CallState != DTMF_CALL_STATE_NONE
#endif
				)
				return;

			center_line = CENTER_LINE_AM_FIX_DATA;
			AM_fix_print_data(gEeprom.RX_VFO, String);
			UI_PrintStringSmallNormal(String, 2, 0, METER_LINE);
		}
		else
#endif

#ifdef ENABLE_RSSI_BAR
		if (rx) {
			center_line = CENTER_LINE_RSSI;
			DisplayRSSIBar(false);
		}
		else
#endif
		if (rx || gCurrentFunction == FUNCTION_FOREGROUND || gCurrentFunction == FUNCTION_POWER_SAVE)
		{
			#if 1
				if (gSetting_live_DTMF_decoder && gDTMF_RX_live[0] != 0)
				{	// show live DTMF decode
					const unsigned int len = strlen(gDTMF_RX_live);
					const unsigned int idx = (len > (17 - 5)) ? len - (17 - 5) : 0;  // limit to last 'n' chars

					if (gScreenToDisplay != DISPLAY_MAIN
#ifdef ENABLE_DTMF_CALLING
						|| gDTMF_CallState != DTMF_CALL_STATE_NONE
#endif
						)
						return;

					center_line = CENTER_LINE_DTMF_DEC;

					sprintf(String, "DTMF %s", gDTMF_RX_live + idx);
					UI_PrintStringSmallNormal(String, 2, 0, METER_LINE);
				}
			#else
				if (gSetting_live_DTMF_decoder && gDTMF_RX_index > 0)
				{	// show live DTMF decode
					const unsigned int len = gDTMF_RX_index;
					const unsigned int idx = (len > (17 - 5)) ? len - (17 - 5) : 0;  // limit to last 'n' chars

					if (gScreenToDisplay != DISPLAY_MAIN ||
						gDTMF_CallState != DTMF_CALL_STATE_NONE)
						return;

					center_line = CENTER_LINE_DTMF_DEC;

					sprintf(String, "DTMF %s", gDTMF_RX_live + idx);
					UI_PrintStringSmallNormal(String, 2, 0, METER_LINE);
				}
			#endif

#ifdef ENABLE_SHOW_CHARGE_LEVEL
			else if (gChargingWithTypeC)
			{	// charging .. show the battery state
				if (gScreenToDisplay != DISPLAY_MAIN
#ifdef ENABLE_DTMF_CALLING
					|| gDTMF_CallState != DTMF_CALL_STATE_NONE
#endif
					)
					return;

				center_line = CENTER_LINE_CHARGE_DATA;

				sprintf(String, "Charge %u.%02uV %u%%",
					gBatteryVoltageAverage / 100, gBatteryVoltageAverage % 100,
					BATTERY_VoltsToPercent(gBatteryVoltageAverage));
				UI_PrintStringSmallNormal(String, 2, 0, METER_LINE);
			}
#endif
		}
	}

	if (center_line == CENTER_LINE_NONE)
	{	// meter line still free : empty scale, or the power level while transmitting
		static const uint8_t txBars[] = {4, 8, 13};
		DrawLevelBar(0, METER_LINE, txNow ? txBars[vfoInfo->OUTPUT_POWER % 3] : 0, 0);
		if (txNow)
			UI_PrintStringSmallNormal("TX", 0, 0, METER_LINE);
	}

	if (CommBuffUsingType == COMBUFF_USE_SEEK_RSSI)
		DrawCommBuffToSpectrum();

	ST7565_BlitFullScreen();
}

// ***************************************************************************
