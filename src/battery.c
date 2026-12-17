/*
 * Battery voltage measurement, selected by Kconfig:
 *
 * CONFIG_ZB_BUTTON_BATTERY_AA: 2x AA wired directly to the XIAO 3V3 pin, so
 *   VDD is the battery, measured by the SAADC internal VDD input.
 *   (On USB power VDD is the onboard 3.3 V regulator -> reads as 100 %.)
 *
 * CONFIG_ZB_BUTTON_BATTERY_LIPO: LiPo on the BAT pads, measured through the
 *   onboard 1M/510k divider on P0.31 (AIN7). The divider's low side is P0.14;
 *   it is kept low all the time (Seeed advice: P0.14 high with a battery
 *   connected can overdrive P0.31). Costs ~2.7 uA through the divider.
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include "battery.h"

LOG_MODULE_REGISTER(battery, LOG_LEVEL_INF);

#if defined(CONFIG_ZB_BUTTON_BATTERY_LIPO)
#define BATT_ADC_IDX     1
/* VBAT = V(P0.31) * (1000k + 510k) / 510k */
#define DIV_FULL_KOHM    1510
#define DIV_OUT_KOHM     510

static const struct gpio_dt_spec vbat_en =
	GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), vbat_enable_gpios);
#else
#define BATT_ADC_IDX     0
#endif

static const struct adc_dt_spec batt_adc =
	ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), BATT_ADC_IDX);

int battery_init(void)
{
	if (!adc_is_ready_dt(&batt_adc)) {
		LOG_ERR("ADC not ready");
		return -ENODEV;
	}

#if defined(CONFIG_ZB_BUTTON_BATTERY_LIPO)
	if (!gpio_is_ready_dt(&vbat_en)) {
		return -ENODEV;
	}
	/* Active (= physically low): divider connected, permanently. */
	int err = gpio_pin_configure_dt(&vbat_en, GPIO_OUTPUT_ACTIVE);

	if (err) {
		return err;
	}
#endif

	return adc_channel_setup_dt(&batt_adc);
}

int battery_read_mv(void)
{
	int16_t raw;
	int32_t mv;
	struct adc_sequence seq = {
		.buffer = &raw,
		.buffer_size = sizeof(raw),
	};
	int err;

	err = adc_sequence_init_dt(&batt_adc, &seq);
	if (err) {
		return err;
	}

	err = adc_read_dt(&batt_adc, &seq);
	if (err) {
		return err;
	}

	mv = raw < 0 ? 0 : raw;
	err = adc_raw_to_millivolts_dt(&batt_adc, &mv);
	if (err) {
		return err;
	}

#if defined(CONFIG_ZB_BUTTON_BATTERY_LIPO)
	mv = mv * DIV_FULL_KOHM / DIV_OUT_KOHM;
#endif

	return (int)mv;
}

uint8_t battery_mv_to_percent(int mv)
{
	const int full = CONFIG_ZB_BUTTON_BATTERY_FULL_MV;
	const int empty = CONFIG_ZB_BUTTON_BATTERY_EMPTY_MV;

	if (mv >= full) {
		return 100;
	}
	if (mv <= empty) {
		return 0;
	}

	return (uint8_t)(((mv - empty) * 100) / (full - empty));
}
