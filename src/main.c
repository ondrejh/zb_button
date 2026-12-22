/*
 * Zigbee battery button - XIAO nRF52840 Sense
 *
 * Endpoint 1, HA profile, On/Off Switch device (button 1):
 *   server: Basic, Identify, Power Configuration (battery voltage + %)
 *   client: Identify, On/Off
 * Endpoint 2, HA profile, On/Off Switch device (button 2):
 *   client: On/Off
 *
 * Button 1 (D1 / P0.03 to GND):
 *   short press        -> ZCL On/Off "Toggle" from endpoint 1 (zha_event endpoint_id 1)
 *   hold >= 10 s       -> factory reset (leave network, start pairing again),
 *                         only within FACTORY_RESET_WINDOW_S after power-up, so
 *                         a visitor holding the door bell can't unpair it.
 *                         Removing the device in ZHA also makes it re-pair.
 *
 * Button 2 (D2 / P0.28 to GND):
 *   press (any length) -> ZCL On/Off "Toggle" from endpoint 2 (zha_event endpoint_id 2)
 *
 * LEDs: blue blinks while not joined, green flashes when a toggle is sent,
 *       red blinks while Identify is active.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/pm/device.h>
#include <zephyr/logging/log.h>
#include <dk_buttons_and_leds.h>
#include <ram_pwrdn.h>

#include <zboss_api.h>
#include <zboss_api_addons.h>
#include <zigbee/zigbee_app_utils.h>
#include <zigbee/zigbee_error_handler.h>
#include <zb_nrf_platform.h>

#include "battery.h"

LOG_MODULE_REGISTER(zb_button, LOG_LEVEL_INF);

#if !defined ZB_ED_ROLE
#error Define ZB_ED_ROLE to compile end device source code.
#endif

#define BUTTON1_EP              1
#define BUTTON1_MSK             DK_BTN1_MSK
#define BUTTON2_EP              2
#define BUTTON2_MSK             DK_BTN2_MSK

/* Factory reset (10 s hold) is accepted only this long after boot.
 * To reset: re-insert the batteries, then hold the button for 10 s.
 */
#define FACTORY_RESET_WINDOW_S  30

#define LED_RED                 DK_LED1
#define LED_GREEN               DK_LED2
#define LED_BLUE                DK_LED3

/* Coordinator (ZHA) address and endpoint the toggle command is sent to. */
#define COORDINATOR_ADDR        0x0000
#define COORDINATOR_EP          1

/* Poll the parent often right after joining so ZHA can interview/configure
 * the device, and briefly after a button press so it can be reached from HA.
 * Otherwise use a slower poll.
 */
#define FAST_POLL_MS            1000
#define SLOW_POLL_MS            60000
#define FAST_POLL_JOIN_MS       (3 * 60 * 1000)
#define FAST_POLL_PRESS_MS      (15 * 1000)

#define BASIC_MANUF_NAME        "DIY"
#define BASIC_MODEL_ID          "zb_button"
#define BASIC_DATE_CODE         "20261217"
#define BASIC_SW_VER            "1.1.0"

#if defined(CONFIG_ZB_BUTTON_BATTERY_LIPO)
/* Temporary: 1S LiPo on the BAT pads, rated 3.7 V (in 100 mV units). */
#define BATTERY_SIZE            ZB_ZCL_POWER_CONFIG_BATTERY_SIZE_OTHER
#define BATTERY_QUANTITY        1
#define BATTERY_RATED_100MV     37
#else
/* 2x AA Li-FeS2, rated 1.5 V per cell (in 100 mV units). */
#define BATTERY_SIZE            ZB_ZCL_POWER_CONFIG_BATTERY_SIZE_AA
#define BATTERY_QUANTITY        2
#define BATTERY_RATED_100MV     15
#endif

/* ------------------------------------------------------------------------ */
/* ZCL attributes                                                            */
/* ------------------------------------------------------------------------ */

