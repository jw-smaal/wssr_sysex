/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_types.h
 * @brief Korg Wavestation SR System Exclusive protocol constants and packed
 *        data structures.
 *
 * Ported from the C structure tables in Section 5 of the Korg Wavestation SR
 * Reference Guide (and legacy ``wssr.h``) to fixed-width ISO C integer types
 * with explicit packing for ARM Cortex-M0+ targets.
 *
 * Multi-byte fields in these packed structures are stored in big-endian byte
 * order on the wire (matching the Wavestation's Hitachi H16 CPU) and must be
 * read via ``sys_get_be16()`` or ``sys_get_be32()`` to avoid unaligned memory
 * accesses on Cortex-M0+.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#ifndef WSSR_TYPES_H_
#define WSSR_TYPES_H_

#include <stdint.h>

#include <zephyr/sys/util.h>
#include <zephyr/toolchain.h>

/**
 * @name Korg Wavestation SR SysEx Header Identifiers
 * @{
 */
/** @brief Korg MIDI manufacturer identifier. */
#define WSSR_SYSEX_MFR_KORG         0x42U
/** @brief High nibble of the Korg channel/format byte (0x30..0x3F). */
#define WSSR_SYSEX_CHAN_PREFIX      0x30U
/** @brief Bit mask for the Korg channel/format prefix nibble. */
#define WSSR_SYSEX_CHAN_PREFIX_MASK 0xF0U
/** @brief Bit mask for the 4-bit MIDI channel index (0..15). */
#define WSSR_SYSEX_CHAN_MASK        0x0FU
/** @brief Korg Wavestation family device identifier. */
#define WSSR_SYSEX_MODEL_WS         0x28U
/** @brief Bit mask for 4-bit nibblized data bytes. */
#define WSSR_NIBBLE_MASK            0x0FU
/** @brief Bit shift for the most significant nibble. */
#define WSSR_NIBBLE_HIGH_SHIFT      4U
/** @brief Bit mask for the 7-bit Korg SysEx checksum. */
#define WSSR_CHECKSUM_MASK          0x7FU
/** @} */

/**
 * @name Korg Wavestation SR SysEx Function Codes
 * @{
 */
/** @brief Multi Mode Setup Dump Request. */
#define WSSR_FUNC_MULTI_REQ          0x06U
/** @brief Wave Sequence Bank Dump Request. */
#define WSSR_FUNC_WAVE_SEQ_REQ       0x0CU
/** @brief All Data Dump Request. */
#define WSSR_FUNC_ALL_DATA_REQ       0x0FU
/** @brief Single Patch Dump Request. */
#define WSSR_FUNC_SINGLE_PATCH_REQ   0x10U
/** @brief Single Performance Dump Request. */
#define WSSR_FUNC_SINGLE_PERF_REQ    0x19U
/** @brief All Patch Bank Dump Request. */
#define WSSR_FUNC_ALL_PATCH_REQ      0x1CU
/** @brief All Performance Bank Dump Request. */
#define WSSR_FUNC_ALL_PERF_REQ       0x1DU
/** @brief Write Completed status reply. */
#define WSSR_FUNC_WRITE_COMPLETED    0x21U
/** @brief Write Error (e.g. Memory Protect enabled) status reply. */
#define WSSR_FUNC_WRITE_ERROR        0x22U
/** @brief Data Load Completed status reply. */
#define WSSR_FUNC_DATA_LOAD_OK       0x23U
/** @brief Data Load Error (e.g. checksum failure) status reply. */
#define WSSR_FUNC_DATA_LOAD_ERROR    0x24U
/** @brief Data Format Error status reply. */
#define WSSR_FUNC_DATA_FORMAT_ERROR  0x26U
/** @brief Single Patch Data Dump. */
#define WSSR_FUNC_SINGLE_PATCH_DUMP  0x40U
/** @brief Parameter Change message. */
#define WSSR_FUNC_PARAM_CHANGE       0x41U
/** @brief Mode Change message. */
#define WSSR_FUNC_MODE_CHANGE        0x42U
/** @brief Single Performance Data Dump. */
#define WSSR_FUNC_SINGLE_PERF_DUMP   0x49U
/** @brief All Patch Bank Data Dump (35 patches). */
#define WSSR_FUNC_ALL_PATCH_DUMP     0x4CU
/** @brief All Performance Bank Data Dump (50 performances). */
#define WSSR_FUNC_ALL_PERF_DUMP      0x4DU
/** @brief All Data Dump. */
#define WSSR_FUNC_ALL_DATA_DUMP      0x50U
/** @brief Wave Sequence Bank Data Dump. */
#define WSSR_FUNC_WAVE_SEQ_DUMP      0x54U
/** @brief Multi Mode Setup Data Dump. */
#define WSSR_FUNC_MULTI_DUMP         0x55U
/** @brief System / Global Setup Data Dump. */
#define WSSR_FUNC_SYSTEM_DUMP        0x5CU
/** @brief Base Multi Mode Setup Block Dump (16 multisets, 1377 B). */
#define WSSR_FUNC_MULTI_BLOCK_DUMP   0x5EU
/** @brief Microtuning / Scale Table Data Dump (257 B). */
#define WSSR_FUNC_MICROTUNE_DUMP     0x5FU
/** @brief Program / Performance Map Data Dump (257 B). */
#define WSSR_FUNC_PROG_MAP_DUMP      0x60U
/** @brief SR Extended System Setup Data Dump. */
#define WSSR_FUNC_SYSTEM_SR_DUMP     0x61U
/** @brief SR Expanded Multi Mode Setup Data Dump (32 multisets + names). */
#define WSSR_FUNC_MULTI_SR_EXP_DUMP  0x62U
/** @} */

/**
 * @name Korg Wavestation SR Data Structure Dimensions
 * @{
 */
/** @brief Length in characters of Performance, Patch, and Multi names. */
#define WSSR_NAME_SIZE             16U
/** @brief Size in bytes of the effect parameter block. */
#define WSSR_FX_BLOCK_SIZE         21U
/** @brief Number of Parts per Performance. */
#define WSSR_PERF_PARTS            8U
/** @brief Number of Performances per memory bank. */
#define WSSR_BANK_PERFS            50U
/** @brief Number of Patches per memory bank. */
#define WSSR_BANK_PATCHES          35U
/** @brief Number of MIDI channels mapped in one Multi Setup. */
#define WSSR_MULTI_CHANNELS        16U
/** @brief Number of Multi Setups in the base block. */
#define WSSR_MULTI_BASE_COUNT      16U
/** @brief Total number of Multi Setups in the SR extended block. */
#define WSSR_MULTI_SR_COUNT        32U
/** @brief Expected packed byte size of struct wssr_part. */
#define WSSR_PART_SIZE             18U
/** @brief Expected packed byte size of struct wssr_performance. */
#define WSSR_PERFORMANCE_SIZE      181U
/** @brief Expected packed byte size of struct wssr_indiv. */
#define WSSR_INDIV_SIZE            84U
/** @brief Expected packed byte size of struct wssr_patch. */
#define WSSR_PATCH_SIZE            426U
/** @brief Expected packed byte size of struct wssr_multimap. */
#define WSSR_MULTIMAP_SIZE         4U
/** @brief Expected packed byte size of struct wssr_multiset. */
#define WSSR_MULTISET_SIZE         86U
/** @brief Number of Wave Sequences per memory bank. */
#define WSSR_WAVESEQ_COUNT         32U
/** @brief Byte size of one Wave Sequence header entry. */
#define WSSR_WAVESEQ_HDR_SIZE      16U
/** @brief Number of Wave Sequence steps in a bank pool. */
#define WSSR_WAVESEQ_STEP_COUNT    501U
/** @brief Byte size of one Wave Sequence step entry. */
#define WSSR_WAVESEQ_STEP_SIZE     16U
/** @brief Length in characters of a Wave Sequence name (8 ASCII chars). */
#define WSSR_WAVESEQ_NAME_SIZE     8U
/** @brief Decoded byte offset where the 32 Wave Sequence names begin (8528). */
#define WSSR_WAVESEQ_NAMES_OFFSET                                                                  \
	((WSSR_WAVESEQ_COUNT * WSSR_WAVESEQ_HDR_SIZE) +                                            \
	 (WSSR_WAVESEQ_STEP_COUNT * WSSR_WAVESEQ_STEP_SIZE))
/** @brief Decoded byte offset where the 32 SR Multi Setup names begin (2752). */
#define WSSR_MULTI_SR_NAMES_OFFSET (WSSR_MULTI_SR_COUNT * WSSR_MULTISET_SIZE)
/** @} */

/**
 * @brief Section 5.1 Performance Part data structure (18 bytes).
 */
struct wssr_part {
	int8_t bank_num;
	int8_t patch_num;
	uint8_t level;
	int8_t output;
	uint8_t part_mode;
	uint8_t lo_key;
	uint8_t hi_key;
	uint8_t lo_vel;
	uint8_t hi_vel;
	int8_t trans;
	int8_t detune;
	uint8_t tunetab;
	uint8_t micro_tune_key;
	uint8_t midi_out_chan;
	uint8_t midi_prog_num;
	int8_t sus_enable;
	uint16_t delay;
} __packed;

/**
 * @brief Section 5.1 Performance data structure (181 bytes).
 */
struct wssr_performance {
	char perf_name[WSSR_NAME_SIZE];
	int8_t fx_perf_block[WSSR_FX_BLOCK_SIZE];
	struct wssr_part parts[WSSR_PERF_PARTS];
} __packed;

/**
 * @brief Section 5.2 Individual Wave (oscillator A..D) structure (84 bytes).
 */
struct wssr_indiv {
	int8_t wave_coarse;
	int8_t wave_fine;
	uint8_t wave_bank;
	uint16_t wave_num;
	int8_t wave_scale;

	uint8_t lfo1_rate;
	uint8_t lfo1_amt;
	uint8_t lfo1_delay;
	uint8_t lfo1_fade;
	uint8_t lfo1_shape;

	int8_t s1_lfo1_r;
	int8_t s1_lfo1_r_amt;
	int8_t s1_lfo1_a;
	int8_t s1_lfo1_a_amt;

	uint8_t lfo2_rate;
	uint8_t lfo2_amt;
	uint8_t lfo2_delay;
	uint8_t lfo2_fade;
	uint8_t lfo2_shape;

	int8_t s1_lfo2_r;
	int8_t s1_lfo2_r_amt;
	int8_t s1_lfo2_a;
	int8_t s1_lfo2_a_amt;

	uint8_t eg_rate1;
	uint8_t eg_rate2;
	uint8_t eg_rate3;
	uint8_t eg_rate4;

	uint8_t eg_level0;
	uint8_t eg_level1;
	uint8_t eg_level2;
	uint8_t eg_level3;
	uint8_t eg_level4;

	int8_t vel_eg_a;

	uint8_t aeg_rate1;
	uint8_t aeg_rate2;
	uint8_t aeg_rate3;
	uint8_t aeg_rate4;

	uint8_t aeg_level0;
	uint8_t aeg_level1;
	uint8_t aeg_level2;
	uint8_t aeg_level3;

	int8_t pitch_mac;
	int8_t fil_mac;
	int8_t amp_mac;
	int8_t pan_mac;
	int8_t env_mac;
	int8_t pw_range;

	int8_t s1_pitch;
	int8_t s1_pitch_amt;
	int8_t s2_pitch;
	int8_t s2_pitch_amt;

	int8_t key_filter;

	int8_t s1_filter;
	int8_t s1_filter_amt;
	int8_t s2_filter;
	int8_t s2_filter_amt;

	int8_t vel_aeg_a;
	int8_t vel_aeg_r;
	int8_t key_aeg_r;

	int8_t s1_amp;
	int8_t s1_amp_amt;
	int8_t s2_amp;
	int8_t s2_amp_amt;

	int8_t key_pan_amt;
	int8_t vel_pan_amt;

	uint8_t cutoff;
	uint8_t filter_exciter;

	int8_t vel_eg_r;
	int8_t key_eg_r;
	int8_t peg_amt;
	uint8_t peg_rate;
	int8_t vel_peg_a;
	int8_t indiv_level;

	int32_t lfo1_inc;
	int32_t lfo2_inc;

	int8_t patch_output;
	int8_t wave_num_exp;
} __packed;

/**
 * @brief Section 5.2 Patch data structure (426 bytes).
 */
struct wssr_patch {
	char patch_name[WSSR_NAME_SIZE];

	uint8_t mix_rate1;
	uint8_t mix_rate2;
	uint8_t mix_rate3;
	uint8_t mix_rate4;

	uint16_t mix_count1;
	uint16_t mix_count2;
	uint16_t mix_count3;
	uint16_t mix_count3b;
	uint16_t mix_count2b;
	uint16_t mix_count1b;
	uint16_t mix_count4;

	int32_t mix_xslope1;
	int32_t mix_xslope2;
	int32_t mix_xslope3;
	int32_t mix_xslope4;

	int32_t mix_yslope1;
	int32_t mix_yslope2;
	int32_t mix_yslope3;
	int32_t mix_yslope4;

	uint8_t mix_x0;
	uint8_t mix_x1;
	uint8_t mix_x2;
	uint8_t mix_x3;
	uint8_t mix_x4;

	uint8_t mix_y0;
	uint8_t mix_y1;
	uint8_t mix_y2;
	uint8_t mix_y3;
	uint8_t mix_y4;

	uint8_t mix_repeats;
	uint8_t mix_env_loop;

	uint8_t s1_mix_ac;
	int8_t s1_mix_ac_amt;
	uint8_t s2_mix_ac;
	int8_t s2_mix_ac_amt;
	uint8_t s1_mix_bd;
	int8_t s1_mix_bd_amt;
	uint8_t s2_mix_bd;
	int8_t s2_mix_bd_amt;

	int8_t number_of_waves;
	uint8_t hard_sync;
	int8_t bank_exp;
	int8_t dummy141;

	struct wssr_indiv wave_a;
	struct wssr_indiv wave_b;
	struct wssr_indiv wave_c;
	struct wssr_indiv wave_d;
} __packed;

/**
 * @brief Section 5.3 Multi Mode channel mapping entry (4 bytes).
 */
struct wssr_multimap {
	uint8_t chan_enable;
	uint8_t bank;
	uint8_t prog;
	uint8_t level;
} __packed;

/**
 * @brief Section 5.3 Multi Mode setup entry (86 bytes).
 */
struct wssr_multiset {
	uint8_t fx_chan;
	uint8_t fx_multi_block[WSSR_FX_BLOCK_SIZE];
	struct wssr_multimap map[WSSR_MULTI_CHANNELS];
} __packed;

BUILD_ASSERT(sizeof(struct wssr_part) == WSSR_PART_SIZE,
	     "struct wssr_part wire size mismatch");
BUILD_ASSERT(sizeof(struct wssr_performance) == WSSR_PERFORMANCE_SIZE,
	     "struct wssr_performance wire size mismatch");
BUILD_ASSERT(sizeof(struct wssr_indiv) == WSSR_INDIV_SIZE,
	     "struct wssr_indiv wire size mismatch");
BUILD_ASSERT(sizeof(struct wssr_patch) == WSSR_PATCH_SIZE,
	     "struct wssr_patch wire size mismatch");
BUILD_ASSERT(sizeof(struct wssr_multimap) == WSSR_MULTIMAP_SIZE,
	     "struct wssr_multimap wire size mismatch");
BUILD_ASSERT(sizeof(struct wssr_multiset) == WSSR_MULTISET_SIZE,
	     "struct wssr_multiset wire size mismatch");

#endif /* WSSR_TYPES_H_ */
