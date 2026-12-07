/**
 * Wokwi Custom Chip: clock_driver
 * Models the hardware driver stage for CLOCKFINALV2.ino:
 *   - High-side: 2x 74HC138 (3-to-8 decoders) + 16x BC557 PNP (+5V Common Anode)
 *   - Low-side:  ULN2003 (A..G) + BC547 NPN (DP) active-LOW segment sinks
 */
#include "wokwi-api.h"
#include <stdlib.h>

typedef struct {
  pin_t addr[4];
  pin_t seg_in[8];
  pin_t seg_out[8];
  pin_t dig[16];
} chip_state_t;

static void update_outputs(chip_state_t *chip) {
  // Decode 4-bit digit address (PB2..PB5 -> DIG0..DIG15)
  uint8_t active_dig = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (pin_read(chip->addr[i])) {
      active_dig |= (1 << i);
    }
  }
  for (uint8_t d = 0; d < 16; d++) {
    pin_write(chip->dig[d], (d == active_dig) ? HIGH : LOW);
  }

  // Invert active-HIGH MCU segment outputs (ULN2003 + BC547 low-side sink)
  for (uint8_t s = 0; s < 8; s++) {
    pin_write(chip->seg_out[s], pin_read(chip->seg_in[s]) ? LOW : HIGH);
  }
}

static void on_pin_change(void *user_data, pin_t pin, uint32_t value) {
  (void)pin;
  (void)value;
  update_outputs((chip_state_t *)user_data);
}

void chip_init(void) {
  chip_state_t *chip = (chip_state_t *)malloc(sizeof(chip_state_t));

  const char *addr_names[4] = {"A0", "A1", "A2", "A3"};
  const char *in_names[8]   = {"IN_A", "IN_B", "IN_C", "IN_D", "IN_E", "IN_F", "IN_G", "IN_DP"};
  const char *out_names[8]  = {"OUT_A", "OUT_B", "OUT_C", "OUT_D", "OUT_E", "OUT_F", "OUT_G", "OUT_DP"};
  const char *dig_names[16] = {
    "DIG0", "DIG1", "DIG2", "DIG3", "DIG4", "DIG5", "DIG6", "DIG7",
    "DIG8", "DIG9", "DIG10", "DIG11", "DIG12", "DIG13", "DIG14", "DIG15"
  };

  const pin_watch_config_t watch_cfg = {
    .edge = BOTH,
    .pin_change = on_pin_change,
    .user_data = chip
  };

  for (uint8_t i = 0; i < 4; i++) {
    chip->addr[i] = pin_init(addr_names[i], INPUT);
    pin_watch(chip->addr[i], &watch_cfg);
  }
  for (uint8_t s = 0; s < 8; s++) {
    chip->seg_in[s] = pin_init(in_names[s], INPUT);
    pin_watch(chip->seg_in[s], &watch_cfg);
    chip->seg_out[s] = pin_init(out_names[s], OUTPUT_HIGH);
  }
  for (uint8_t d = 0; d < 16; d++) {
    chip->dig[d] = pin_init(dig_names[d], OUTPUT_LOW);
  }

  update_outputs(chip);
}
