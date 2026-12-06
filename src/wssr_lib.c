/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_lib.c
 * @brief RAM-staged LittleFS internal-flash bank librarian implementation.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/audio/midi_msg.h>
#include <zephyr/drivers/midi.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/printk.h>

#include "wssr_lib.h"
#include "wssr_print.h"
#include "wssr_sysex.h"
#include "wssr_types.h"

/** @brief Maximum payload bytes carried in a single UMP SysEx7 packet. */
#define WSSR_LIB_SYSEX7_CHUNK_MAX 6U
/** @brief File read chunk size in bytes when streaming dumps to MIDI TX. */
#define WSSR_LIB_TX_READ_CHUNK    64U
/** @brief Backoff sleep in milliseconds when the MIDI TX buffer is full. */
#define WSSR_LIB_TX_BACKOFF_MS    2U
/** @brief Maximum retry iterations per UMP packet (~1 second timeout). */
#define WSSR_LIB_TX_RETRY_MAX     500U
/** @brief Receive timeout in seconds for each dump during wssr_lib_grab_bank(). */
#define WSSR_LIB_GRAB_TIMEOUT_S   25U

/** @brief LittleFS static configuration and mount descriptor for storage_partition. */
FS_LITTLEFS_DECLARE_DEFAULT_CONFIG(wssr_lfs_storage);

static struct fs_mount_t wssr_lfs_mnt = {
	.type = FS_LITTLEFS,
	.fs_data = &wssr_lfs_storage,
	.storage_dev = (void *)PARTITION_ID(storage_partition),
	.mnt_point = WSSR_LIB_MOUNT_POINT,
};

/**
 * @brief Streaming UMP SysEx7 packet packer with lazy flush for clean END framing.
 */
struct wssr_tx_packer {
	const struct device *midi_dev;
	uint8_t group;
	uint8_t buf[WSSR_LIB_SYSEX7_CHUNK_MAX];
	uint8_t len;
	bool started;
};

/**
 * @brief Return the file extension and expected decoded length for a bank dump function.
 */
static bool wssr_lib_func_info(uint8_t func, const char **ext_out, uint32_t *size_out)
{
	if (func == WSSR_FUNC_ALL_PERF_DUMP) {
		*ext_out = "prf";
		*size_out = WSSR_LIB_PERF_BANK_SIZE;
		return true;
	}

	if (func == WSSR_FUNC_ALL_PATCH_DUMP) {
		*ext_out = "pat";
		*size_out = WSSR_LIB_PATCH_BANK_SIZE;
		return true;
	}

	if (func == WSSR_FUNC_WAVE_SEQ_DUMP) {
		*ext_out = "wsq";
		*size_out = WSSR_LIB_WAVESEQ_BANK_SIZE;
		return true;
	}

	return false;
}

/**
 * @brief Infer the Korg function code and expected byte size from a filename extension.
 */
static bool wssr_lib_ext_info(const char *filename, uint8_t *func_out, uint32_t *size_out)
{
	const char *dot = strrchr(filename, '.');

	if (dot == NULL) {
		return false;
	}

	if (strcmp(dot, ".prf") == 0) {
		*func_out = WSSR_FUNC_ALL_PERF_DUMP;
		*size_out = WSSR_LIB_PERF_BANK_SIZE;
		return true;
	}

	if (strcmp(dot, ".pat") == 0) {
		*func_out = WSSR_FUNC_ALL_PATCH_DUMP;
		*size_out = WSSR_LIB_PATCH_BANK_SIZE;
		return true;
	}

	if (strcmp(dot, ".wsq") == 0) {
		*func_out = WSSR_FUNC_WAVE_SEQ_DUMP;
		*size_out = WSSR_LIB_WAVESEQ_BANK_SIZE;
		return true;
	}

	return false;
}

/**
 * @brief Validate a base filename (1..16 safe characters, no path separators).
 */
static bool wssr_lib_valid_base_name(const char *name)
{
	size_t len;

	if (name == NULL) {
		return false;
	}

	len = strlen(name);
	if (len == 0U || len > WSSR_LIB_NAME_MAX) {
		return false;
	}

	for (size_t i = 0U; i < len; i++) {
		unsigned char c = (unsigned char)name[i];

		if (isalnum(c) == 0 && c != '_' && c != '-') {
			return false;
		}
	}

	return true;
}

