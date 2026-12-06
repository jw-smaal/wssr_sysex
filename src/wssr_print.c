/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_print.c
 * @brief Console formatting routines for Korg Wavestation SR SysEx analysis.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#include <stddef.h>
#include <stdint.h>

#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/printk.h>

#include "wssr_print.h"

/** @brief Lowest printable ASCII character code. */
#define WSSR_ASCII_PRINT_MIN 0x20U
/** @brief Highest printable ASCII character code. */
#define WSSR_ASCII_PRINT_MAX 0x7EU
/** @brief Number of oscillators (A..D) in a Wavestation Patch. */
#define WSSR_PATCH_WAVES     4U

/**
 * @brief Copy a 16-byte Wavestation name field into a NUL-terminated buffer.
 */
static void wssr_format_name(const char src[WSSR_NAME_SIZE], char dst[WSSR_NAME_SIZE + 1U])
{
	size_t i;

	for (i = 0U; i < WSSR_NAME_SIZE; i++) {
		uint8_t ch = (uint8_t)src[i];

		if (ch >= WSSR_ASCII_PRINT_MIN && ch <= WSSR_ASCII_PRINT_MAX) {
			dst[i] = (char)ch;
		} else {
			dst[i] = ' ';
		}
	}
	dst[WSSR_NAME_SIZE] = '\0';
}

/**
 * @brief Return a human-readable description for a Wavestation function code.
 */
static const char *wssr_func_name(uint8_t func)
{
	switch (func) {
	case WSSR_FUNC_SINGLE_PATCH_DUMP:
		return "Single Patch Dump";
	case WSSR_FUNC_PARAM_CHANGE:
		return "Parameter Change";
	case WSSR_FUNC_MODE_CHANGE:
		return "Mode Change";
	case WSSR_FUNC_SINGLE_PERF_DUMP:
		return "Single Performance Dump";
	case WSSR_FUNC_ALL_PATCH_DUMP:
		return "All Patch Bank Dump";
	case WSSR_FUNC_ALL_PERF_DUMP:
		return "All Performance Bank Dump";
	case WSSR_FUNC_ALL_DATA_DUMP:
		return "All Data Dump";
	case WSSR_FUNC_WAVE_SEQ_DUMP:
		return "Wave Sequence Bank Dump";
	case WSSR_FUNC_MULTI_DUMP:
		return "Multi Mode Setup Dump";
	case WSSR_FUNC_SYSTEM_DUMP:
		return "System Setup Dump";
	case WSSR_FUNC_MULTI_BLOCK_DUMP:
		return "Multi Setup Block Dump";
	case WSSR_FUNC_MICROTUNE_DUMP:
		return "Microtuning Table Dump";
	case WSSR_FUNC_PROG_MAP_DUMP:
		return "Program Map Dump";
	case WSSR_FUNC_SYSTEM_SR_DUMP:
		return "SR Extended System Dump";
	case WSSR_FUNC_MULTI_SR_EXP_DUMP:
		return "SR Expanded Multi Setup Dump";
	case WSSR_FUNC_SINGLE_PATCH_REQ:
		return "Single Patch Dump Request";
	case WSSR_FUNC_SINGLE_PERF_REQ:
		return "Single Performance Dump Request";
	case WSSR_FUNC_ALL_PATCH_REQ:
		return "All Patch Bank Dump Request";
	case WSSR_FUNC_ALL_PERF_REQ:
		return "All Performance Bank Dump Request";
	case WSSR_FUNC_WAVE_SEQ_REQ:
		return "Wave Sequence Dump Request";
	case WSSR_FUNC_ALL_DATA_REQ:
		return "All Data Dump Request";
	case WSSR_FUNC_MULTI_REQ:
		return "Multi Setup Dump Request";
	case WSSR_FUNC_WRITE_COMPLETED:
		return "Write Completed";
	case WSSR_FUNC_WRITE_ERROR:
		return "Write Error / Memory Protected";
	case WSSR_FUNC_DATA_LOAD_OK:
		return "Data Load Completed";
	case WSSR_FUNC_DATA_LOAD_ERROR:
		return "Data Load Error";
	case WSSR_FUNC_DATA_FORMAT_ERROR:
		return "Data Format Error";
	default:
		return "Unknown Function";
	}
}

/**
 * @brief Return a short label for a Wavestation SR memory bank index.
 */
static const char *wssr_bank_name(uint8_t bank)
{
	switch (bank) {
	case 0U:
		return "RAM1";
	case 1U:
		return "RAM2";
	case 2U:
		return "CARD";
	case 3U:
		return "ROM4";
	case 4U:
		return "ROM5";
	case 5U:
		return "ROM6";
	case 6U:
		return "ROM7";
	case 7U:
		return "ROM8";
	case 8U:
		return "ROM9";
	case 9U:
		return "ROM10";
	case 10U:
		return "ROM11";
	default:
		return "BANK?";
	}
}

