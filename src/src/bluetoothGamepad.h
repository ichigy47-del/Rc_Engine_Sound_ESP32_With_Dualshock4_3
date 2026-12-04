#pragma once

/* BLUETOOTH GAMEPAD INPUT (DualShock 4 / DualShock 3, using Bluepad32) *****************************************
 *
 * Build & upload the "bluetooth" environment in platformio.ini to use it. No receiver is required.
 *
 * Pairing:
 *  - DualShock 4: hold SHARE + PS until the light bar flashes quickly
 *  - DualShock 3: write the Bluetooth address shown in the serial monitor to the gamepad via USB once
 *    (sixaxispairer tool), then press PS
 *
 * Controls:
 *  R2 / L2            throttle / brake & reverse        CH3
 *  Left stick X       steering                          CH1
 *  Right stick X      indicators (if AUTO_INDICATORS is not defined)           CH6
 *  Right stick Y      dump bed                          CH7
 *  Buttons            see "11_Gamepad.h"
 */

#include <stdint.h>

void gamepadBegin();

// Updates ch[1] - ch[16] (1000 - 2000 microseconds). Returns false, if there is no live gamepad signal (failsafe!)
bool gamepadRead(uint16_t *ch);
