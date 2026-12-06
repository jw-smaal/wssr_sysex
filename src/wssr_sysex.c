/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_sysex.c
 * @brief Streaming Korg Wavestation SR SysEx parser and dump request sender.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#include <errno.h>
#include <string.h>

#include <zephyr/audio/midi_msg.h>
#include <zephyr/drivers/midi.h>

#include "wssr_lib.h"
#include "wssr_print.h"
#include "wssr_sysex.h"

/** @brief Number of payload bytes in a Single Performance/Patch Dump Request. */
#define WSSR_SINGLE_REQ_LEN 6U
/** @brief Number of payload bytes in a Bank Dump Request (All Perf/Patch/WS). */
#define WSSR_BANK_REQ_LEN   5U
/** @brief Number of payload bytes in a parameterless Dump Request (Multi). */
#define WSSR_SIMPLE_REQ_LEN 4U

/**
 * @brief Reset per-message state at the start of a new SysEx frame.
 */
static void wssr_sysex_reset_message(struct wssr_sysex_ctx *ctx)
{
	ctx->state = WSSR_RX_HEADER;
	ctx->decode_mode = WSSR_MODE_GENERIC_NIBBLE;
	ctx->header_len = 0U;
	ctx->meta_len = 0U;
	ctx->meta_expected = 0U;
	ctx->channel = 0U;
	ctx->func = 0U;
	ctx->raw_bytes = 0U;
	ctx->decoded_bytes = 0U;
	ctx->checksum_sum = 0U;
	ctx->has_pending = false;
	ctx->pending_byte = 0U;
	ctx->have_low_nibble = false;
	ctx->low_nibble = 0U;
	ctx->item_index = 0U;
	ctx->item_size = 0U;
	ctx->item_limit = 0U;
	ctx->item_pos = 0U;
	ctx->name_index = 0U;
	ctx->name_pos = 0U;
	ctx->preview_len = 0U;
}

/**
 * @brief Append a byte to the preview buffer if space remains.
 */
static void wssr_sysex_store_preview(struct wssr_sysex_ctx *ctx, uint8_t byte)
{
	if (ctx->preview_len < WSSR_SYSEX_PREVIEW_MAX) {
		ctx->preview[ctx->preview_len] = byte;
		ctx->preview_len++;
	}
}

/**
 * @brief Configure decode parameters based on the Korg Wavestation function code.
 */