/**
 * @brief Count active parts (non-zero level or enabled mode) in a Performance.
 */
static uint8_t wssr_count_active_parts(const struct wssr_performance *perf)
{
	uint8_t active = 0U;

	for (uint8_t i = 0U; i < WSSR_PERF_PARTS; i++) {
		if (perf->parts[i].level > 0U) {
			active++;
		}
	}

	return active;
}

/**
 * @brief Print one oscillator (Wave A..D) summary line for a Single Patch.
 */
static void wssr_print_indiv_line(char label, const struct wssr_indiv *w)
{
	uint16_t wave_num = sys_get_be16((const uint8_t *)&w->wave_num);

	printk("  Wave %c: bank=%u wave=%u(exp=%d) coarse=%d fine=%d "
	       "cut=%u exc=%u lvl=%d out=%d\n",
	       label, w->wave_bank, wave_num, w->wave_num_exp, w->wave_coarse, w->wave_fine,
	       w->cutoff, w->filter_exciter, w->indiv_level, w->patch_output);
}

void wssr_print_dump_banner(uint32_t msg_num, uint8_t channel, uint8_t func, const uint8_t *meta,
			    uint8_t meta_len)
{
	printk("\n=== WSSR SysEx #%u | Ch %u | Func 0x%02X (%s)", msg_num,
	       (unsigned int)(channel + 1U), func, wssr_func_name(func));

	if (meta != NULL && meta_len >= 1U) {
		printk(" | Bank %u (%s)", meta[0], wssr_bank_name(meta[0]));
	}
	if (meta != NULL && meta_len >= 2U) {
		printk(" | Index %u", meta[1]);
	}
	printk(" ===\n");
}

void wssr_print_performance_detail(uint8_t bank, uint8_t idx, const struct wssr_performance *perf)
{
	char name[WSSR_NAME_SIZE + 1U];

	wssr_format_name(perf->perf_name, name);
	printk("Performance [%s:%02u] \"%s\" (FX1=0x%02X FX2=0x%02X)\n", wssr_bank_name(bank), idx,
	       name, (uint8_t)perf->fx_perf_block[0], (uint8_t)perf->fx_perf_block[1]);

	for (uint8_t i = 0U; i < WSSR_PERF_PARTS; i++) {
		const struct wssr_part *p = &perf->parts[i];
		uint16_t delay = sys_get_be16((const uint8_t *)&p->delay);

		printk("  Part %u: bank=%d patch=%d lvl=%3u key=%3u..%3u vel=%3u..%3u "
		       "trans=%d det=%d out=%d mode=%u dly=%u\n",
		       (unsigned int)(i + 1U), p->bank_num, p->patch_num, p->level, p->lo_key,
		       p->hi_key, p->lo_vel, p->hi_vel, p->trans, p->detune, p->output,
		       p->part_mode, delay);
	}
}

void wssr_print_performance_summary(uint8_t bank, uint16_t idx,
				    const struct wssr_performance *perf)
{
	char name[WSSR_NAME_SIZE + 1U];
	uint8_t active = wssr_count_active_parts(perf);

	wssr_format_name(perf->perf_name, name);
	printk("  PERF [%s:%02u] \"%s\" active_parts=%u\n", wssr_bank_name(bank), idx, name, active);
}

/**
 * @brief Map Wavestation Patch wave-count mode enum (0=4, 1=2, 2=1) to count.
 */
static uint8_t wssr_wave_count(int8_t mode)
{
	if (mode == 2) {
		return 1U;
	}
	if (mode == 1) {
		return 2U;
	}

	return WSSR_PATCH_WAVES;
}

void wssr_print_patch_detail(uint8_t bank, uint8_t idx, const struct wssr_patch *patch)
{
	char name[WSSR_NAME_SIZE + 1U];
	const struct wssr_indiv *waves[WSSR_PATCH_WAVES] = {
		&patch->wave_a,
		&patch->wave_b,
		&patch->wave_c,
		&patch->wave_d,
	};
	const char labels[WSSR_PATCH_WAVES] = {'A', 'B', 'C', 'D'};
	uint8_t wave_count = wssr_wave_count(patch->number_of_waves);

	wssr_format_name(patch->patch_name, name);
	printk("Patch [%s:%02u] \"%s\" waves=%u(mode=%d) hsync=%u mix_rep=%u mix_loop=%u\n",
	       wssr_bank_name(bank), idx, name, wave_count, patch->number_of_waves,
	       patch->hard_sync, patch->mix_repeats, patch->mix_env_loop);
	printk("  Mix Env X=(%u,%u,%u,%u,%u) Y=(%u,%u,%u,%u,%u) R=(%u,%u,%u,%u)\n", patch->mix_x0,
	       patch->mix_x1, patch->mix_x2, patch->mix_x3, patch->mix_x4, patch->mix_y0,
	       patch->mix_y1, patch->mix_y2, patch->mix_y3, patch->mix_y4, patch->mix_rate1,
	       patch->mix_rate2, patch->mix_rate3, patch->mix_rate4);

	for (uint8_t i = 0U; i < wave_count; i++) {
		wssr_print_indiv_line(labels[i], waves[i]);
	}
}