struct zb_device_ctx {
	zb_zcl_basic_attrs_ext_t basic_attr;
	zb_zcl_identify_attrs_t identify_attr;
	struct {
		zb_uint8_t voltage;        /* 0x0020, 100 mV units */
		zb_uint8_t size;           /* 0x0031 */
		zb_uint8_t quantity;       /* 0x0033 */
		zb_uint8_t rated_voltage;  /* 0x0034, 100 mV units */
		zb_uint8_t percentage;     /* 0x0021, 0.5 % units (200 = 100 %) */
	} power_attr;
};

static struct zb_device_ctx dev_ctx;

ZB_ZCL_DECLARE_BASIC_ATTRIB_LIST_EXT(
	basic_attr_list,
	&dev_ctx.basic_attr.zcl_version,
	&dev_ctx.basic_attr.app_version,
	&dev_ctx.basic_attr.stack_version,
	&dev_ctx.basic_attr.hw_version,
	dev_ctx.basic_attr.mf_name,
	dev_ctx.basic_attr.model_id,
	dev_ctx.basic_attr.date_code,
	&dev_ctx.basic_attr.power_source,
	dev_ctx.basic_attr.location_id,
	&dev_ctx.basic_attr.ph_env,
	dev_ctx.basic_attr.sw_ver);

ZB_ZCL_DECLARE_IDENTIFY_SERVER_ATTRIB_LIST(
	identify_server_attr_list,
	&dev_ctx.identify_attr.identify_time);

ZB_ZCL_DECLARE_IDENTIFY_CLIENT_ATTRIB_LIST(identify_client_attr_list);

ZB_ZCL_DECLARE_ON_OFF_CLIENT_ATTRIB_LIST(on_off_client_attr_list);
ZB_ZCL_DECLARE_ON_OFF_CLIENT_ATTRIB_LIST(on_off_client_attr_list2);

/* Power Configuration (battery) - declared by hand so that both BatteryVoltage
 * and BatteryPercentageRemaining are reportable.
 */
ZB_ZCL_START_DECLARE_ATTRIB_LIST_CLUSTER_REVISION(power_config_attr_list, ZB_ZCL_POWER_CONFIG)
	{
		ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID,
		ZB_ZCL_ATTR_TYPE_U8,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY | ZB_ZCL_ATTR_ACCESS_REPORTING,
		ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
		(void *)&dev_ctx.power_attr.voltage
	},
	{
		ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
		ZB_ZCL_ATTR_TYPE_U8,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY | ZB_ZCL_ATTR_ACCESS_REPORTING,
		ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
		(void *)&dev_ctx.power_attr.percentage
	},
	{
		ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_SIZE_ID,
		ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY,
		ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
		(void *)&dev_ctx.power_attr.size
	},
	{
		ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_QUANTITY_ID,
		ZB_ZCL_ATTR_TYPE_U8,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY,
		ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
		(void *)&dev_ctx.power_attr.quantity
	},
	{
		ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_RATED_VOLTAGE_ID,
		ZB_ZCL_ATTR_TYPE_U8,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY,
		ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
		(void *)&dev_ctx.power_attr.rated_voltage
	},
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;

/* ------------------------------------------------------------------------ */
/* Endpoint / device declaration                                             */
/* ------------------------------------------------------------------------ */

#define BUTTON_IN_CLUSTER_NUM   3
#define BUTTON_OUT_CLUSTER_NUM  2
#define BUTTON_REPORT_ATTR_COUNT 4

static zb_zcl_cluster_desc_t button_clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BASIC,
			    ZB_ZCL_ARRAY_SIZE(basic_attr_list, zb_zcl_attr_t),
			    basic_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_IDENTIFY,
			    ZB_ZCL_ARRAY_SIZE(identify_server_attr_list, zb_zcl_attr_t),
			    identify_server_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
			    ZB_ZCL_ARRAY_SIZE(power_config_attr_list, zb_zcl_attr_t),
			    power_config_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_IDENTIFY,
			    ZB_ZCL_ARRAY_SIZE(identify_client_attr_list, zb_zcl_attr_t),
			    identify_client_attr_list,
			    ZB_ZCL_CLUSTER_CLIENT_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_ON_OFF,
			    ZB_ZCL_ARRAY_SIZE(on_off_client_attr_list, zb_zcl_attr_t),
			    on_off_client_attr_list,
			    ZB_ZCL_CLUSTER_CLIENT_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
};

