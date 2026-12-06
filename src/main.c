/*
 * Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file main.c
 * @brief Korg Wavestation SR SysEx receiver and analyser for NXP FRDM-MCXC444.
 *
 * Uses the ``zephyr-midi`` UMP UART driver (``zephyr,midi-uart``) and
 * ``midi_msg_dispatch()`` to receive and analyse incoming Korg Wavestation SR
 * SysEx dumps on the console. When on-board buttons ``sw0`` (SW2) and ``sw1``
 * (SW3) are present in devicetree, pressing them transmits Single Performance
 * and Single Patch Dump Requests on MIDI Channel 16.
 *
 * @author Jan-Willem Smaal <usenet@gispen.org>
 * @date 2026-12-06
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <zephyr/audio/midi.h>
#include <zephyr/audio/midi_msg.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/midi.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include "wssr_lib.h"
#include "wssr_shell.h"
#include "wssr_sysex.h"
#include "wssr_types.h"

/** @brief Default UMP group for transmitted dump requests. */
#define WSSR_DEFAULT_UMP_GROUP    0U
/** @brief Default 0-based MIDI channel (15 = MIDI Channel 16, format 0x3F). */
#define WSSR_DEFAULT_MIDI_CHANNEL 15U
/** @brief Default memory bank requested by buttons (0 = RAM1). */
#define WSSR_DEFAULT_REQ_BANK     0U
/** @brief Default Performance/Patch index requested by buttons (0 = first). */
#define WSSR_DEFAULT_REQ_INDEX    0U
/** @brief Poll timeout for midi_process() so button requests are serviced. */
#define WSSR_MIDI_POLL_MS         20U
/** @brief Minimum interval in milliseconds between accepted button presses. */
#define WSSR_BTN_DEBOUNCE_MS      250U

/** @brief Bitmask flag set by SW2 ISR to request a Single Performance dump. */
#define WSSR_REQ_FLAG_PERF  BIT(0)
/** @brief Bitmask flag set by SW3 ISR to request a Single Patch dump. */
#define WSSR_REQ_FLAG_PATCH BIT(1)

/**
 * @brief Encapsulated application context for the Wavestation SR analyser.
 */
struct wssr_app_ctx {
	const struct device *midi_dev;
	struct wssr_sysex_ctx sysex;
	struct wssr_lib_ctx lib;
	atomic_t req_flags;
	atomic_t req_channel;
	uint32_t last_btn_ms;
#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw0))
	struct gpio_callback sw0_cb;
#endif
#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw1))
	struct gpio_callback sw1_cb;
#endif
};

static const struct midi_msg_callbacks wssr_midi_cbs = {
	.sysex7 = wssr_sysex_on_chunk,
};

static void wssr_rx_packet_cb(const struct device *dev, const struct midi_ump ump, void *user_data)
{
	struct wssr_app_ctx *app = (struct wssr_app_ctx *)user_data;

	ARG_UNUSED(dev);

	if (app == NULL) {
		return;
	}

	(void)midi_msg_dispatch(&wssr_midi_cbs, ump, &app->sysex);
}

static const struct midi_ops wssr_midi_ops = {
	.rx_packet_cb = wssr_rx_packet_cb,
};

#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw0))
static const struct gpio_dt_spec wssr_sw0 = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static void wssr_sw0_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	struct wssr_app_ctx *app = CONTAINER_OF(cb, struct wssr_app_ctx, sw0_cb);

	ARG_UNUSED(port);
	ARG_UNUSED(pins);

	(void)atomic_or(&app->req_flags, WSSR_REQ_FLAG_PERF);
}
#endif

#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw1))
static const struct gpio_dt_spec wssr_sw1 = GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios);

static void wssr_sw1_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	struct wssr_app_ctx *app = CONTAINER_OF(cb, struct wssr_app_ctx, sw1_cb);

	ARG_UNUSED(port);
	ARG_UNUSED(pins);

	(void)atomic_or(&app->req_flags, WSSR_REQ_FLAG_PATCH);
}
#endif

/**
 * @brief Configure an optional GPIO push-button with falling-edge interrupt.
 */
static int wssr_setup_button(const struct gpio_dt_spec *spec, struct gpio_callback *cb,
			     gpio_callback_handler_t handler)
{
	int ret;

	if (!gpio_is_ready_dt(spec)) {
		return -ENODEV;
	}

	ret = gpio_pin_configure_dt(spec, GPIO_INPUT);
	if (ret < 0) {
		return ret;
	}

	ret = gpio_pin_interrupt_configure_dt(spec, GPIO_INT_EDGE_TO_ACTIVE);
	if (ret < 0) {
		return ret;
	}

	gpio_init_callback(cb, handler, BIT(spec->pin));
	ret = gpio_add_callback(spec->port, cb);
	if (ret < 0) {
		return ret;
	}

	return 0;
}

