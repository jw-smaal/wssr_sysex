/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_shell.c
 * @brief Zephyr shell commands for Korg Wavestation SR SysEx requests and stats.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/drivers/midi.h>
#include <zephyr/shell/shell.h>

#include "wssr_lib.h"
#include "wssr_shell.h"
#include "wssr_sysex.h"
#include "wssr_types.h"

/** @brief Minimum 1-based MIDI channel accepted by the shell. */
#define WSSR_SHELL_CHAN_MIN  1UL
/** @brief Maximum 1-based MIDI channel accepted by the shell. */
#define WSSR_SHELL_CHAN_MAX  16UL
/** @brief Maximum bank index accepted by dump request commands. */
#define WSSR_SHELL_BANK_MAX  15UL
/** @brief Maximum Performance index within a bank (0 to 49). */
#define WSSR_SHELL_PERF_MAX  (WSSR_BANK_PERFS - 1U)
/** @brief Maximum Patch index within a bank (0 to 34). */
#define WSSR_SHELL_PATCH_MAX (WSSR_BANK_PATCHES - 1U)

/**
 * @brief Encapsulated context shared with Zephyr shell command handlers.
 */
struct wssr_shell_ctx {
	const struct device *midi_dev;
	const struct wssr_sysex_ctx *sysex;
	struct wssr_lib_ctx *lib;
	atomic_t *req_channel;
	uint8_t ump_group;
};

static struct wssr_shell_ctx wssr_sh_ctx;

/**
 * @brief Parse an unsigned integer shell argument within [min_val, max_val].
 */
static int wssr_parse_u8(const struct shell *sh, const char *arg, unsigned long min_val,
			 unsigned long max_val, const char *label, uint8_t *out)
{
	int err = 0;
	unsigned long val = shell_strtoul(arg, 0, &err);

	if (err != 0 || val < min_val || val > max_val) {
		shell_error(sh, "Invalid %s '%s' (expected %lu..%lu)", label, arg, min_val,
			    max_val);
		return -EINVAL;
	}

	*out = (uint8_t)val;
	return 0;
}

/**
 * @brief Return the current 0-based MIDI channel from shared atomic state.
 */
static uint8_t wssr_current_channel(void)
{
	if (wssr_sh_ctx.req_channel == NULL) {
		return 0U;
	}

	return (uint8_t)(atomic_get(wssr_sh_ctx.req_channel) & WSSR_SYSEX_CHAN_MASK);
}

/**
 * @brief Verify that the shell has been bound to a ready MIDI device.
 */
static bool wssr_shell_ready(const struct shell *sh)
{
	if (wssr_sh_ctx.midi_dev == NULL) {
		shell_error(sh, "MIDI device not initialised");
		return false;
	}

	return true;
}

static int cmd_wssr_ch(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t ch_1based;
	int ret;

	if (wssr_sh_ctx.req_channel == NULL) {
		shell_error(sh, "Channel state not initialised");
		return -ENODEV;
	}

	if (argc == 1U) {
		shell_print(sh, "Active MIDI channel: %u (format byte 0x%02X)",
			    (unsigned int)(wssr_current_channel() + 1U),
			    (unsigned int)(WSSR_SYSEX_CHAN_PREFIX | wssr_current_channel()));
		return 0;
	}

	ret = wssr_parse_u8(sh, argv[1], WSSR_SHELL_CHAN_MIN, WSSR_SHELL_CHAN_MAX, "channel",
			    &ch_1based);
	if (ret < 0) {
		return ret;
	}

	atomic_set(wssr_sh_ctx.req_channel, (atomic_val_t)(ch_1based - 1U));
	shell_print(sh, "MIDI channel set to %u (format byte 0x%02X)", ch_1based,
		    (unsigned int)(WSSR_SYSEX_CHAN_PREFIX | (ch_1based - 1U)));
	return 0;
}