/* ZBOSS pastes these tokens, so they must be literal numbers (3 in, 2 out). */
ZB_DECLARE_SIMPLE_DESC(3, 2);

ZB_AF_SIMPLE_DESC_TYPE(3, 2) simple_desc_button_ep = {
	BUTTON1_EP,
	ZB_AF_HA_PROFILE_ID,
	ZB_HA_ON_OFF_SWITCH_DEVICE_ID,
	0, /* device version */
	0, /* reserved */
	BUTTON_IN_CLUSTER_NUM,
	BUTTON_OUT_CLUSTER_NUM,
	{
		/* in (server) */
		ZB_ZCL_CLUSTER_ID_BASIC,
		ZB_ZCL_CLUSTER_ID_IDENTIFY,
		ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
		/* out (client) */
		ZB_ZCL_CLUSTER_ID_IDENTIFY,
		ZB_ZCL_CLUSTER_ID_ON_OFF,
	}
};

ZBOSS_DEVICE_DECLARE_REPORTING_CTX(button_reporting_ctx, BUTTON_REPORT_ATTR_COUNT);

ZB_AF_DECLARE_ENDPOINT_DESC(button_ep, BUTTON1_EP, ZB_AF_HA_PROFILE_ID, 0, NULL,
			    ZB_ZCL_ARRAY_SIZE(button_clusters, zb_zcl_cluster_desc_t),
			    button_clusters,
			    (zb_af_simple_desc_1_1_t *)&simple_desc_button_ep,
			    BUTTON_REPORT_ATTR_COUNT, button_reporting_ctx,
			    0, NULL);

/* Endpoint 2: button 2, On/Off client only (0 in, 1 out). */
static zb_zcl_cluster_desc_t button2_clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_ON_OFF,
			    ZB_ZCL_ARRAY_SIZE(on_off_client_attr_list2, zb_zcl_attr_t),
			    on_off_client_attr_list2,
			    ZB_ZCL_CLUSTER_CLIENT_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
};

ZB_DECLARE_SIMPLE_DESC(0, 1);

ZB_AF_SIMPLE_DESC_TYPE(0, 1) simple_desc_button2_ep = {
	BUTTON2_EP,
	ZB_AF_HA_PROFILE_ID,
	ZB_HA_ON_OFF_SWITCH_DEVICE_ID,
	0, /* device version */
	0, /* reserved */
	0, /* in clusters */
	1, /* out clusters */
	{
		ZB_ZCL_CLUSTER_ID_ON_OFF,
	}
};

ZB_AF_DECLARE_ENDPOINT_DESC(button2_ep, BUTTON2_EP, ZB_AF_HA_PROFILE_ID, 0, NULL,
			    ZB_ZCL_ARRAY_SIZE(button2_clusters, zb_zcl_cluster_desc_t),
			    button2_clusters,
			    (zb_af_simple_desc_1_1_t *)&simple_desc_button2_ep,
			    0, NULL,
			    0, NULL);

ZBOSS_DECLARE_DEVICE_CTX_2_EP(button_ctx, button_ep, button2_ep);

/* ------------------------------------------------------------------------ */
/* LEDs                                                                      */
/* ------------------------------------------------------------------------ */

static void join_blink_fn(struct k_timer *t)
{
	static bool on;

	on = !on;
	dk_set_led(LED_BLUE, on);
}
static K_TIMER_DEFINE(join_blink_timer, join_blink_fn, NULL);

static void green_off_fn(struct k_timer *t)
{
	dk_set_led_off(LED_GREEN);
}
static K_TIMER_DEFINE(green_off_timer, green_off_fn, NULL);

