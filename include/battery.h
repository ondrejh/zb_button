#ifndef BATTERY_H
#define BATTERY_H

#include <stdint.h>

/** Initialize the battery ADC channel (VDD or VBAT divider). Returns 0 on success. */
int battery_init(void);

/** Measure the battery. Returns voltage in mV, or a negative errno on failure. */
int battery_read_mv(void);

/** Map battery voltage [mV] to 0..100 %. */
uint8_t battery_mv_to_percent(int mv);

#endif /* BATTERY_H */
