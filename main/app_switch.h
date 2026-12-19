#pragma once
#include <stdbool.h>
/* Both games live in flash side by side (ota_0 = Doom, ota_1 = Turbo Horizon).
 * app_switch_other() makes the other one the boot app and restarts. */
bool app_switch_available(void);
void app_switch_other(void);
