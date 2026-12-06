/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file wssr_shell.h
 * @brief Zephyr shell command interface for Korg Wavestation SR SysEx requests.
 *
 * Registers the ``wssr`` shell command tree for requesting single items, full
 * banks, Wave Sequences, Multi Setups, All Data dumps, changing the active
 * MIDI channel, and inspecting MIDI driver overrun statistics.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#ifndef WSSR_SHELL_H_
#define WSSR_SHELL_H_

#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>

#include "wssr_lib.h"
#include "wssr_sysex.h"

/**
 * @brief Bind application resources to the ``wssr`` Zephyr shell commands.
 *
 * @param midi_dev    MIDI UART device instance used for transmitting requests
 *                    and reading driver statistics.
 * @param sysex       SysEx parser context (used for message count reporting).
 * @param lib         Internal-flash bank librarian context (may be NULL).
 * @param req_channel Shared atomic holding the 0-based MIDI channel (0 to 15).
 * @param ump_group   UMP group number (0 to 15) for transmitted packets.
 */
void wssr_shell_init(const struct device *midi_dev, const struct wssr_sysex_ctx *sysex,
		     struct wssr_lib_ctx *lib, atomic_t *req_channel, uint8_t ump_group);

#endif /* WSSR_SHELL_H_ */