/**
 * @brief Build a normalised ``/lfs/<filename>`` path from a bare name or full path.
 */
static int wssr_lib_resolve_path(const char *filename, char *path_out, size_t path_size)
{
	int written;

	if (filename == NULL || filename[0] == '\0') {
		return -EINVAL;
	}

	if (strncmp(filename, WSSR_LIB_MOUNT_POINT "/", sizeof(WSSR_LIB_MOUNT_POINT)) == 0) {
		written = snprintf(path_out, path_size, "%s", filename);
	} else {
		if (strchr(filename, '/') != NULL) {
			return -EINVAL;
		}
		written = snprintf(path_out, path_size, "%s/%s", WSSR_LIB_MOUNT_POINT, filename);
	}

	if (written < 0 || (size_t)written >= path_size) {
		return -ENAMETOOLONG;
	}

	return 0;
}

/**
 * @brief Send one UMP packet with backoff retries if the UART TX ring buffer is full.
 */
static int wssr_tx_send_ump(const struct device *midi_dev, struct midi_ump ump)
{
	int ret = -EIO;

	for (uint32_t attempt = 0U; attempt < WSSR_LIB_TX_RETRY_MAX; attempt++) {
		ret = midi_send(midi_dev, ump);
		if (ret == 0) {
			return 0;
		}
		if (ret != -ENOBUFS && ret != -EAGAIN) {
			return ret;
		}
		k_msleep(WSSR_LIB_TX_BACKOFF_MS);
	}

	return ret;
}

/**
 * @brief Push one 7-bit SysEx payload byte into the streaming UMP SysEx7 packer.
 */
static int wssr_tx_packer_push(struct wssr_tx_packer *p, uint8_t byte)
{
	if (p->len == WSSR_LIB_SYSEX7_CHUNK_MAX) {
		uint8_t status;
		struct midi_ump ump;
		int ret;

		if (!p->started) {
			status = MIDI_MSG_SYSEX7_START;
			p->started = true;
		} else {
			status = MIDI_MSG_SYSEX7_CONTINUE;
		}

		ump = midi_msg_sysex7_pack(p->group, status, p->len, p->buf);
		ret = wssr_tx_send_ump(p->midi_dev, ump);
		if (ret < 0) {
			return ret;
		}
		p->len = 0U;
	}

	p->buf[p->len] = byte & MIDI_MSG_DATA_MASK;
	p->len++;
	return 0;
}

/**
 * @brief Flush the final buffered bytes as a SysEx7 END (or COMPLETE) packet.
 */
static int wssr_tx_packer_finish(struct wssr_tx_packer *p)
{
	uint8_t status;
	struct midi_ump ump;

	if (!p->started) {
		status = MIDI_MSG_SYSEX7_COMPLETE;
	} else {
		status = MIDI_MSG_SYSEX7_END;
	}

	ump = midi_msg_sysex7_pack(p->group, status, p->len, p->buf);
	p->len = 0U;
	return wssr_tx_send_ump(p->midi_dev, ump);
}

/**
 * @brief Write the staged RAM buffer to a file on LittleFS (caller holds ctx->lock).
 */
static int wssr_lib_write_file_locked(const char *path, const uint8_t *data, uint32_t len)
{
	struct fs_file_t file;
	ssize_t written;
	int ret;
	int close_ret;

	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC);
	if (ret < 0) {
		return ret;
	}

	written = fs_write(&file, data, len);
	close_ret = fs_close(&file);

	if (written < 0) {
		return (int)written;
	}
	if ((uint32_t)written != len) {
		return -ENOSPC;
	}
	if (close_ret < 0) {
		return close_ret;
	}

	return 0;
}

int wssr_lib_init(struct wssr_lib_ctx *ctx)
{
	struct fs_statvfs stat;
	int ret;

	if (ctx == NULL) {
		return -EINVAL;
	}

	memset(ctx, 0, sizeof(*ctx));
	k_mutex_init(&ctx->lock);
	k_sem_init(&ctx->done_sem, 0, 1);

	ret = fs_mount(&wssr_lfs_mnt);
	if (ret < 0) {
		printk("Librarian: LittleFS mount on %s failed (%d)\n", WSSR_LIB_MOUNT_POINT, ret);
		return ret;
	}

	ctx->mounted = true;
	ret = fs_statvfs(WSSR_LIB_MOUNT_POINT, &stat);
	if (ret == 0) {
		uint32_t total_kb = (uint32_t)((stat.f_blocks * stat.f_frsize) / 1024U);
		uint32_t free_kb = (uint32_t)((stat.f_bfree * stat.f_frsize) / 1024U);

		printk("Librarian: LittleFS mounted at %s (%u KB free / %u KB total)\n",
		       WSSR_LIB_MOUNT_POINT, free_kb, total_kb);
	} else {
		printk("Librarian: LittleFS mounted at %s\n", WSSR_LIB_MOUNT_POINT);
	}

	return 0;
}