static void flash_green(void)
{
	dk_set_led_on(LED_GREEN);
	k_timer_start(&green_off_timer, K_MSEC(100), K_NO_WAIT);
}

static void network_led_update(void)
{
	if (ZB_JOINED()) {
		k_timer_stop(&join_blink_timer);
		dk_set_led_off(LED_BLUE);
	} else if (k_timer_remaining_get(&join_blink_timer) == 0) {
		k_timer_start(&join_blink_timer, K_MSEC(250), K_MSEC(250));
	}
}

static void toggle_identify_led(zb_bufid_t bufid)
{
	static int blink;

	dk_set_led(LED_RED, (++blink) % 2);
	ZB_SCHEDULE_APP_ALARM(toggle_identify_led, bufid, ZB_MILLISECONDS_TO_BEACON_INTERVAL(100));
}

static void identify_cb(zb_bufid_t bufid)
{
	if (bufid) {
		ZB_SCHEDULE_APP_CALLBACK(toggle_identify_led, bufid);
	} else {
		ZVUNUSED(ZB_SCHEDULE_APP_ALARM_CANCEL(toggle_identify_led, ZB_ALARM_ANY_PARAM));
		dk_set_led_off(LED_RED);
	}
}

/* ------------------------------------------------------------------------ */
/* Battery                                                                   */
/* ------------------------------------------------------------------------ */

static atomic_t battery_mv;

/* Runs in ZBOSS context: update ZCL attributes (triggers reporting). */
static void battery_update_zcl(zb_uint8_t unused)
{
	int mv = (int)atomic_get(&battery_mv);
	zb_uint8_t voltage = (zb_uint8_t)MIN(mv / 100, 0xFE);
	zb_uint8_t percentage = battery_mv_to_percent(mv) * 2;

	ZVUNUSED(unused);

	ZB_ZCL_SET_ATTRIBUTE(BUTTON1_EP, ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
			     ZB_ZCL_CLUSTER_SERVER_ROLE,
			     ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID,
			     &voltage, ZB_FALSE);
	ZB_ZCL_SET_ATTRIBUTE(BUTTON1_EP, ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
			     ZB_ZCL_CLUSTER_SERVER_ROLE,
			     ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
			     &percentage, ZB_FALSE);
}

static void battery_work_fn(struct k_work *work)
{
	int mv = battery_read_mv();

	if (mv < 0) {
		LOG_ERR("Battery read failed (%d)", mv);
	} else {
		LOG_INF("Battery: %d mV (%u %%)", mv, battery_mv_to_percent(mv));
		atomic_set(&battery_mv, mv);
		ZB_SCHEDULE_APP_CALLBACK(battery_update_zcl, 0);
	}

	k_work_schedule(k_work_delayable_from_work(work),
			K_MINUTES(CONFIG_ZB_BUTTON_BATTERY_PERIOD_MIN));
}
static K_WORK_DELAYABLE_DEFINE(battery_work, battery_work_fn);

/* ------------------------------------------------------------------------ */
/* Parent polling                                                            */
/* ------------------------------------------------------------------------ */

static void slow_poll(zb_uint8_t unused)
{
	ZVUNUSED(unused);
	LOG_INF("Switching to slow poll (%d ms)", SLOW_POLL_MS);
	zb_zdo_pim_set_long_poll_interval(SLOW_POLL_MS);
}

/* Poll fast for duration_ms, then go back to slow poll. Never shortens a
 * window that is already running. Call from ZBOSS context only.
 */
static void fast_poll_start(uint32_t duration_ms)
{
	static int64_t fast_poll_end;
	int64_t end = k_uptime_get() + duration_ms;

	if (end <= fast_poll_end) {
		return;
	}
	fast_poll_end = end;

	zb_zdo_pim_set_long_poll_interval(FAST_POLL_MS);
	ZVUNUSED(ZB_SCHEDULE_APP_ALARM_CANCEL(slow_poll, ZB_ALARM_ANY_PARAM));
	ZB_SCHEDULE_APP_ALARM(slow_poll, 0,
			      ZB_MILLISECONDS_TO_BEACON_INTERVAL(duration_ms));
}

