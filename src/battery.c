/*
 * Battery voltage = nRF52840 VDD, measured by the SAADC internal VDD input.
 * The battery is wired directly to the XIAO 3V3 pin, so VDD is the battery.
 * (On USB power VDD is the onboard 3.3 V regulator -> reads as 100 %.)
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/logging/log.h>

#include "battery.h"

LOG_MODULE_REGISTER(battery, LOG_LEVEL_INF);

static const struct adc_dt_spec vdd_adc = ADC_DT_SPEC_GET(DT_PATH(zephyr_user));

int battery_init(void)
{
	if (!adc_is_ready_dt(&vdd_adc)) {
		LOG_ERR("ADC not ready");
		return -ENODEV;
	}

	return adc_channel_setup_dt(&vdd_adc);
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

	err = adc_sequence_init_dt(&vdd_adc, &seq);
	if (err) {
		return err;
	}

	err = adc_read_dt(&vdd_adc, &seq);
	if (err) {
		return err;
	}

	mv = raw < 0 ? 0 : raw;
	err = adc_raw_to_millivolts_dt(&vdd_adc, &mv);
	if (err) {
		return err;
	}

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