/**
 * @brief Transmit any pending dump request triggered by on-board buttons.
 */
static void wssr_service_requests(struct wssr_app_ctx *app)
{
	atomic_val_t flags = atomic_set(&app->req_flags, 0);
	uint32_t now;
	int ret;

	if (flags == 0) {
		return;
	}

	now = k_uptime_get_32();
	if ((now - app->last_btn_ms) < WSSR_BTN_DEBOUNCE_MS) {
		return;
	}
	app->last_btn_ms = now;

	if ((flags & WSSR_REQ_FLAG_PERF) != 0) {
		uint8_t ch = (uint8_t)(atomic_get(&app->req_channel) & WSSR_SYSEX_CHAN_MASK);

		ret = wssr_sysex_request_single_perf(app->midi_dev, WSSR_DEFAULT_UMP_GROUP, ch,
						     WSSR_DEFAULT_REQ_BANK, WSSR_DEFAULT_REQ_INDEX);
		if (ret == 0) {
			printk("TX: Single Performance Dump Request (Ch %u, Bank %u, Index %u)\n",
			       (unsigned int)(ch + 1U), WSSR_DEFAULT_REQ_BANK,
			       WSSR_DEFAULT_REQ_INDEX);
		} else {
			printk("TX: Single Performance Request failed (%d)\n", ret);
		}
	}

	if ((flags & WSSR_REQ_FLAG_PATCH) != 0) {
		uint8_t ch = (uint8_t)(atomic_get(&app->req_channel) & WSSR_SYSEX_CHAN_MASK);

		ret = wssr_sysex_request_single_patch(app->midi_dev, WSSR_DEFAULT_UMP_GROUP, ch,
						      WSSR_DEFAULT_REQ_BANK,
						      WSSR_DEFAULT_REQ_INDEX);
		if (ret == 0) {
			printk("TX: Single Patch Dump Request (Ch %u, Bank %u, Index %u)\n",
			       (unsigned int)(ch + 1U), WSSR_DEFAULT_REQ_BANK,
			       WSSR_DEFAULT_REQ_INDEX);
		} else {
			printk("TX: Single Patch Request failed (%d)\n", ret);
		}
	}
}

int main(void)
{
	static struct wssr_app_ctx app;
	const struct device *midi_dev = DEVICE_DT_GET(DT_NODELABEL(midi0));
	int ret;

	app.midi_dev = midi_dev;
	app.req_flags = ATOMIC_INIT(0);
	app.req_channel = ATOMIC_INIT(WSSR_DEFAULT_MIDI_CHANNEL);
	app.last_btn_ms = 0U;
	wssr_sysex_init(&app.sysex, midi_dev);
	ret = wssr_lib_init(&app.lib);
	if (ret == 0) {
		wssr_sysex_set_librarian(&app.sysex, &app.lib);
	}
	wssr_shell_init(midi_dev, &app.sysex, &app.lib, &app.req_channel, WSSR_DEFAULT_UMP_GROUP);

	if (!device_is_ready(midi_dev)) {
		printk("MIDI device %s is not ready\n", midi_dev->name);
		return -ENODEV;
	}

	ret = midi_set_ops(midi_dev, &wssr_midi_ops, &app);
	if (ret < 0) {
		printk("Failed to register MIDI callbacks: %d\n", ret);
		return ret;
	}

#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw0))
	ret = wssr_setup_button(&wssr_sw0, &app.sw0_cb, wssr_sw0_isr);
	if (ret < 0) {
		printk("Warning: SW2 (sw0) init failed: %d\n", ret);
	}
#endif

#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(sw1))
	ret = wssr_setup_button(&wssr_sw1, &app.sw1_cb, wssr_sw1_isr);
	if (ret < 0) {
		printk("Warning: SW3 (sw1) init failed: %d\n", ret);
	}
#endif

	printk("Korg Wavestation SR SysEx Analyser ready on %s (Req Ch %u)\n", midi_dev->name,
	       (unsigned int)(WSSR_DEFAULT_MIDI_CHANNEL + 1U));
	printk("  SW2: Request Single Performance (RAM1:00) | SW3: Request Single Patch (RAM1:00)\n");

	while (true) {
		(void)midi_process(midi_dev, K_MSEC(WSSR_MIDI_POLL_MS));
		wssr_service_requests(&app);
	}

	return 0;
}