/* ------------------------------------------------------------------------ */
/* Button                                                                    */
/* ------------------------------------------------------------------------ */

/* src_ep: endpoint of the button that was pressed (BUTTON1_EP / BUTTON2_EP). */
static void send_toggle(zb_bufid_t bufid, zb_uint16_t src_ep)
{
	zb_uint16_t dst_addr = COORDINATOR_ADDR;

	if (!ZB_JOINED()) {
		LOG_WRN("Not joined - toggle not sent");
		zb_buf_free(bufid);
		return;
	}

	LOG_INF("Button %u: send Toggle", src_ep);
	ZB_ZCL_ON_OFF_SEND_REQ(bufid,
			       dst_addr,
			       ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
			       COORDINATOR_EP,
			       (zb_uint8_t)src_ep,
			       ZB_AF_HA_PROFILE_ID,
			       ZB_ZCL_DISABLE_DEFAULT_RESPONSE,
			       ZB_ZCL_CMD_ON_OFF_TOGGLE_ID,
			       NULL);
	flash_green();
	fast_poll_start(FAST_POLL_PRESS_MS);
}

static void button_handler(uint32_t button_state, uint32_t has_changed)
{
	/* A hold started after the window never triggers a factory reset. */
	if (k_uptime_get() < FACTORY_RESET_WINDOW_S * MSEC_PER_SEC) {
		check_factory_reset_button(button_state, has_changed);
	}

	static const struct {
		uint32_t mask;
		zb_uint8_t ep;
	} buttons[] = {
		{ BUTTON1_MSK, BUTTON1_EP },
		{ BUTTON2_MSK, BUTTON2_EP },
	};

	for (size_t i = 0; i < ARRAY_SIZE(buttons); i++) {
		if (!(has_changed & buttons[i].mask)) {
			continue;
		}

		if (button_state & buttons[i].mask) {
			/* Pressed: wake up network rejoin if it gave up. */
			user_input_indicate();
			continue;
		}

		/* Released. Factory reset is on button 1 only. */
		if (buttons[i].mask == BUTTON1_MSK && was_factory_reset_done()) {
			LOG_INF("Factory reset done - release ignored");
			continue;
		}

		ZB_ERROR_CHECK(zb_buf_get_out_delayed_ext(send_toggle, buttons[i].ep, 0));

		/* Re-measure battery shortly after the radio burst. */
		k_work_reschedule(&battery_work, K_SECONDS(2));
	}
}

/* ------------------------------------------------------------------------ */
/* Zigbee                                                                    */
/* ------------------------------------------------------------------------ */

static void on_network_up(void)
{
	fast_poll_start(FAST_POLL_JOIN_MS);

	/* Report battery right away. */
	k_work_reschedule(&battery_work, K_SECONDS(1));
}

void zboss_signal_handler(zb_bufid_t bufid)
{
	zb_zdo_app_signal_hdr_t *sig_hdr = NULL;
	zb_zdo_app_signal_type_t sig = zb_get_app_signal(bufid, &sig_hdr);
	zb_ret_t status = ZB_GET_APP_SIGNAL_STATUS(bufid);

	ZB_ERROR_CHECK(zigbee_default_signal_handler(bufid));

	switch (sig) {
	case ZB_BDB_SIGNAL_DEVICE_REBOOT:
	case ZB_BDB_SIGNAL_STEERING:
		if (status == RET_OK) {
			LOG_INF("Joined network (PAN 0x%04x, short 0x%04x)",
				ZB_PIBCACHE_PAN_ID(), ZB_PIBCACHE_NETWORK_ADDRESS());
			on_network_up();
		}
		break;
	default:
		break;
	}

	network_led_update();

	if (bufid) {
		zb_buf_free(bufid);
	}
}

