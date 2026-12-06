/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_sysex.h
 * @brief Streaming Korg Wavestation SR SysEx parser and dump request builder.
 *
 * Consumes unpacked UMP SysEx7 chunks (0 to 6 bytes per call) from
 * ``midi_msg_dispatch()``, pairs Korg LS/MS nibbles on the fly, verifies the
 * 7-bit payload checksum, and decodes Performances, Patches, and Multi Setups
 * one structure at a time without dynamic memory allocation.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#ifndef WSSR_SYSEX_H_
#define WSSR_SYSEX_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/device.h>

#include "wssr_types.h"

struct wssr_lib_ctx;

/** @brief Number of header bytes preceding function-specific metadata. */
#define WSSR_SYSEX_HDR_LEN     4U
/** @brief Maximum number of function-specific metadata bytes before payload. */
#define WSSR_SYSEX_MAX_META    2U
/** @brief Maximum raw preview bytes stored for non-structured SysEx messages. */
#define WSSR_SYSEX_PREVIEW_MAX 32U
/** @brief Size of the single-item decode staging buffer (largest struct). */
#define WSSR_ITEM_BUF_SIZE     WSSR_PATCH_SIZE

/**
 * @brief Internal states of the streaming SysEx parser.
 */
enum wssr_rx_state {
	/** @brief Waiting for a SysEx7 START or COMPLETE packet. */
	WSSR_RX_IDLE = 0,
	/** @brief Collecting Korg header bytes (42 3n 28 func). */
	WSSR_RX_HEADER,
	/** @brief Collecting function-specific metadata (bank / index). */
	WSSR_RX_META,
	/** @brief Streaming nibblized payload bytes with 1-byte checksum lookahead. */
	WSSR_RX_NIBBLE_PAYLOAD,
	/** @brief Collecting short raw 7-bit parameter/mode change payload. */
	WSSR_RX_RAW_PAYLOAD,
	/** @brief Passing through non-Wavestation SysEx bytes for summary output. */
	WSSR_RX_NON_WSSR,
};

/**
 * @brief Payload decoding mode selected by the Wavestation function code.
 */
enum wssr_decode_mode {
	/** @brief Generic nibblized payload (e.g. Wave Sequence or All Data). */
	WSSR_MODE_GENERIC_NIBBLE = 0,
	/** @brief Single Performance dump (0x49). */
	WSSR_MODE_SINGLE_PERF,
	/** @brief All Performance bank dump (0x4D). */
	WSSR_MODE_ALL_PERF,
	/** @brief Single Patch dump (0x40). */
	WSSR_MODE_SINGLE_PATCH,
	/** @brief All Patch bank dump (0x4C). */
	WSSR_MODE_ALL_PATCH,
	/** @brief Multi Mode setup dump (0x55 / 0x5E). */
	WSSR_MODE_MULTI,
	/** @brief SR Expanded Multi Mode setup dump (0x62: 32 multisets + 32 names). */
	WSSR_MODE_MULTI_SR,
	/** @brief Wave Sequence bank dump (0x54: 32 headers + 501 steps + 32 names). */
	WSSR_MODE_WAVE_SEQ,
};

/**
 * @brief Encapsulated state for the streaming Wavestation SR SysEx parser.
 */
struct wssr_sysex_ctx {
	/** @brief MIDI device handle used for stats reporting. */
	const struct device *midi_dev;
	/** @brief Optional bank librarian context for RAM-staged LittleFS capture. */
	struct wssr_lib_ctx *lib;
	/** @brief Current parser state machine state. */
	enum wssr_rx_state state;
	/** @brief Active structured decode mode. */
	enum wssr_decode_mode decode_mode;
	/** @brief Total SysEx messages completed since boot. */
	uint32_t msg_count;

	/** @brief Captured header bytes (mfr, chan, model, func). */
	uint8_t header[WSSR_SYSEX_HDR_LEN];
	/** @brief Number of header bytes collected so far. */
	uint8_t header_len;

	/** @brief Captured function-specific metadata (bank, optional index). */
	uint8_t meta[WSSR_SYSEX_MAX_META];
	/** @brief Number of metadata bytes collected so far. */
	uint8_t meta_len;
	/** @brief Expected number of metadata bytes for the current function. */
	uint8_t meta_expected;

	/** @brief MIDI channel extracted from the 0x3n format byte (0..15). */
	uint8_t channel;
	/** @brief Korg Wavestation function code byte. */
	uint8_t func;

	/** @brief Total raw SysEx payload bytes seen in the current message. */
	uint32_t raw_bytes;
	/** @brief Total decoded 8-bit bytes produced in the current message. */
	uint32_t decoded_bytes;
	/** @brief Running sum of payload bytes for 7-bit checksum verification. */
	uint32_t checksum_sum;

	/** @brief True when pending_byte holds a lookahead byte awaiting next byte. */
	bool has_pending;
	/** @brief One-byte lookahead buffer so the trailing checksum is isolated. */
	uint8_t pending_byte;

