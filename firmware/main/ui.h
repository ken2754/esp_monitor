#pragma once

#include <stdint.h>
#include "telemetry.h"

void ui_render_waiting(uint32_t now_ms, uint8_t active_view);
void ui_render_view(uint8_t view, const telemetry_t *t, const history_t *hist);