int wssr_lib_arm(struct wssr_lib_ctx *ctx, const char *base_name)
{
	if (ctx == NULL || !wssr_lib_valid_base_name(base_name)) {
		return -EINVAL;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (!ctx->mounted) {
		k_mutex_unlock(&ctx->lock);
		return -ENODEV;
	}

	(void)snprintf(ctx->base_name, sizeof(ctx->base_name), "%s", base_name);
	ctx->armed = true;
	k_mutex_unlock(&ctx->lock);

	return 0;
}

void wssr_lib_disarm(struct wssr_lib_ctx *ctx)
{
	if (ctx == NULL) {
		return;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	ctx->armed = false;
	ctx->base_name[0] = '\0';
	k_mutex_unlock(&ctx->lock);
}

void wssr_lib_get_status(struct wssr_lib_ctx *ctx, bool *mounted, bool *armed, char *name_out,
			 size_t name_len)
{
	if (ctx == NULL) {
		return;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (mounted != NULL) {
		*mounted = ctx->mounted;
	}
	if (armed != NULL) {
		*armed = ctx->armed;
	}
	if (name_out != NULL && name_len > 0U) {
		(void)snprintf(name_out, name_len, "%s", ctx->base_name);
	}
	k_mutex_unlock(&ctx->lock);
}

void wssr_lib_on_dump_start(struct wssr_lib_ctx *ctx, uint8_t func, uint8_t bank)
{
	const char *ext;
	uint32_t expected;

	if (ctx == NULL) {
		return;
	}

	ctx->capturing = false;
	ctx->stage_len = 0U;
	ctx->stage_overflow = false;

	if (!wssr_lib_func_info(func, &ext, &expected)) {
		return;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (ctx->mounted && ctx->armed && ctx->base_name[0] != '\0') {
		(void)snprintf(ctx->active_name, sizeof(ctx->active_name), "%s", ctx->base_name);
		ctx->stage_func = func;
		ctx->stage_bank = bank;
		ctx->stage_expected = expected;
		ctx->capturing = true;
	}
	k_mutex_unlock(&ctx->lock);
}

void wssr_lib_on_decoded_byte(struct wssr_lib_ctx *ctx, uint8_t value)
{
	if (ctx == NULL || !ctx->capturing) {
		return;
	}

	if (ctx->stage_len < WSSR_LIB_STAGE_SIZE) {
		ctx->stage_buf[ctx->stage_len] = value;
		ctx->stage_len++;
	} else {
		ctx->stage_overflow = true;
	}
}

void wssr_lib_on_dump_complete(struct wssr_lib_ctx *ctx, bool cs_ok, uint32_t rx_overruns)
{
	const char *ext;
	uint32_t expected;
	char path[WSSR_LIB_PATH_MAX];
	int ret = 0;

	if (ctx == NULL || !ctx->capturing) {
		return;
	}

	ctx->capturing = false;

	if (!wssr_lib_func_info(ctx->stage_func, &ext, &expected)) {
		ret = -EINVAL;
	} else if (!cs_ok) {
		printk("Librarian: Discarded dump (invalid checksum)\n");
		ret = -EBADMSG;
	} else if (rx_overruns != 0U) {
		printk("Librarian: Discarded dump (%u MIDI RX overruns)\n", rx_overruns);
		ret = -EOVERFLOW;
	} else if (ctx->stage_overflow || ctx->stage_len != expected) {
		printk("Librarian: Discarded dump (got %u bytes, expected %u)\n", ctx->stage_len,
		       expected);
		ret = -EMSGSIZE;
	} else {
		int path_len = snprintf(path, sizeof(path), "%s/%s.%s", WSSR_LIB_MOUNT_POINT,
					ctx->active_name, ext);

		if (path_len < 0 || (size_t)path_len >= sizeof(path)) {
			ret = -ENAMETOOLONG;
		} else {
			k_mutex_lock(&ctx->lock, K_FOREVER);
			ret = wssr_lib_write_file_locked(path, ctx->stage_buf, ctx->stage_len);
			k_mutex_unlock(&ctx->lock);

			if (ret == 0) {
				printk("Librarian: Saved %s (%u bytes, source bank %u)\n", path,
				       ctx->stage_len, ctx->stage_bank);
			} else {
				printk("Librarian: Failed to save %s (%d)\n", path, ret);
			}
		}
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	ctx->last_func = ctx->stage_func;
	ctx->last_err = ret;
	k_mutex_unlock(&ctx->lock);

	k_sem_give(&ctx->done_sem);
}

int wssr_lib_list(struct wssr_lib_ctx *ctx)
{
	struct fs_dir_t dir;
	struct fs_statvfs stat;
	uint32_t file_count = 0U;
	int ret;

	if (ctx == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (!ctx->mounted) {
		k_mutex_unlock(&ctx->lock);
		return -ENODEV;
	}

	fs_dir_t_init(&dir);
	ret = fs_opendir(&dir, WSSR_LIB_MOUNT_POINT);
	if (ret < 0) {
		k_mutex_unlock(&ctx->lock);
		return ret;
	}

	printk("Stored bank files in %s:\n", WSSR_LIB_MOUNT_POINT);
	while (true) {
		ret = fs_readdir(&dir, &ctx->dirent);
		if (ret < 0 || ctx->dirent.name[0] == '\0') {
			break;
		}

		if (ctx->dirent.type == FS_DIR_ENTRY_FILE) {
			printk("  %-20s %6zu bytes\n", ctx->dirent.name, ctx->dirent.size);
			file_count++;
		}
	}

	(void)fs_closedir(&dir);

	if (file_count == 0U) {
		printk("  (empty)\n");
	}

	if (fs_statvfs(WSSR_LIB_MOUNT_POINT, &stat) == 0) {
		uint32_t total_kb = (uint32_t)((stat.f_blocks * stat.f_frsize) / 1024U);
		uint32_t free_kb = (uint32_t)((stat.f_bfree * stat.f_frsize) / 1024U);

		printk("Space: %u KB free / %u KB total (%u files)\n", free_kb, total_kb,
		       file_count);
	}

	k_mutex_unlock(&ctx->lock);
	return ret;
}

int wssr_lib_delete(struct wssr_lib_ctx *ctx, const char *filename)
{
	char path[WSSR_LIB_PATH_MAX];
	int ret;

	if (ctx == NULL) {
		return -EINVAL;
	}

	ret = wssr_lib_resolve_path(filename, path, sizeof(path));
	if (ret < 0) {
		return ret;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (!ctx->mounted) {
		k_mutex_unlock(&ctx->lock);
		return -ENODEV;
	}

	ret = fs_unlink(path);
	k_mutex_unlock(&ctx->lock);
	return ret;
}

int wssr_lib_show(struct wssr_lib_ctx *ctx, const char *filename)
{
	char path[WSSR_LIB_PATH_MAX];
	struct fs_file_t file;
	uint8_t func;
	uint32_t expected_size;
	int ret;

	if (ctx == NULL) {
		return -EINVAL;
	}

	ret = wssr_lib_resolve_path(filename, path, sizeof(path));
	if (ret < 0) {
		return ret;
	}

	if (!wssr_lib_ext_info(path, &func, &expected_size)) {
		return -EINVAL;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (!ctx->mounted) {
		k_mutex_unlock(&ctx->lock);
		return -ENODEV;
	}

	ret = fs_stat(path, &ctx->dirent);
	if (ret < 0) {
		k_mutex_unlock(&ctx->lock);
		return ret;
	}

	if (ctx->dirent.size != expected_size) {
		k_mutex_unlock(&ctx->lock);
		return -EMSGSIZE;
	}

	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_READ);
	if (ret < 0) {
		k_mutex_unlock(&ctx->lock);
		return ret;
	}

	printk("=== Stored File: %s (%u bytes) ===\n", path, expected_size);

	if (func == WSSR_FUNC_ALL_PERF_DUMP) {
		for (uint16_t i = 0U; i < WSSR_BANK_PERFS; i++) {
			ssize_t n = fs_read(&file, ctx->show_buf, WSSR_PERFORMANCE_SIZE);

			if (n != (ssize_t)WSSR_PERFORMANCE_SIZE) {
				ret = -EIO;
				break;
			}
			wssr_print_performance_summary(
				0U, i, (const struct wssr_performance *)ctx->show_buf);
		}
	} else if (func == WSSR_FUNC_ALL_PATCH_DUMP) {
		for (uint16_t i = 0U; i < WSSR_BANK_PATCHES; i++) {
			ssize_t n = fs_read(&file, ctx->show_buf, WSSR_PATCH_SIZE);

			if (n != (ssize_t)WSSR_PATCH_SIZE) {
				ret = -EIO;
				break;
			}
			wssr_print_patch_summary(0U, i, (const struct wssr_patch *)ctx->show_buf);
		}
	} else if (func == WSSR_FUNC_WAVE_SEQ_DUMP) {
		char ws_name[WSSR_WAVESEQ_NAME_SIZE];

		ret = fs_seek(&file, WSSR_WAVESEQ_NAMES_OFFSET, FS_SEEK_SET);
		if (ret == 0) {
			for (uint16_t i = 0U; i < WSSR_WAVESEQ_COUNT; i++) {
				ssize_t n = fs_read(&file, ws_name, sizeof(ws_name));

				if (n != (ssize_t)sizeof(ws_name)) {
					ret = -EIO;
					break;
				}
				wssr_print_waveseq_name(0U, i, ws_name);
			}
		}
	}

	(void)fs_close(&file);
	k_mutex_unlock(&ctx->lock);
	return ret;
}

int wssr_lib_send(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		  uint8_t channel, const char *filename, uint8_t target_bank)
{
	char path[WSSR_LIB_PATH_MAX];
	struct fs_file_t file;
	struct wssr_tx_packer packer;
	uint8_t chunk[WSSR_LIB_TX_READ_CHUNK];
	uint8_t func;
	uint32_t expected_size;
	uint32_t remaining;
	uint32_t checksum_sum = 0U;
	int ret;

	if (ctx == NULL || midi_dev == NULL) {
		return -EINVAL;
	}

	ret = wssr_lib_resolve_path(filename, path, sizeof(path));
	if (ret < 0) {
		return ret;
	}

	if (!wssr_lib_ext_info(path, &func, &expected_size)) {
		return -EINVAL;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	if (!ctx->mounted) {
		k_mutex_unlock(&ctx->lock);
		return -ENODEV;
	}

	ret = fs_stat(path, &ctx->dirent);
	if (ret < 0) {
		k_mutex_unlock(&ctx->lock);
		return ret;
	}

	if (ctx->dirent.size != expected_size) {
		k_mutex_unlock(&ctx->lock);
		return -EMSGSIZE;
	}

	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_READ);
	if (ret < 0) {
		k_mutex_unlock(&ctx->lock);
		return ret;
	}

	memset(&packer, 0, sizeof(packer));
	packer.midi_dev = midi_dev;
	packer.group = group;

	/* Korg Wavestation SR dump header: 42 3n 28 <func> <bank> */
	ret = wssr_tx_packer_push(&packer, WSSR_SYSEX_MFR_KORG);
	if (ret == 0) {
		ret = wssr_tx_packer_push(
			&packer,
			(uint8_t)(WSSR_SYSEX_CHAN_PREFIX | (channel & WSSR_SYSEX_CHAN_MASK)));
	}
	if (ret == 0) {
		ret = wssr_tx_packer_push(&packer, WSSR_SYSEX_MODEL_WS);
	}
	if (ret == 0) {
		ret = wssr_tx_packer_push(&packer, func);
	}
	if (ret == 0) {
		ret = wssr_tx_packer_push(&packer, target_bank & MIDI_MSG_DATA_MASK);
	}

	remaining = expected_size;
	while (ret == 0 && remaining > 0U) {
		size_t to_read = remaining;
		ssize_t n;

		if (to_read > sizeof(chunk)) {
			to_read = sizeof(chunk);
		}

		n = fs_read(&file, chunk, to_read);
		if (n <= 0) {
			ret = -EIO;
			break;
		}

		for (ssize_t i = 0; i < n; i++) {
			uint8_t lo = chunk[i] & WSSR_NIBBLE_MASK;
			uint8_t hi = (chunk[i] >> WSSR_NIBBLE_HIGH_SHIFT) & WSSR_NIBBLE_MASK;

			checksum_sum += lo;
			checksum_sum += hi;

			ret = wssr_tx_packer_push(&packer, lo);
			if (ret < 0) {
				break;
			}
			ret = wssr_tx_packer_push(&packer, hi);
			if (ret < 0) {
				break;
			}
		}

		remaining -= (uint32_t)n;
	}

	if (ret == 0) {
		ret = wssr_tx_packer_push(&packer, (uint8_t)(checksum_sum & WSSR_CHECKSUM_MASK));
	}
	if (ret == 0) {
		ret = wssr_tx_packer_finish(&packer);
	}

	(void)fs_close(&file);
	k_mutex_unlock(&ctx->lock);
	return ret;
}

/**
 * @brief Helper for wssr_lib_grab_bank() to request one bank component and await commit.
 */
static int wssr_lib_grab_step(struct wssr_lib_ctx *ctx, uint8_t expected_func, int req_ret)
{
	int wait_ret;
	int save_err;
	uint8_t save_func;

	if (req_ret < 0) {
		return req_ret;
	}

	wait_ret = k_sem_take(&ctx->done_sem, K_SECONDS(WSSR_LIB_GRAB_TIMEOUT_S));
	if (wait_ret < 0) {
		return -ETIMEDOUT;
	}

	k_mutex_lock(&ctx->lock, K_FOREVER);
	save_func = ctx->last_func;
	save_err = ctx->last_err;
	k_mutex_unlock(&ctx->lock);

	if (save_func != expected_func) {
		return -EPROTO;
	}

	return save_err;
}

int wssr_lib_grab_one(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		      uint8_t channel, uint8_t bank, uint8_t func, const char *base_name)
{
	int req_ret;
	int ret;

	if (ctx == NULL || midi_dev == NULL) {
		return -EINVAL;
	}

	if (func != WSSR_FUNC_ALL_PERF_DUMP && func != WSSR_FUNC_ALL_PATCH_DUMP &&
	    func != WSSR_FUNC_WAVE_SEQ_DUMP) {
		return -EINVAL;
	}

	ret = wssr_lib_arm(ctx, base_name);
	if (ret < 0) {
		return ret;
	}

	k_sem_reset(&ctx->done_sem);

	if (func == WSSR_FUNC_ALL_PERF_DUMP) {
		req_ret = wssr_sysex_request_all_perf(midi_dev, group, channel, bank);
	} else if (func == WSSR_FUNC_ALL_PATCH_DUMP) {
		req_ret = wssr_sysex_request_all_patch(midi_dev, group, channel, bank);
	} else {
		req_ret = wssr_sysex_request_wave_seq(midi_dev, group, channel, bank);
	}

	ret = wssr_lib_grab_step(ctx, func, req_ret);
	wssr_lib_disarm(ctx);
	return ret;
}

int wssr_lib_grab_bank(struct wssr_lib_ctx *ctx, const struct device *midi_dev, uint8_t group,
		       uint8_t channel, uint8_t bank, const char *base_name)
{
	int ret;

	if (ctx == NULL || midi_dev == NULL) {
		return -EINVAL;
	}

	ret = wssr_lib_arm(ctx, base_name);
	if (ret < 0) {
		return ret;
	}

	k_sem_reset(&ctx->done_sem);
	printk("Librarian: [1/3] Requesting Performances (Bank %u)...\n", bank);
	ret = wssr_lib_grab_step(ctx, WSSR_FUNC_ALL_PERF_DUMP,
				 wssr_sysex_request_all_perf(midi_dev, group, channel, bank));
	if (ret < 0) {
		wssr_lib_disarm(ctx);
		return ret;
	}

	k_sem_reset(&ctx->done_sem);
	printk("Librarian: [2/3] Requesting Patches (Bank %u)...\n", bank);
	ret = wssr_lib_grab_step(ctx, WSSR_FUNC_ALL_PATCH_DUMP,
				 wssr_sysex_request_all_patch(midi_dev, group, channel, bank));
	if (ret < 0) {
		wssr_lib_disarm(ctx);
		return ret;
	}

	k_sem_reset(&ctx->done_sem);
	printk("Librarian: [3/3] Requesting Wave Sequences (Bank %u)...\n", bank);
	ret = wssr_lib_grab_step(ctx, WSSR_FUNC_WAVE_SEQ_DUMP,
				 wssr_sysex_request_wave_seq(midi_dev, group, channel, bank));
	wssr_lib_disarm(ctx);
	return ret;
}