static void wssr_sysex_configure_func(struct wssr_sysex_ctx *ctx)
{
	ctx->func = ctx->header[3];
	ctx->channel = ctx->header[1] & WSSR_SYSEX_CHAN_MASK;

	if (ctx->func == WSSR_FUNC_SINGLE_PERF_DUMP) {
		ctx->meta_expected = 2U;
		ctx->decode_mode = WSSR_MODE_SINGLE_PERF;
		ctx->item_size = WSSR_PERFORMANCE_SIZE;
		ctx->item_limit = 1U;
		ctx->state = WSSR_RX_META;
	} else if (ctx->func == WSSR_FUNC_ALL_PERF_DUMP) {
		ctx->meta_expected = 1U;
		ctx->decode_mode = WSSR_MODE_ALL_PERF;
		ctx->item_size = WSSR_PERFORMANCE_SIZE;
		ctx->item_limit = WSSR_BANK_PERFS;
		ctx->state = WSSR_RX_META;
	} else if (ctx->func == WSSR_FUNC_SINGLE_PATCH_DUMP) {
		ctx->meta_expected = 2U;
		ctx->decode_mode = WSSR_MODE_SINGLE_PATCH;
		ctx->item_size = WSSR_PATCH_SIZE;
		ctx->item_limit = 1U;
		ctx->state = WSSR_RX_META;
	} else if (ctx->func == WSSR_FUNC_ALL_PATCH_DUMP) {
		ctx->meta_expected = 1U;
		ctx->decode_mode = WSSR_MODE_ALL_PATCH;
		ctx->item_size = WSSR_PATCH_SIZE;
		ctx->item_limit = WSSR_BANK_PATCHES;
		ctx->state = WSSR_RX_META;
	} else if (ctx->func == WSSR_FUNC_MULTI_DUMP ||
		   ctx->func == WSSR_FUNC_MULTI_BLOCK_DUMP) {
		ctx->meta_expected = 0U;
		ctx->decode_mode = WSSR_MODE_MULTI;
		ctx->item_size = WSSR_MULTISET_SIZE;
		ctx->item_limit = WSSR_MULTI_BASE_COUNT;
		ctx->state = WSSR_RX_NIBBLE_PAYLOAD;
	} else if (ctx->func == WSSR_FUNC_MULTI_SR_EXP_DUMP) {
		ctx->meta_expected = 0U;
		ctx->decode_mode = WSSR_MODE_MULTI_SR;
		ctx->item_size = WSSR_MULTISET_SIZE;
		ctx->item_limit = WSSR_MULTI_SR_COUNT;
		ctx->state = WSSR_RX_NIBBLE_PAYLOAD;
	} else if (ctx->func == WSSR_FUNC_WAVE_SEQ_DUMP) {
		ctx->meta_expected = 1U;
		ctx->decode_mode = WSSR_MODE_WAVE_SEQ;
		ctx->item_size = 0U;
		ctx->item_limit = 0U;
		ctx->state = WSSR_RX_META;
	} else if (ctx->func == WSSR_FUNC_SYSTEM_DUMP ||
		   ctx->func == WSSR_FUNC_MICROTUNE_DUMP ||
		   ctx->func == WSSR_FUNC_PROG_MAP_DUMP ||
		   ctx->func == WSSR_FUNC_SYSTEM_SR_DUMP) {
		ctx->meta_expected = 0U;
		ctx->decode_mode = WSSR_MODE_GENERIC_NIBBLE;
		ctx->item_size = 0U;
		ctx->item_limit = 0U;
		ctx->state = WSSR_RX_NIBBLE_PAYLOAD;
	} else if (ctx->func == WSSR_FUNC_ALL_DATA_DUMP) {
		ctx->meta_expected = 1U;
		ctx->decode_mode = WSSR_MODE_GENERIC_NIBBLE;
		ctx->item_size = 0U;
		ctx->item_limit = 0U;
		ctx->state = WSSR_RX_META;
	} else {
		ctx->meta_expected = 0U;
		ctx->state = WSSR_RX_RAW_PAYLOAD;
	}
}

/**
 * @brief Dispatch one fully decoded structure to the console formatter.
 */
static void wssr_sysex_emit_item(struct wssr_sysex_ctx *ctx)
{
	if (ctx->decode_mode == WSSR_MODE_SINGLE_PERF) {
		const struct wssr_performance *perf =
			(const struct wssr_performance *)ctx->item_buf;

		wssr_print_performance_detail(ctx->meta[0], ctx->meta[1], perf);
	} else if (ctx->decode_mode == WSSR_MODE_ALL_PERF) {
		const struct wssr_performance *perf =
			(const struct wssr_performance *)ctx->item_buf;

		wssr_print_performance_summary(ctx->meta[0], ctx->item_index, perf);
	} else if (ctx->decode_mode == WSSR_MODE_SINGLE_PATCH) {
		const struct wssr_patch *patch = (const struct wssr_patch *)ctx->item_buf;

		wssr_print_patch_detail(ctx->meta[0], ctx->meta[1], patch);
	} else if (ctx->decode_mode == WSSR_MODE_ALL_PATCH) {
		const struct wssr_patch *patch = (const struct wssr_patch *)ctx->item_buf;

		wssr_print_patch_summary(ctx->meta[0], ctx->item_index, patch);
	} else if (ctx->decode_mode == WSSR_MODE_MULTI ||
		   ctx->decode_mode == WSSR_MODE_MULTI_SR) {
		const struct wssr_multiset *ms = (const struct wssr_multiset *)ctx->item_buf;

		wssr_print_multiset_summary(ctx->item_index, ms);
	}
}

/**
 * @brief Consume one decoded 8-bit byte from the nibble reassembler.
 */
