/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_lib.h
 * @brief RAM-staged LittleFS internal-flash bank librarian for Korg Wavestation SR.
 *
 * Incoming Performance (0x4D), Patch (0x4C), and Wave Sequence (0x54) bank dumps
 * are accumulated in a static RAM staging buffer during MIDI reception so that
 * internal flash erase and programme operations never stall LPUART1 RX interrupts.
 * Once End-of-Exclusive (0xF7) arrives with a valid Korg 7-bit checksum and zero
 * MIDI RX overruns, the decoded bank is committed to LittleFS on ``/lfs``.
 *
 * Stored files are named ``<name>.prf`` (50 Performances, 9,050 bytes),
 * ``<name>.pat`` (35 Patches, 14,910 bytes), and ``<name>.wsq`` (Wave Sequence
 * bank, 8,784 bytes).
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#ifndef WSSR_LIB_H_
#define WSSR_LIB_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>

#include "wssr_types.h"

/** @brief Mount point for the internal-flash LittleFS librarian volume. */
#define WSSR_LIB_MOUNT_POINT       "/lfs"
/** @brief Maximum base name length (excluding extension and NUL terminator). */
#define WSSR_LIB_NAME_MAX          16U
/** @brief Maximum full path length for a stored bank file. */
#define WSSR_LIB_PATH_MAX          48U
/** @brief Decoded byte length of an All Performance bank dump (0x4D). */
#define WSSR_LIB_PERF_BANK_SIZE    (WSSR_BANK_PERFS * WSSR_PERFORMANCE_SIZE)
/** @brief Decoded byte length of an All Patch bank dump (0x4C). */
#define WSSR_LIB_PATCH_BANK_SIZE   (WSSR_BANK_PATCHES * WSSR_PATCH_SIZE)
/** @brief Decoded byte length of a Wave Sequence bank dump (0x54). */
#define WSSR_LIB_WAVESEQ_BANK_SIZE (WSSR_WAVESEQ_NAMES_OFFSET +                                   \
				    (WSSR_WAVESEQ_COUNT * WSSR_WAVESEQ_NAME_SIZE))
/** @brief Size of the static RAM staging buffer (largest supported bank dump). */
#define WSSR_LIB_STAGE_SIZE        WSSR_LIB_PATCH_BANK_SIZE

/**
 * @brief Encapsulated state for the RAM-staged LittleFS bank librarian.
 */
struct wssr_lib_ctx {
	/** @brief Mutex protecting mount state, arming state, and filesystem I/O. */
	struct k_mutex lock;
	/** @brief Semaphore signalled when a captured bank dump finishes saving. */
	struct k_sem done_sem;
	/** @brief True when the LittleFS volume is mounted on /lfs. */
	bool mounted;
	/** @brief True when the librarian is armed to capture incoming bank dumps. */
	bool armed;
	/** @brief Base filename used when armed (e.g. "ram1"). */
	char base_name[WSSR_LIB_NAME_MAX + 1U];

	/** @brief True while actively staging a supported incoming bank dump. */
	bool capturing;
	/** @brief Snapshot of base_name taken when the current dump started. */
	char active_name[WSSR_LIB_NAME_MAX + 1U];
	/** @brief Korg function code of the dump currently being staged. */
	uint8_t stage_func;
	/** @brief Source bank byte of the dump currently being staged. */
	uint8_t stage_bank;
	/** @brief Expected decoded byte length for the dump currently being staged. */
	uint32_t stage_expected;
	/** @brief Number of decoded bytes currently staged in stage_buf. */
	uint32_t stage_len;
	/** @brief True if incoming bytes exceeded WSSR_LIB_STAGE_SIZE. */
	bool stage_overflow;

	/** @brief Function code of the most recently completed capture attempt. */
	uint8_t last_func;
	/** @brief Return status of the most recently completed capture save (0 = OK). */
	int last_err;

	/** @brief Shared directory entry buffer to avoid placing 264 B on shell stack. */
	struct fs_dirent dirent;
	/** @brief Shared item buffer for wssr_lib_show() to keep shell stack usage low. */
	uint8_t show_buf[WSSR_PATCH_SIZE];
	/** @brief Static RAM staging buffer holding one decoded bank during MIDI RX. */
	uint8_t stage_buf[WSSR_LIB_STAGE_SIZE];
};

/**
 * @brief Initialise the librarian context and mount LittleFS on ``/lfs``.
 *
 * Automatically formats the internal flash storage partition on first boot if
 * no valid LittleFS superblock is present.
 *
 * @param ctx Librarian context to initialise.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_init(struct wssr_lib_ctx *ctx);

/**
 * @brief Arm the librarian to capture incoming bank dumps under ``base_name``.
 *
 * Subsequent valid All Performance (0x4D), All Patch (0x4C), and Wave Sequence
 * (0x54) dumps are saved to ``/lfs/<base_name>.prf``, ``.pat``, and ``.wsq``.
 *
 * @param ctx       Librarian context.
 * @param base_name Alphanumeric base filename (1 to 16 characters, no slashes).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_arm(struct wssr_lib_ctx *ctx, const char *base_name);

/**
 * @brief Disarm bank dump capture.
 *
 * @param ctx Librarian context.
 */
void wssr_lib_disarm(struct wssr_lib_ctx *ctx);

/**
 * @brief Read current librarian mount and arming status.
 *
 * @param ctx      Librarian context.
 * @param mounted  Optional output for mount status.
 * @param armed    Optional output for arming status.
 * @param name_out Optional buffer receiving the armed base name.
 * @param name_len Size of ``name_out`` in bytes.
 */