	/** @brief True when waiting for the MS nibble to complete an 8-bit byte. */
	bool have_low_nibble;
	/** @brief Stored LS nibble (bits 0..3) of the byte being reassembled. */
	uint8_t low_nibble;

	/** @brief Number of structured items decoded in the current dump. */
	uint16_t item_index;
	/** @brief Byte size of one structured item for the active decode_mode. */
	uint16_t item_size;
	/** @brief Maximum expected items for the active decode_mode. */
	uint16_t item_limit;
	/** @brief Current write offset inside item_buf. */
	uint16_t item_pos;

	/** @brief Static staging buffer for one decoded Performance/Patch/Multi. */
	uint8_t item_buf[WSSR_ITEM_BUF_SIZE];

	/** @brief Trailing name index decoded in 0x54 or 0x62 dumps (0..31). */
	uint16_t name_index;
	/** @brief Current write offset inside name_buf. */
	uint8_t name_pos;
	/** @brief Staging buffer for one decoded Wave Sequence or Multi name. */
	char name_buf[WSSR_NAME_SIZE];

	/** @brief Short raw preview buffer for non-structured or foreign SysEx. */
	uint8_t preview[WSSR_SYSEX_PREVIEW_MAX];
	/** @brief Number of valid bytes in preview. */
	uint8_t preview_len;
};

/**
 * @brief Initialise a Wavestation SR SysEx parser context.
 *
 * @param ctx      Parser context to initialise.
 * @param midi_dev Associated MIDI device (may be NULL if stats are not needed).
 */
void wssr_sysex_init(struct wssr_sysex_ctx *ctx, const struct device *midi_dev);

/**
 * @brief Attach an optional internal-flash bank librarian to the parser.
 *
 * @param ctx Parser context.
 * @param lib Librarian context (may be NULL to detach).
 */
void wssr_sysex_set_librarian(struct wssr_sysex_ctx *ctx, struct wssr_lib_ctx *lib);

/**
 * @brief Feed one unpacked UMP SysEx7 chunk into the streaming parser.
 *
 * Designed to be registered directly as the ``sysex7`` callback in
 * ``struct midi_msg_callbacks``.
 *
 * @param group     UMP group (0 to 15).
 * @param status    SysEx7 framing status (``MIDI_MSG_SYSEX7_*``).
 * @param data      Pointer to 0 to 6 payload bytes.
 * @param len       Number of valid bytes in ``data``.
 * @param user_data Pointer to ``struct wssr_sysex_ctx``.
 */
void wssr_sysex_on_chunk(uint8_t group, uint8_t status, const uint8_t *data, size_t len,
			 void *user_data);

/**
 * @brief Transmit a Korg Wavestation SR Single Performance Dump Request.
 *
 * Sends ``F0 42 3n 28 19 <bank> <perf> F7`` packaged as UMP SysEx7 packets.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, 2 = CARD, 3 = ROM, ...).
 * @param perf     Performance number within the bank (0 to 49).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_single_perf(const struct device *midi_dev, uint8_t group, uint8_t channel,
				   uint8_t bank, uint8_t perf);

/**
 * @brief Transmit a Korg Wavestation SR Single Patch Dump Request.
 *
 * Sends ``F0 42 3n 28 10 <bank> <patch> F7`` packaged as UMP SysEx7 packets.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, 2 = CARD, 3 = ROM, ...).
 * @param patch    Patch number within the bank (0 to 34).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_single_patch(const struct device *midi_dev, uint8_t group, uint8_t channel,
				    uint8_t bank, uint8_t patch);

/**
 * @brief Transmit a Korg Wavestation SR All Performance Bank Dump Request.
 *
 * Sends ``F0 42 3n 28 1D <bank> F7``.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, ...).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_all_perf(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank);

/**
 * @brief Transmit a Korg Wavestation SR All Patch Bank Dump Request.
 *
 * Sends ``F0 42 3n 28 1C <bank> F7``.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, ...).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_all_patch(const struct device *midi_dev, uint8_t group, uint8_t channel,
				 uint8_t bank);

/**
 * @brief Transmit a Korg Wavestation SR Wave Sequence Bank Dump Request.
 *
 * Sends ``F0 42 3n 28 0C <bank> F7``.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, ...).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_wave_seq(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank);

/**
 * @brief Transmit a Korg Wavestation SR All Data Dump Request.
 *
 * Sends ``F0 42 3n 28 0F <bank> F7``.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @param bank     Bank index (0 = RAM1, 1 = RAM2, ...).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_all_data(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank);

/**
 * @brief Transmit a Korg Wavestation SR Multi Mode Setup Dump Request.
 *
 * Sends ``F0 42 3n 28 06 F7``.
 *
 * @param midi_dev MIDI device instance.
 * @param group    UMP group (0 to 15).
 * @param channel  MIDI channel (0 to 15).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_sysex_request_multi(const struct device *midi_dev, uint8_t group, uint8_t channel);

#endif /* WSSR_SYSEX_H_ */