static void wssr_sysex_consume_decoded_byte(struct wssr_sysex_ctx *ctx, uint8_t value)
{
	uint32_t offset = ctx->decoded_bytes;

	ctx->decoded_bytes++;
	wssr_lib_on_decoded_byte(ctx->lib, value);

	if (ctx->decode_mode == WSSR_MODE_WAVE_SEQ) {
		if (offset >= WSSR_WAVESEQ_NAMES_OFFSET && ctx->name_index < WSSR_WAVESEQ_COUNT) {
			ctx->name_buf[ctx->name_pos] = (char)value;
			ctx->name_pos++;
			if (ctx->name_pos >= WSSR_WAVESEQ_NAME_SIZE) {
				wssr_print_waveseq_name(ctx->meta[0], ctx->name_index,
							ctx->name_buf);
				ctx->name_index++;
				ctx->name_pos = 0U;
				ctx->item_index++;
			}
		}
		return;
	}

	if (ctx->item_size == 0U) {
		wssr_sysex_store_preview(ctx, value);
		return;
	}

	if (ctx->item_index < ctx->item_limit) {
		ctx->item_buf[ctx->item_pos] = value;
		ctx->item_pos++;

		if (ctx->item_pos >= ctx->item_size) {
			wssr_sysex_emit_item(ctx);
			ctx->item_index++;
			ctx->item_pos = 0U;
		}
		return;
	}

	if (ctx->decode_mode == WSSR_MODE_MULTI_SR && offset >= WSSR_MULTI_SR_NAMES_OFFSET &&
	    ctx->name_index < WSSR_MULTI_SR_COUNT) {
		ctx->name_buf[ctx->name_pos] = (char)value;
		ctx->name_pos++;
		if (ctx->name_pos >= WSSR_NAME_SIZE) {
			wssr_print_multiset_name(ctx->name_index, ctx->name_buf);
			ctx->name_index++;
			ctx->name_pos = 0U;
		}
	}
}

/**
 * @brief Process one confirmed nibblized wire byte (excluding trailing checksum).
 */
static void wssr_sysex_process_nibble_wire_byte(struct wssr_sysex_ctx *ctx, uint8_t wire_byte)
{
	ctx->checksum_sum += wire_byte;

	if (!ctx->have_low_nibble) {
		ctx->low_nibble = wire_byte & WSSR_NIBBLE_MASK;
		ctx->have_low_nibble = true;
	} else {
		uint8_t high_nibble = wire_byte & WSSR_NIBBLE_MASK;
		uint8_t decoded =
			(uint8_t)((high_nibble << WSSR_NIBBLE_HIGH_SHIFT) | ctx->low_nibble);

		ctx->have_low_nibble = false;
		wssr_sysex_consume_decoded_byte(ctx, decoded);
	}
}

/**
 * @brief Process one incoming 7-bit SysEx byte through the state machine.
 */
static void wssr_sysex_feed_byte(struct wssr_sysex_ctx *ctx, uint8_t byte)
{
	ctx->raw_bytes++;

	if (ctx->state == WSSR_RX_HEADER) {
		ctx->header[ctx->header_len] = byte;
		ctx->header_len++;
		wssr_sysex_store_preview(ctx, byte);

		if (ctx->header_len == WSSR_SYSEX_HDR_LEN) {
			bool is_korg = (ctx->header[0] == WSSR_SYSEX_MFR_KORG);
			bool is_chan = ((ctx->header[1] & WSSR_SYSEX_CHAN_PREFIX_MASK) ==
					WSSR_SYSEX_CHAN_PREFIX);
			bool is_ws = (ctx->header[2] == WSSR_SYSEX_MODEL_WS);

			if (is_korg && is_chan && is_ws) {
				ctx->preview_len = 0U;
				wssr_sysex_configure_func(ctx);
				if (ctx->state == WSSR_RX_NIBBLE_PAYLOAD) {
					wssr_print_dump_banner(ctx->msg_count + 1U, ctx->channel,
							       ctx->func, ctx->meta, 0U);
				}
			} else {
				ctx->state = WSSR_RX_NON_WSSR;
			}
		}
		return;
	}

	if (ctx->state == WSSR_RX_META) {
		ctx->meta[ctx->meta_len] = byte;
		ctx->meta_len++;
		if (ctx->meta_len >= ctx->meta_expected) {
			wssr_print_dump_banner(ctx->msg_count + 1U, ctx->channel, ctx->func,
					       ctx->meta, ctx->meta_len);
			wssr_lib_on_dump_start(ctx->lib, ctx->func, ctx->meta[0]);
			ctx->state = WSSR_RX_NIBBLE_PAYLOAD;
		}
		return;
	}

	if (ctx->state == WSSR_RX_NIBBLE_PAYLOAD) {
		if (ctx->has_pending) {
			wssr_sysex_process_nibble_wire_byte(ctx, ctx->pending_byte);
		}
		ctx->pending_byte = byte;
		ctx->has_pending = true;
		return;
	}

	if (ctx->state == WSSR_RX_RAW_PAYLOAD || ctx->state == WSSR_RX_NON_WSSR) {
		wssr_sysex_store_preview(ctx, byte);
	}
}

