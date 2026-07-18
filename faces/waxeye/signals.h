#ifndef WAXEYE_SIGNALS_H
#define WAXEYE_SIGNALS_H

#include "waxeye.h"

void waxeye_signal_button_click(uint16_t sid, uint32_t nid);
void waxeye_signal_entry_change(uint16_t sid, uint32_t nid);
void waxeye_signal_checkbox_toggle(uint16_t sid, uint32_t nid);
void waxeye_signal_radio_select(uint16_t sid, uint32_t nid);
void waxeye_signal_combobox_select(uint16_t sid, uint32_t nid);
void waxeye_signal_slider_change(uint16_t sid, uint32_t nid);
void waxeye_signal_stepper_change(uint16_t sid, uint32_t nid);

#endif
