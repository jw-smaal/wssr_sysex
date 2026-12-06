/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_print.h
 * @brief Console output formatters for decoded Korg Wavestation SR SysEx data.
 *
 * Provides detailed multi-line breakdowns for single Performance and Patch
 * dumps, compact one-line summaries for bank and Multi dumps, and hexadecimal
 * previews for unrecognised or non-Wavestation SysEx messages.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#ifndef WSSR_PRINT_H_
#define WSSR_PRINT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wssr_types.h"

/**
 * @brief Print a banner line when a Wavestation SR SysEx dump begins.
 *
 * @param msg_num  1-based message counter.
 * @param channel  0-based MIDI channel (0 to 15).
 * @param func     Korg Wavestation function code byte.
 * @param meta     Optional function-specific metadata bytes (bank / index).
 * @param meta_len Number of valid bytes in ``meta``.
 */
void wssr_print_dump_banner(uint32_t msg_num, uint8_t channel, uint8_t func, const uint8_t *meta,
			    uint8_t meta_len);

/**
 * @brief Print a detailed multi-line breakdown of a Single Performance dump.
 *
 * @param bank Bank index from the SysEx header.
 * @param idx  Performance index within the bank (0 to 49).
 * @param perf Pointer to the decoded Performance structure.
 */
void wssr_print_performance_detail(uint8_t bank, uint8_t idx, const struct wssr_performance *perf);

/**
 * @brief Print a compact single-line summary of one Performance in a bank dump.
 *
 * @param bank Bank index from the SysEx header.
 * @param idx  Performance index within the bank (0 to 49).
 * @param perf Pointer to the decoded Performance structure.
 */
void wssr_print_performance_summary(uint8_t bank, uint16_t idx,
				    const struct wssr_performance *perf);

/**
 * @brief Print a detailed multi-line breakdown of a Single Patch dump.
 *
 * @param bank  Bank index from the SysEx header.
 * @param idx   Patch index within the bank (0 to 34).
 * @param patch Pointer to the decoded Patch structure.
 */
void wssr_print_patch_detail(uint8_t bank, uint8_t idx, const struct wssr_patch *patch);

/**
 * @brief Print a compact single-line summary of one Patch in a bank dump.
 *
 * @param bank  Bank index from the SysEx header.
 * @param idx   Patch index within the bank (0 to 34).
 * @param patch Pointer to the decoded Patch structure.
 */
void wssr_print_patch_summary(uint8_t bank, uint16_t idx, const struct wssr_patch *patch);

/**
 * @brief Print a compact single-line summary of one Multi Mode setup.
 *
 * @param idx Multi setup index (0 to 31).
 * @param ms  Pointer to the decoded Multi Setup structure.
 */
void wssr_print_multiset_summary(uint16_t idx, const struct wssr_multiset *ms);

/**
 * @brief Print one Multi Mode setup name from an SR Expanded Multi Dump (0x62).
 *
 * @param idx  Multi setup index (0 to 31).
 * @param name Pointer to the 16-byte ASCII name field.
 */
void wssr_print_multiset_name(uint16_t idx, const char name[WSSR_NAME_SIZE]);

/**
 * @brief Print one Wave Sequence name from a Wave Sequence Bank Dump (0x54).
 *
 * @param bank Bank index from the SysEx header.
 * @param idx  Wave Sequence index within the bank (0 to 31).
 * @param name Pointer to the 8-byte ASCII name field.
 */
void wssr_print_waveseq_name(uint8_t bank, uint16_t idx, const char name[WSSR_WAVESEQ_NAME_SIZE]);

/**
 * @brief Print a hexadecimal preview of raw or decoded bytes.
 *
 * @param label Descriptive prefix printed before the hex bytes.
 * @param data  Byte array to print.
 * @param len   Number of bytes in ``data``.
 */
void wssr_print_hex_preview(const char *label, const uint8_t *data, size_t len);

/**
 * @brief Print a summary footer at the end of a nibblized Wavestation dump.
 *
 * @param raw_bytes     Total 7-bit SysEx payload bytes received.
 * @param decoded_bytes Total 8-bit decoded payload bytes produced.
 * @param items         Number of complete structures decoded.
 * @param has_checksum  True if a trailing checksum byte was present.
 * @param recv_cs       Received checksum byte.
 * @param calc_cs       Calculated 7-bit checksum byte.
 * @param cs_ok         True if ``recv_cs == calc_cs``.
 * @param rx_overruns   MIDI UART RX queue overrun counter.
 * @param have_stats    True if ``rx_overruns`` was read from the driver.
 */
void wssr_print_dump_footer(uint32_t raw_bytes, uint32_t decoded_bytes, uint16_t items,
			    bool has_checksum, uint8_t recv_cs, uint8_t calc_cs, bool cs_ok,
			    uint32_t rx_overruns, bool have_stats);

/**
 * @brief Print a short non-nibblized Wavestation message (e.g. Parameter Change).
 *
 * @param func      Korg Wavestation function code byte.
 * @param data      Captured payload bytes.
 * @param len       Number of captured bytes in ``data``.
 * @param raw_bytes Total SysEx payload bytes received.
 */
void wssr_print_raw_message(uint8_t func, const uint8_t *data, size_t len, uint32_t raw_bytes);

/**
 * @brief Print a summary of a non-Wavestation SysEx message.
 *
 * @param msg_num   1-based message counter.
 * @param data      Captured leading bytes.
 * @param len       Number of captured bytes in ``data``.
 * @param raw_bytes Total SysEx payload bytes received.
 */
void wssr_print_foreign_sysex(uint32_t msg_num, const uint8_t *data, size_t len,
			      uint32_t raw_bytes);

#endif /* WSSR_PRINT_H_ */