static int cmd_wssr_perf(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t idx;
	uint8_t ch;
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ret = wssr_parse_u8(sh, argv[2], 0UL, WSSR_SHELL_PERF_MAX, "performance", &idx);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	ret = wssr_sysex_request_single_perf(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank,
					     idx);
	if (ret < 0) {
		shell_error(sh, "Single Performance request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: Single Performance Request (Ch %u, Bank %u, Index %u)",
		    (unsigned int)(ch + 1U), bank, idx);
	return 0;
}

static int cmd_wssr_patch(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t idx;
	uint8_t ch;
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ret = wssr_parse_u8(sh, argv[2], 0UL, WSSR_SHELL_PATCH_MAX, "patch", &idx);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	ret = wssr_sysex_request_single_patch(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank,
					      idx);
	if (ret < 0) {
		shell_error(sh, "Single Patch request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: Single Patch Request (Ch %u, Bank %u, Index %u)",
		    (unsigned int)(ch + 1U), bank, idx);
	return 0;
}

static bool wssr_lib_ready(const struct shell *sh)
{
	if (wssr_sh_ctx.lib == NULL) {
		shell_error(sh, "Bank librarian not initialised");
		return false;
	}

	return true;
}

static int cmd_wssr_allperf(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	if (argc >= 3U) {
		if (!wssr_lib_ready(sh)) {
			return -ENODEV;
		}

		shell_print(sh, "Grabbing Performances (Ch %u, Bank %u) into %s/%s.prf...",
			    (unsigned int)(ch + 1U), bank, WSSR_LIB_MOUNT_POINT, argv[2]);
		ret = wssr_lib_grab_one(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev,
					wssr_sh_ctx.ump_group, ch, bank, WSSR_FUNC_ALL_PERF_DUMP,
					argv[2]);
		if (ret < 0) {
			shell_error(sh, "All Performance capture failed (%d)", ret);
			return ret;
		}

		shell_print(sh, "Saved %s/%s.prf", WSSR_LIB_MOUNT_POINT, argv[2]);
		return 0;
	}

	ret = wssr_sysex_request_all_perf(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank);
	if (ret < 0) {
		shell_error(sh, "All Performance request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: All Performance Bank Request (Ch %u, Bank %u)",
		    (unsigned int)(ch + 1U), bank);
	return 0;
}

static int cmd_wssr_allpatch(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	if (argc >= 3U) {
		if (!wssr_lib_ready(sh)) {
			return -ENODEV;
		}

		shell_print(sh, "Grabbing Patches (Ch %u, Bank %u) into %s/%s.pat...",
			    (unsigned int)(ch + 1U), bank, WSSR_LIB_MOUNT_POINT, argv[2]);
		ret = wssr_lib_grab_one(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev,
					wssr_sh_ctx.ump_group, ch, bank, WSSR_FUNC_ALL_PATCH_DUMP,
					argv[2]);
		if (ret < 0) {
			shell_error(sh, "All Patch capture failed (%d)", ret);
			return ret;
		}

		shell_print(sh, "Saved %s/%s.pat", WSSR_LIB_MOUNT_POINT, argv[2]);
		return 0;
	}

	ret = wssr_sysex_request_all_patch(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank);
	if (ret < 0) {
		shell_error(sh, "All Patch request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: All Patch Bank Request (Ch %u, Bank %u)", (unsigned int)(ch + 1U),
		    bank);
	return 0;
}

static int cmd_wssr_waveseq(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	if (argc >= 3U) {
		if (!wssr_lib_ready(sh)) {
			return -ENODEV;
		}

		shell_print(sh, "Grabbing Wave Sequences (Ch %u, Bank %u) into %s/%s.wsq...",
			    (unsigned int)(ch + 1U), bank, WSSR_LIB_MOUNT_POINT, argv[2]);
		ret = wssr_lib_grab_one(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev,
					wssr_sh_ctx.ump_group, ch, bank, WSSR_FUNC_WAVE_SEQ_DUMP,
					argv[2]);
		if (ret < 0) {
			shell_error(sh, "Wave Sequence capture failed (%d)", ret);
			return ret;
		}

		shell_print(sh, "Saved %s/%s.wsq", WSSR_LIB_MOUNT_POINT, argv[2]);
		return 0;
	}

	ret = wssr_sysex_request_wave_seq(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank);
	if (ret < 0) {
		shell_error(sh, "Wave Sequence request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: Wave Sequence Bank Request (Ch %u, Bank %u)", (unsigned int)(ch + 1U),
		    bank);
	return 0;
}

static int cmd_wssr_alldata(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	if (argc >= 3U) {
		if (!wssr_lib_ready(sh)) {
			return -ENODEV;
		}

		shell_print(sh, "Grabbing Bank %u (Ch %u) into %s/%s.{prf,pat,wsq}...", bank,
			    (unsigned int)(ch + 1U), WSSR_LIB_MOUNT_POINT, argv[2]);
		ret = wssr_lib_grab_bank(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev,
					 wssr_sh_ctx.ump_group, ch, bank, argv[2]);
		if (ret < 0) {
			shell_error(sh, "All Data capture failed (%d)", ret);
			return ret;
		}

		shell_print(sh, "Bank %u saved as %s.{prf,pat,wsq}", bank, argv[2]);
		return 0;
	}

	ret = wssr_sysex_request_all_data(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch, bank);
	if (ret < 0) {
		shell_error(sh, "All Data request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: All Data Dump Request (Ch %u, Bank %u)", (unsigned int)(ch + 1U), bank);
	return 0;
}

static int cmd_wssr_multi(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t ch;
	int ret;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	ch = wssr_current_channel();
	ret = wssr_sysex_request_multi(wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch);
	if (ret < 0) {
		shell_error(sh, "Multi Setup request failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "TX: Multi Mode Setup Request (Ch %u)", (unsigned int)(ch + 1U));
	return 0;
}

static int cmd_wssr_stats(const struct shell *sh, size_t argc, char **argv)
{
	struct midi_stats stats;
	uint32_t msgs = 0U;
	int ret;

	if (!wssr_shell_ready(sh)) {
		return -ENODEV;
	}

	if (argc >= 2U && strcmp(argv[1], "reset") == 0) {
		ret = midi_reset_stats(wssr_sh_ctx.midi_dev);
		if (ret < 0) {
			shell_error(sh, "Failed to reset stats (%d)", ret);
			return ret;
		}
		shell_print(sh, "MIDI overrun statistics reset");
		return 0;
	}

	ret = midi_get_stats(wssr_sh_ctx.midi_dev, &stats);
	if (ret < 0) {
		shell_error(sh, "Failed to read stats (%d)", ret);
		return ret;
	}

	if (wssr_sh_ctx.sysex != NULL) {
		msgs = wssr_sh_ctx.sysex->msg_count;
	}

	shell_print(sh, "SysEx messages: %u | rx_overruns=%u tx_overruns=%u tx_rt_overruns=%u",
		    msgs, stats.rx_overruns, stats.tx_overruns, stats.tx_rt_overruns);
	return 0;
}

static int cmd_wssr_lib_status(const struct shell *sh, size_t argc, char **argv)
{
	bool mounted = false;
	bool armed = false;
	char name[WSSR_LIB_NAME_MAX + 1U];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	name[0] = '\0';
	wssr_lib_get_status(wssr_sh_ctx.lib, &mounted, &armed, name, sizeof(name));

	if (!mounted) {
		shell_print(sh, "Librarian: LittleFS not mounted");
		return 0;
	}

	if (armed) {
		shell_print(sh, "Librarian: mounted at %s | ARMED (base name '%s')",
			    WSSR_LIB_MOUNT_POINT, name);
	} else {
		shell_print(sh, "Librarian: mounted at %s | idle", WSSR_LIB_MOUNT_POINT);
	}

	return 0;
}

static int cmd_wssr_lib_ls(const struct shell *sh, size_t argc, char **argv)
{
	int ret;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_lib_list(wssr_sh_ctx.lib);
	if (ret < 0) {
		shell_error(sh, "Failed to list %s (%d)", WSSR_LIB_MOUNT_POINT, ret);
	}
	return ret;
}

static int cmd_wssr_lib_arm(const struct shell *sh, size_t argc, char **argv)
{
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_lib_arm(wssr_sh_ctx.lib, argv[1]);
	if (ret < 0) {
		shell_error(sh, "Failed to arm capture for '%s' (%d)", argv[1], ret);
		return ret;
	}

	shell_print(sh, "Librarian armed: incoming 0x4D/0x4C/0x54 dumps will save as %s/%s.{prf,pat,wsq}",
		    WSSR_LIB_MOUNT_POINT, argv[1]);
	return 0;
}

static int cmd_wssr_lib_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	wssr_lib_disarm(wssr_sh_ctx.lib);
	shell_print(sh, "Librarian disarmed");
	return 0;
}

static int cmd_wssr_lib_grab(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_shell_ready(sh) || !wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[1], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	shell_print(sh, "Grabbing Bank %u (Ch %u) into %s/%s.{prf,pat,wsq}...", bank,
		    (unsigned int)(ch + 1U), WSSR_LIB_MOUNT_POINT, argv[2]);

	ret = wssr_lib_grab_bank(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch,
				 bank, argv[2]);
	if (ret < 0) {
		shell_error(sh, "Bank grab failed (%d)", ret);
		return ret;
	}

	shell_print(sh, "Bank %u saved as %s.{prf,pat,wsq}", bank, argv[2]);
	return 0;
}

static int cmd_wssr_lib_show(const struct shell *sh, size_t argc, char **argv)
{
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_lib_show(wssr_sh_ctx.lib, argv[1]);
	if (ret < 0) {
		shell_error(sh, "Failed to show '%s' (%d)", argv[1], ret);
	}
	return ret;
}

static int cmd_wssr_lib_send(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t bank;
	uint8_t ch;
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_shell_ready(sh) || !wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_parse_u8(sh, argv[2], 0UL, WSSR_SHELL_BANK_MAX, "bank", &bank);
	if (ret < 0) {
		return ret;
	}

	ch = wssr_current_channel();
	shell_print(sh, "TX: Sending '%s' to Bank %u on MIDI Ch %u...", argv[1], bank,
		    (unsigned int)(ch + 1U));

	ret = wssr_lib_send(wssr_sh_ctx.lib, wssr_sh_ctx.midi_dev, wssr_sh_ctx.ump_group, ch,
			    argv[1], bank);
	if (ret < 0) {
		shell_error(sh, "Failed to send '%s' (%d)", argv[1], ret);
		return ret;
	}

	shell_print(sh, "TX: Completed sending '%s' to Bank %u", argv[1], bank);
	return 0;
}

static int cmd_wssr_lib_rm(const struct shell *sh, size_t argc, char **argv)
{
	int ret;

	ARG_UNUSED(argc);

	if (!wssr_lib_ready(sh)) {
		return -ENODEV;
	}

	ret = wssr_lib_delete(wssr_sh_ctx.lib, argv[1]);
	if (ret < 0) {
		shell_error(sh, "Failed to remove '%s' (%d)", argv[1], ret);
		return ret;
	}

	shell_print(sh, "Removed '%s'", argv[1]);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	sub_wssr_lib,
	SHELL_CMD_ARG(status, NULL, "Show LittleFS mount and capture status", cmd_wssr_lib_status,
		      1, 0),
	SHELL_CMD_ARG(ls, NULL, "List stored bank files and free space", cmd_wssr_lib_ls, 1, 0),
	SHELL_CMD_ARG(arm, NULL, "Arm capture for incoming bank dumps <name>", cmd_wssr_lib_arm, 2,
		      0),
	SHELL_CMD_ARG(stop, NULL, "Disarm bank dump capture", cmd_wssr_lib_stop, 1, 0),
	SHELL_CMD_ARG(grab, NULL, "Request and save full bank <bank> <name>", cmd_wssr_lib_grab, 3,
		      0),
	SHELL_CMD_ARG(show, NULL, "Inspect stored .prf/.pat/.wsq file <file>", cmd_wssr_lib_show,
		      2, 0),
	SHELL_CMD_ARG(send, NULL, "Transmit stored file to synth <file> <bank>", cmd_wssr_lib_send,
		      3, 0),
	SHELL_CMD_ARG(rm, NULL, "Delete stored bank file <file>", cmd_wssr_lib_rm, 2, 0),
	SHELL_SUBCMD_SET_END);

SHELL_STATIC_SUBCMD_SET_CREATE(
	sub_wssr,
	SHELL_CMD_ARG(ch, NULL, "Get or set MIDI channel [1..16]", cmd_wssr_ch, 1, 1),
	SHELL_CMD_ARG(perf, NULL, "Request Single Performance <bank> <0..49>", cmd_wssr_perf, 3, 0),
	SHELL_CMD_ARG(patch, NULL, "Request Single Patch <bank> <0..34>", cmd_wssr_patch, 3, 0),
	SHELL_CMD_ARG(allperf, NULL, "Request All Performances <bank> [name]", cmd_wssr_allperf, 2,
		      1),
	SHELL_CMD_ARG(allpatch, NULL, "Request All Patches <bank> [name]", cmd_wssr_allpatch, 2, 1),
	SHELL_CMD_ARG(waveseq, NULL, "Request Wave Sequence bank <bank> [name]", cmd_wssr_waveseq,
		      2, 1),
	SHELL_CMD_ARG(alldata, NULL, "Request All Data dump <bank> [name]", cmd_wssr_alldata, 2, 1),
	SHELL_CMD_ARG(multi, NULL, "Request Multi Mode Setup dump", cmd_wssr_multi, 1, 0),
	SHELL_CMD_ARG(stats, NULL, "Show or reset MIDI stats [reset]", cmd_wssr_stats, 1, 1),
	SHELL_CMD(lib, &sub_wssr_lib, "Internal-flash LittleFS bank librarian", NULL),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(wssr, &sub_wssr, "Korg Wavestation SR SysEx commands", NULL);

void wssr_shell_init(const struct device *midi_dev, const struct wssr_sysex_ctx *sysex,
		     struct wssr_lib_ctx *lib, atomic_t *req_channel, uint8_t ump_group)
{
	wssr_sh_ctx.midi_dev = midi_dev;
	wssr_sh_ctx.sysex = sysex;
	wssr_sh_ctx.lib = lib;
	wssr_sh_ctx.req_channel = req_channel;
	wssr_sh_ctx.ump_group = ump_group;
}