/**
 * @brief Finalise the current SysEx message when END or COMPLETE arrives.
 */
static void wssr_sysex_finish_message(struct wssr_sysex_ctx *ctx)
{
	struct midi_stats stats;
	bool have_stats = false;

	ctx->msg_count++;

	if (ctx->midi_dev != NULL) {
		if (midi_get_stats(ctx->midi_dev, &stats) == 0) {
			have_stats = true;
		}
	}

	if (ctx->state == WSSR_RX_NIBBLE_PAYLOAD) {
		uint8_t calc_cs = (uint8_t)(ctx->checksum_sum & WSSR_CHECKSUM_MASK);
		uint8_t recv_cs = ctx->pending_byte;
		bool cs_ok = false;

		if (ctx->has_pending && calc_cs == recv_cs) {
			cs_ok = true;
		}

		if (ctx->item_size == 0U && ctx->preview_len > 0U) {
			wssr_print_hex_preview("Decoded preview", ctx->preview, ctx->preview_len);
		}

		uint32_t rx_overruns = 0U;

		if (have_stats) {
			rx_overruns = stats.rx_overruns;
		}

		wssr_print_dump_footer(ctx->raw_bytes, ctx->decoded_bytes, ctx->item_index,
				       ctx->has_pending, recv_cs, calc_cs, cs_ok, rx_overruns,
				       have_stats);
		wssr_lib_on_dump_complete(ctx->lib, cs_ok, rx_overruns);
	} else if (ctx->state == WSSR_RX_RAW_PAYLOAD) {
		wssr_print_dump_banner(ctx->msg_count, ctx->channel, ctx->func, NULL, 0U);
		wssr_print_raw_message(ctx->func, ctx->preview, ctx->preview_len, ctx->raw_bytes);
	} else if (ctx->state == WSSR_RX_NON_WSSR || ctx->state == WSSR_RX_HEADER ||
		   ctx->state == WSSR_RX_META) {
		wssr_print_foreign_sysex(ctx->msg_count, ctx->preview, ctx->preview_len,
					 ctx->raw_bytes);
	}

	ctx->state = WSSR_RX_IDLE;
}

void wssr_sysex_init(struct wssr_sysex_ctx *ctx, const struct device *midi_dev)
{
	if (ctx == NULL) {
		return;
	}

	memset(ctx, 0, sizeof(*ctx));
	ctx->midi_dev = midi_dev;
	ctx->state = WSSR_RX_IDLE;
}

void wssr_sysex_set_librarian(struct wssr_sysex_ctx *ctx, struct wssr_lib_ctx *lib)
{
	if (ctx == NULL) {
		return;
	}

	ctx->lib = lib;
}

void wssr_sysex_on_chunk(uint8_t group, uint8_t status, const uint8_t *data, size_t len,
			 void *user_data)
{
	struct wssr_sysex_ctx *ctx = (struct wssr_sysex_ctx *)user_data;

	ARG_UNUSED(group);

	if (ctx == NULL) {
		return;
	}

	if (status == MIDI_MSG_SYSEX7_START || status == MIDI_MSG_SYSEX7_COMPLETE) {
		wssr_sysex_reset_message(ctx);
	} else if (ctx->state == WSSR_RX_IDLE) {
		return;
	}

	for (size_t i = 0U; i < len; i++) {
		wssr_sysex_feed_byte(ctx, data[i]);
	}

	if (status == MIDI_MSG_SYSEX7_END || status == MIDI_MSG_SYSEX7_COMPLETE) {
		wssr_sysex_finish_message(ctx);
	}
}

/**
 * @brief Send a 6-byte single-packet SysEx7 dump request message.
 */
