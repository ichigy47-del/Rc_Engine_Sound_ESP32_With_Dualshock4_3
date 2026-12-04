#if defined BLUETOOTH_COMMUNICATION

#include <Arduino.h>
#if defined PHONE_APP
#include "phoneGamepad.h" // Phone app instead of a DualShock
#else
#include <Bluepad32.h>
#endif
#include "bluetoothGamepad.h"
#include "../11_Gamepad.h" // Button assignment

// All buttons in one value: bit 0 - 15 = buttons, 16 - 23 = misc buttons, 24 - 31 = D-pad
static const uint32_t PAD_NONE = 0;
static const uint32_t PAD_CROSS = BUTTON_A;
static const uint32_t PAD_CIRCLE = BUTTON_B;
static const uint32_t PAD_SQUARE = BUTTON_X;
static const uint32_t PAD_TRIANGLE = BUTTON_Y;
static const uint32_t PAD_L1 = BUTTON_SHOULDER_L;
static const uint32_t PAD_R1 = BUTTON_SHOULDER_R;
static const uint32_t PAD_L3 = BUTTON_THUMB_L;
static const uint32_t PAD_R3 = BUTTON_THUMB_R;
static const uint32_t PAD_SHARE = (uint32_t)MISC_BUTTON_SELECT << 16;
static const uint32_t PAD_OPTIONS = (uint32_t)MISC_BUTTON_START << 16;
static const uint32_t PAD_UP = (uint32_t)DPAD_UP << 24;
static const uint32_t PAD_DOWN = (uint32_t)DPAD_DOWN << 24;
static const uint32_t PAD_LEFT = (uint32_t)DPAD_LEFT << 24;
static const uint32_t PAD_RIGHT = (uint32_t)DPAD_RIGHT << 24;

// A lost Bluetooth link may be reported many seconds late, so we are watching the age of the last report instead
static const uint32_t FAILSAFE_TIMEOUT = 300; // ms
static const int32_t STICK_DEADZONE = 24;     // of 512
static const int32_t TRIGGER_DEADZONE = 30;   // of 1023

static ControllerPtr pad = nullptr;
static bool reportReceived = false;
static uint32_t lastReportMillis = 0;
static bool throttleArmed = false; // Throttle is locked after (re)connecting, until both triggers were released
static uint32_t heldButtons = 0;

static void onConnect(ControllerPtr controller)
{
  if (pad != nullptr)
  {
    controller->disconnect(); // Only one gamepad is allowed to control the vehicle
    return;
  }
  pad = controller;
  reportReceived = false;
  throttleArmed = false;
  heldButtons = UINT32_MAX;                 // Ignore buttons, which are still pressed from pairing
  BP32.enableNewBluetoothConnections(false); // Searching would disturb the active connection
  Serial.printf("Gamepad connected: %s\n", controller->getModelName().c_str());
}

static void onDisconnect(ControllerPtr controller)
{
  if (controller != pad)
    return;
  pad = nullptr;
  BP32.enableNewBluetoothConnections(true);
  Serial.printf("Gamepad disconnected!\n");
}

// Stick position (-512 to 511) to microseconds
static uint16_t stickMicros(int32_t value)
{
  if (abs(value) < STICK_DEADZONE)
    return 1500;
  return constrain(1500 + value * 500 / 508, 1000, 2000); // 508 = full stick of DualShock 3 & 4
}

static void readControls(uint16_t *ch)
{
  static uint16_t gear = 1500;
  static bool blueLight = false, mode1On = false, mode2On = false, hazardsOn = false;

  const uint32_t buttons = pad->buttons() | ((uint32_t)pad->miscButtons() << 16) | ((uint32_t)pad->dpad() << 24);

  // Newly pressed buttons
  const uint32_t pressed = buttons & ~heldButtons;
  heldButtons = buttons;

  if ((pressed & GAMEPAD_GEAR_UP) && gear < 2000)
    gear += 500;
  if ((pressed & GAMEPAD_GEAR_DOWN) && gear > 1000)
    gear -= 500;
  if (pressed & GAMEPAD_BLUE_LIGHT)
    blueLight = !blueLight;
  if (pressed & GAMEPAD_MODE2)
    mode2On = !mode2On;
  if (pressed & GAMEPAD_MODE1)
    mode1On = !mode1On;
  if (pressed & GAMEPAD_HAZARDS)
    hazardsOn = !hazardsOn;

  // Throttle
  int32_t throttle = pad->throttle() - pad->brake();
  if (pad->throttle() < TRIGGER_DEADZONE && pad->brake() < TRIGGER_DEADZONE)
    throttleArmed = true;
  if (!throttleArmed || abs(throttle) < TRIGGER_DEADZONE)
    throttle = 0;

  ch[1] = stickMicros(pad->axisX());
  ch[2] = gear;
  ch[3] = constrain(1500 + throttle * 500 / 1020, 1000, 2000); // 1020 = fully pressed trigger

  // Horn, siren & blue light (pulse widths see triggerHorn() )
  if (buttons & GAMEPAD_HORN)
    ch[4] = 2000;
  else if (buttons & GAMEPAD_SIREN)
    ch[4] = 1000;
  else
    ch[4] = blueLight ? 1200 : 1500;

  // FUNCTION_R & FUNCTION_L (pulse widths see rcTriggerRead() )
  if (buttons & GAMEPAD_HIGH_BEAM)
    ch[5] = 1000;
  else if (buttons & GAMEPAD_VOLUME)
    ch[5] = 2000;
  else if (buttons & GAMEPAD_LIGHTS)
    ch[5] = 1150;
  else if (buttons & GAMEPAD_ENGINE)
    ch[5] = 1850;
  else
    ch[5] = 1500;

  if (buttons & GAMEPAD_BEACON)
    ch[6] = 1750;
  else if (pad->axisRX() > 300)
    ch[6] = 2000;
  else if (pad->axisRX() < -300)
    ch[6] = 1000;
  else
    ch[6] = 1500;

  ch[7] = stickMicros(-pad->axisRY());
  ch[8] = mode1On ? 2000 : 1000;
  ch[9] = mode2On ? 2000 : 1000;
  ch[10] = 1500;
  ch[11] = hazardsOn ? 2000 : 1000;
  for (uint8_t i = 12; i <= 16; i++)
    ch[i] = 1500;
}

void gamepadBegin()
{
  BP32.setup(&onConnect, &onDisconnect);
#if not defined PHONE_APP
  BP32.enableVirtualDevice(false); // Don't use the DualShock 4 touchpad as a mouse

  const uint8_t *addr = BP32.localBdAddress();
  Serial.printf("Bluetooth address (required for DualShock 3 pairing): %02X:%02X:%02X:%02X:%02X:%02X\n",
                addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
#endif
}

bool gamepadRead(uint16_t *ch)
{
  BP32.update();

  if (pad != nullptr && pad->hasData() && pad->isGamepad())
  {
    reportReceived = true;
    lastReportMillis = millis();
    readControls(ch);
  }

  if (pad != nullptr && reportReceived && millis() - lastReportMillis < FAILSAFE_TIMEOUT)
    return true;

  // Signal lost: throttle and all momentary functions to neutral
  throttleArmed = false;
  for (uint8_t i = 3; i <= 7; i++)
    ch[i] = 1500;
  return false;
}

#endif