static void app_clusters_attr_init(void)
{
	dev_ctx.basic_attr.zcl_version = ZB_ZCL_VERSION;
	dev_ctx.basic_attr.app_version = 1;
	dev_ctx.basic_attr.stack_version = 0;
	dev_ctx.basic_attr.hw_version = 1;
	dev_ctx.basic_attr.power_source = ZB_ZCL_BASIC_POWER_SOURCE_BATTERY;
	dev_ctx.basic_attr.ph_env = ZB_ZCL_BASIC_ENV_UNSPECIFIED;

	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic_attr.mf_name, BASIC_MANUF_NAME,
			      ZB_ZCL_STRING_CONST_SIZE(BASIC_MANUF_NAME));
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic_attr.model_id, BASIC_MODEL_ID,
			      ZB_ZCL_STRING_CONST_SIZE(BASIC_MODEL_ID));
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic_attr.date_code, BASIC_DATE_CODE,
			      ZB_ZCL_STRING_CONST_SIZE(BASIC_DATE_CODE));
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic_attr.sw_ver, BASIC_SW_VER,
			      ZB_ZCL_STRING_CONST_SIZE(BASIC_SW_VER));

	dev_ctx.identify_attr.identify_time = ZB_ZCL_IDENTIFY_IDENTIFY_TIME_DEFAULT_VALUE;

	dev_ctx.power_attr.voltage = ZB_ZCL_POWER_CONFIG_BATTERY_VOLTAGE_INVALID;
	dev_ctx.power_attr.percentage = 0xFF; /* unknown until first measurement */
	dev_ctx.power_attr.size = BATTERY_SIZE;
	dev_ctx.power_attr.quantity = BATTERY_QUANTITY;
	dev_ctx.power_attr.rated_voltage = BATTERY_RATED_100MV;
}

/* Put the 2 MB QSPI flash (unused) into deep power-down. */
static void qspi_flash_power_down(void)
{
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(p25q16h)) && defined(CONFIG_PM_DEVICE)
	const struct device *flash = DEVICE_DT_GET(DT_NODELABEL(p25q16h));

	if (device_is_ready(flash)) {
		int err = pm_device_action_run(flash, PM_DEVICE_ACTION_SUSPEND);

		if (err && err != -EALREADY) {
			LOG_WRN("QSPI flash suspend failed (%d)", err);
		}
	}
#endif
}

int main(void)
{
	int err;

	LOG_INF("Zigbee button starting");

	qspi_flash_power_down();

	err = dk_buttons_init(button_handler);
	if (err) {
		LOG_ERR("Buttons init failed (%d)", err);
	}
	err = dk_leds_init();
	if (err) {
		LOG_ERR("LEDs init failed (%d)", err);
	}
	register_factory_reset_button(BUTTON1_MSK);

	err = battery_init();
	if (err) {
		LOG_ERR("Battery ADC init failed (%d)", err);
	}

	zigbee_erase_persistent_storage(ZB_FALSE);
	zb_set_ed_timeout(ED_AGING_TIMEOUT_64MIN);
	zb_set_keepalive_timeout(ZB_MILLISECONDS_TO_BEACON_INTERVAL(60000));
	zigbee_configure_sleepy_behavior(true);

	if (IS_ENABLED(CONFIG_RAM_POWER_DOWN_LIBRARY)) {
		power_down_unused_ram();
	}

	ZB_AF_REGISTER_DEVICE_CTX(&button_ctx);
	app_clusters_attr_init();
	ZB_AF_SET_IDENTIFY_NOTIFICATION_HANDLER(BUTTON1_EP, identify_cb);

	/* First battery measurement; repeats every CONFIG_ZB_BUTTON_BATTERY_PERIOD_MIN. */
	k_work_schedule(&battery_work, K_SECONDS(2));

	network_led_update();
	zigbee_enable();

	LOG_INF("Zigbee button started");

	return 0;
}