static int wssr_sysex_send_single_req(const struct device *midi_dev, uint8_t group, uint8_t channel,
				      uint8_t func, uint8_t bank, uint8_t index)
{
	uint8_t payload[WSSR_SINGLE_REQ_LEN];
	struct midi_ump ump;

	if (midi_dev == NULL) {
		return -EINVAL;
	}

	payload[0] = WSSR_SYSEX_MFR_KORG;
	payload[1] = (uint8_t)(WSSR_SYSEX_CHAN_PREFIX | (channel & WSSR_SYSEX_CHAN_MASK));
	payload[2] = WSSR_SYSEX_MODEL_WS;
	payload[3] = func;
	payload[4] = bank & MIDI_MSG_DATA_MASK;
	payload[5] = index & MIDI_MSG_DATA_MASK;

	ump = midi_msg_sysex7_pack(group, MIDI_MSG_SYSEX7_COMPLETE, WSSR_SINGLE_REQ_LEN, payload);

	return midi_send(midi_dev, ump);
}

int wssr_sysex_request_single_perf(const struct device *midi_dev, uint8_t group, uint8_t channel,
				   uint8_t bank, uint8_t perf)
{
	return wssr_sysex_send_single_req(midi_dev, group, channel, WSSR_FUNC_SINGLE_PERF_REQ, bank,
					  perf);
}

int wssr_sysex_request_single_patch(const struct device *midi_dev, uint8_t group, uint8_t channel,
				    uint8_t bank, uint8_t patch)
{
	return wssr_sysex_send_single_req(midi_dev, group, channel, WSSR_FUNC_SINGLE_PATCH_REQ,
					  bank, patch);
}

/**
 * @brief Send a 5-byte single-packet SysEx7 bank dump request message.
 */
static int wssr_sysex_send_bank_req(const struct device *midi_dev, uint8_t group, uint8_t channel,
				    uint8_t func, uint8_t bank)
{
	uint8_t payload[WSSR_BANK_REQ_LEN];
	struct midi_ump ump;

	if (midi_dev == NULL) {
		return -EINVAL;
	}

	payload[0] = WSSR_SYSEX_MFR_KORG;
	payload[1] = (uint8_t)(WSSR_SYSEX_CHAN_PREFIX | (channel & WSSR_SYSEX_CHAN_MASK));
	payload[2] = WSSR_SYSEX_MODEL_WS;
	payload[3] = func;
	payload[4] = bank & MIDI_MSG_DATA_MASK;

	ump = midi_msg_sysex7_pack(group, MIDI_MSG_SYSEX7_COMPLETE, WSSR_BANK_REQ_LEN, payload);

	return midi_send(midi_dev, ump);
}

int wssr_sysex_request_all_perf(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank)
{
	return wssr_sysex_send_bank_req(midi_dev, group, channel, WSSR_FUNC_ALL_PERF_REQ, bank);
}

int wssr_sysex_request_all_patch(const struct device *midi_dev, uint8_t group, uint8_t channel,
				 uint8_t bank)
{
	return wssr_sysex_send_bank_req(midi_dev, group, channel, WSSR_FUNC_ALL_PATCH_REQ, bank);
}

int wssr_sysex_request_wave_seq(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank)
{
	return wssr_sysex_send_bank_req(midi_dev, group, channel, WSSR_FUNC_WAVE_SEQ_REQ, bank);
}

int wssr_sysex_request_all_data(const struct device *midi_dev, uint8_t group, uint8_t channel,
				uint8_t bank)
{
	return wssr_sysex_send_bank_req(midi_dev, group, channel, WSSR_FUNC_ALL_DATA_REQ, bank);
}

int wssr_sysex_request_multi(const struct device *midi_dev, uint8_t group, uint8_t channel)
{
	uint8_t payload[WSSR_SIMPLE_REQ_LEN];
	struct midi_ump ump;

	if (midi_dev == NULL) {
		return -EINVAL;
	}

	payload[0] = WSSR_SYSEX_MFR_KORG;
	payload[1] = (uint8_t)(WSSR_SYSEX_CHAN_PREFIX | (channel & WSSR_SYSEX_CHAN_MASK));
	payload[2] = WSSR_SYSEX_MODEL_WS;
	payload[3] = WSSR_FUNC_MULTI_REQ;

	ump = midi_msg_sysex7_pack(group, MIDI_MSG_SYSEX7_COMPLETE, WSSR_SIMPLE_REQ_LEN, payload);

	return midi_send(midi_dev, ump);
}
