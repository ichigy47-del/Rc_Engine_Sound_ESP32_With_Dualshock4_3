#pragma once

/* BLUETOOTH GAMEPAD BUTTONS (DualShock 3 & 4) ***************************************************************************
 *
 * Select the button you want for each function. The easiest way is the "Remote" page of the configurator.
 * Available buttons:
 * PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L3, PAD_R3, PAD_SHARE, PAD_OPTIONS,
 * PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_NONE (function not used)
 *
 * Steering is always on the left stick, throttle on R2 and brake / reverse on L2
 */

#define GAMEPAD_HORN PAD_CROSS          // Horn
#define GAMEPAD_SIREN PAD_CIRCLE        // Siren
#define GAMEPAD_BLUE_LIGHT PAD_SQUARE   // Blue light on / off
#define GAMEPAD_BEACON PAD_TRIANGLE     // Rotating beacon on / off (hold)
#define GAMEPAD_HIGH_BEAM PAD_UP        // Headlight flasher, hold: high beam on / off
#define GAMEPAD_VOLUME PAD_DOWN         // Next volume step (hold while standing, jake brake while driving)
#define GAMEPAD_LIGHTS PAD_RIGHT        // Next light state (hold, not used with automatic lights)
#define GAMEPAD_ENGINE PAD_LEFT         // Engine on / off (hold, not used with automatic engine)
#define GAMEPAD_HAZARDS PAD_SHARE       // Hazards on / off
#define GAMEPAD_MODE1 PAD_OPTIONS       // Mode 1 on / off (low / high range)
#define GAMEPAD_MODE2 PAD_R3            // Mode 2 on / off (trailer coupler)
#define GAMEPAD_GEAR_UP PAD_R1          // Gear up (not used with automatic transmission)
#define GAMEPAD_GEAR_DOWN PAD_L1        // Gear down (not used with automatic transmission)