void wssr_lib_get_status(struct wssr_lib_ctx *ctx, bool *mounted, bool *armed, char *name_out,
			 size_t name_len);

/**
 * @brief Notify the librarian that a nibblized bank dump payload is starting.
 *
 * Called from the SysEx parser immediately after the function and bank bytes
 * have been received. Performs no flash I/O.
 *
 * @param ctx  Librarian context (may be NULL).
 * @param func Korg function code (0x4D, 0x4C, or 0x54 are captured).
 * @param bank Source bank byte from the SysEx header.
 */
void wssr_lib_on_dump_start(struct wssr_lib_ctx *ctx, uint8_t func, uint8_t bank);

/**
 * @brief Append one decoded 8-bit payload byte to the RAM staging buffer.
 *
 * Called from the SysEx parser during MIDI RX. Performs no locking and no
 * flash I/O.
 *
 * @param ctx   Librarian context (may be NULL).
 * @param value Decoded 8-bit payload byte.
 */
void wssr_lib_on_decoded_byte(struct wssr_lib_ctx *ctx, uint8_t value);

/**
 * @brief Finalise a staged bank dump after End-of-Exclusive (0xF7).
 *
 * If the librarian was capturing this dump and ``cs_ok`` is true with zero
 * ``rx_overruns`` and an exact expected byte count, writes the RAM buffer to
 * LittleFS.
 *
 * @param ctx         Librarian context (may be NULL).
 * @param cs_ok       True if the Korg 7-bit checksum matched.
 * @param rx_overruns MIDI UART RX queue overrun counter.
 */
void wssr_lib_on_dump_complete(struct wssr_lib_ctx *ctx, bool cs_ok, uint32_t rx_overruns);

/**
 * @brief List stored bank files and free space on ``/lfs``.
 *
 * @param ctx Librarian context.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_list(struct wssr_lib_ctx *ctx);

/**
 * @brief Delete a stored bank file from ``/lfs``.
 *
 * @param ctx      Librarian context.
 * @param filename Bare filename (e.g. ``ram1.prf``) or full ``/lfs/...`` path.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_delete(struct wssr_lib_ctx *ctx, const char *filename);

/**
 * @brief Inspect and print the contents of a stored ``.prf``, ``.pat``, or ``.wsq`` file.
 *
 * Streams structures directly from LittleFS using a small buffer.
 *
 * @param ctx      Librarian context.
 * @param filename Bare filename (e.g. ``ram1.prf``) or full ``/lfs/...`` path.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_show(struct wssr_lib_ctx *ctx, const char *filename);

/**
 * @brief Transmit a stored ``.prf``, ``.pat``, or ``.wsq`` file back to the Wavestation SR.
 *
 * Reads the decoded bytes from LittleFS, encodes Korg LS/MS nibbles and 7-bit
 * checksum, and sends UMP SysEx7 packets via ``midi_send()``.
 *
 * @param ctx         Librarian context.
 * @param midi_dev    MIDI device instance.
 * @param group       UMP group (0 to 15).
 * @param channel     0-based MIDI channel (0 to 15).
 * @param filename    Bare filename (e.g. ``ram1.prf``) or full ``/lfs/...`` path.
 * @param target_bank Destination bank on the synth (0 = RAM1, 1 = RAM2, 2 = CARD).
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_send(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		  uint8_t channel, const char *filename, uint8_t target_bank);

/**
 * @brief Request and store one bank dump component (Performances, Patches, or Wave Sequences).
 *
 * Arms ``base_name``, sends the bank dump request for ``func`` (0x4D, 0x4C, or
 * 0x54), waits for the dump to be verified and committed to LittleFS, and
 * disarms before returning. Must be called from a thread other than the
 * ``midi_process()`` loop thread (for example, the Zephyr shell thread).
 *
 * @param ctx       Librarian context.
 * @param midi_dev  MIDI device instance.
 * @param group     UMP group (0 to 15).
 * @param channel   0-based MIDI channel (0 to 15).
 * @param bank      Source bank index on the synth (0 = RAM1, 1 = RAM2, ...).
 * @param func      Expected Korg dump function code (0x4D, 0x4C, or 0x54).
 * @param base_name Alphanumeric base filename for ``.prf``, ``.pat``, or ``.wsq``.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_grab_one(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		      uint8_t channel, uint8_t bank, uint8_t func, const char *base_name);

/**
 * @brief Sequentially request and store Performances, Patches, and Wave Sequences
 *        for one Wavestation SR bank.
 *
 * Arms ``base_name``, requests 0x4D, 0x4C, and 0x54 one at a time waiting for
 * each dump to be verified and committed to LittleFS before requesting the next,
 * then disarms. Must be called from a thread other than the ``midi_process()``
 * loop thread (for example, the Zephyr shell thread).
 *
 * @param ctx       Librarian context.
 * @param midi_dev  MIDI device instance.
 * @param group     UMP group (0 to 15).
 * @param channel   0-based MIDI channel (0 to 15).
 * @param bank      Source bank index on the synth (0 = RAM1, 1 = RAM2, ...).
 * @param base_name Alphanumeric base filename for ``.prf``, ``.pat``, ``.wsq``.
 * @return 0 on success, or negative errno on failure.
 */
int wssr_lib_grab_bank(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		       uint8_t channel, uint8_t bank, const char *base_name);

#endif /* WSSR_LIB_H_ */