void wssr_print_patch_summary(uint8_t bank, uint16_t idx, const struct wssr_patch *patch)
{
	char name[WSSR_NAME_SIZE + 1U];
	uint8_t wave_count = wssr_wave_count(patch->number_of_waves);

	wssr_format_name(patch->patch_name, name);
	printk("  PATCH [%s:%02u] \"%s\" waves=%u hsync=%u cutoffA=%u\n", wssr_bank_name(bank), idx,
	       name, wave_count, patch->hard_sync, patch->wave_a.cutoff);
}

void wssr_print_multiset_summary(uint16_t idx, const struct wssr_multiset *ms)
{
	uint8_t enabled = 0U;

	for (uint8_t ch = 0U; ch < WSSR_MULTI_CHANNELS; ch++) {
		if (ms->map[ch].chan_enable != 0U) {
			enabled++;
		}
	}

	printk("  MULTI [%02u] fx_chan=%u enabled_channels=%u\n", idx, ms->fx_chan, enabled);
}

void wssr_print_multiset_name(uint16_t idx, const char name[WSSR_NAME_SIZE])
{
	char formatted[WSSR_NAME_SIZE + 1U];

	wssr_format_name(name, formatted);
	printk("  MULTI_NAME [%02u] \"%s\"\n", idx, formatted);
}

void wssr_print_waveseq_name(uint8_t bank, uint16_t idx, const char name[WSSR_WAVESEQ_NAME_SIZE])
{
	char formatted[WSSR_WAVESEQ_NAME_SIZE + 1U];

	for (size_t i = 0U; i < WSSR_WAVESEQ_NAME_SIZE; i++) {
		uint8_t ch = (uint8_t)name[i];

		if (ch >= WSSR_ASCII_PRINT_MIN && ch <= WSSR_ASCII_PRINT_MAX) {
			formatted[i] = (char)ch;
		} else {
			formatted[i] = ' ';
		}
	}
	formatted[WSSR_WAVESEQ_NAME_SIZE] = '\0';

	printk("  WAVESEQ [%s:%02u] \"%s\"\n", wssr_bank_name(bank), idx, formatted);
}

void wssr_print_hex_preview(const char *label, const uint8_t *data, size_t len)
{
	printk("  %s (%zuB):", label, len);
	for (size_t i = 0U; i < len; i++) {
		printk(" %02X", data[i]);
	}
	printk("\n");
}

void wssr_print_dump_footer(uint32_t raw_bytes, uint32_t decoded_bytes, uint16_t items,
			    bool has_checksum, uint8_t recv_cs, uint8_t calc_cs, bool cs_ok,
			    uint32_t rx_overruns, bool have_stats)
{
	printk("--- End: raw=%uB decoded=%uB items=%u", raw_bytes, decoded_bytes, items);

	if (has_checksum) {
		if (cs_ok) {
			printk(" checksum=0x%02X(OK)", recv_cs);
		} else {
			printk(" checksum=0x%02X(MISMATCH expected 0x%02X)", recv_cs, calc_cs);
		}
	} else {
		printk(" checksum=NONE");
	}

	if (have_stats) {
		printk(" rx_overruns=%u", rx_overruns);
	}
	printk(" ---\n");
}

void wssr_print_raw_message(uint8_t func, const uint8_t *data, size_t len, uint32_t raw_bytes)
{
	if (func == WSSR_FUNC_PARAM_CHANGE && len >= 2U) {
		uint16_t param_id = (uint16_t)(((uint16_t)data[1] << 7U) | (uint16_t)data[0]);

		printk("  Param ID=%u (0x%04X)", param_id, param_id);
		if (len > 2U) {
			printk(" value=\"");
			for (size_t i = 2U; i < len; i++) {
				if (data[i] == 0U) {
					break;
				}
				if (data[i] >= WSSR_ASCII_PRINT_MIN &&
				    data[i] <= WSSR_ASCII_PRINT_MAX) {
					printk("%c", (char)data[i]);
				} else {
					printk(".");
				}
			}
			printk("\"");
		}
		printk("\n");
	}

	if (len > 0U) {
		wssr_print_hex_preview("Raw payload", data, len);
	}
	printk("--- End: raw=%uB ---\n", raw_bytes);
}

void wssr_print_foreign_sysex(uint32_t msg_num, const uint8_t *data, size_t len, uint32_t raw_bytes)
{
	printk("\n=== Foreign/Short SysEx #%u (raw=%uB) ===\n", msg_num, raw_bytes);
	wssr_print_hex_preview("Header/Payload", data, len);
}
