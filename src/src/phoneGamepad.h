#pragma once

/* PHONE INPUT (app "Dabble", page "Gamepad", for Android & iPhone) *********************************************
 *
 * This file replaces the Bluepad32 library: the phone looks like a DualShock for "bluetoothGamepad.cpp".
 * Used by the "phone" environment: the app connects to the ESP32 via Bluetooth
 *
 * Joystick: up = throttle, down = brake / reverse, left & right = steering
 */

#include <Arduino.h>

// Same values as in Bluepad32
enum
{
  BUTTON_A = 0x01, // Cross
  BUTTON_B = 0x02, // Circle
  BUTTON_X = 0x04, // Square
  BUTTON_Y = 0x08, // Triangle
  BUTTON_SHOULDER_L = 0x10,
  BUTTON_SHOULDER_R = 0x20,
  BUTTON_THUMB_L = 0x100,
  BUTTON_THUMB_R = 0x200,
  MISC_BUTTON_SELECT = 0x02,
  MISC_BUTTON_START = 0x04,
  DPAD_UP = 0x01,
  DPAD_DOWN = 0x02,
  DPAD_RIGHT = 0x04,
  DPAD_LEFT = 0x08
};

class PhonePad
{
public:
  uint16_t buttons() { return _buttons; }
  uint8_t miscButtons() { return _miscButtons; }
  uint8_t dpad() { return 0; } // The app has either arrows or a joystick, both are used for driving
  int32_t axisX() { return _x * 508; }
  int32_t axisRX() { return 0; }
  int32_t axisRY() { return 0; }
  int32_t throttle() { return _y > 0 ? _y * 1020 : 0; }
  int32_t brake() { return _y < 0 ? -_y * 1020 : 0; }
  bool hasData() { return true; } // The app only sends changes, the connection itself is watched instead
  bool isGamepad() { return true; }
  String getModelName() { return "Phone"; }
  void disconnect() {}

  void release()
  {
    _buttons = _miscButtons = 0;
    _x = _y = 0;
  }

  // Data of the gamepad page. Mode: 1 = arrows, 2 = joystick, 3 = tilting the phone
  void set(uint8_t mode, uint8_t keys, uint8_t direction)
  {
    _buttons = (keys & 0x10 ? BUTTON_A : 0) | (keys & 0x08 ? BUTTON_B : 0) | (keys & 0x20 ? BUTTON_X : 0) | (keys & 0x04 ? BUTTON_Y : 0);
    _miscButtons = (keys & 0x02 ? MISC_BUTTON_SELECT : 0) | (keys & 0x01 ? MISC_BUTTON_START : 0);

    if (mode == 1)
    {
      move(!!(direction & 0x08) - !!(direction & 0x04), !!(direction & 0x01) - !!(direction & 0x02));
      return;
    }
    const float angle = (direction >> 3) * 15 * DEG_TO_RAD;
    const float radius = (direction & 0x07) / 7.0;
    // Circle to square, so full throttle and full steering are possible at the same time
    const float scale = radius / max(fabsf(cosf(angle)), fabsf(sinf(angle)));
    move(cosf(angle) * scale, sinf(angle) * scale);
  }

  void move(float x, float y) // -1.0 to 1.0
  {
    _x = x;
    _y = y;
  }

private:
  uint16_t _buttons = 0;
  uint8_t _miscButtons = 0;
  float _x = 0, _y = 0;
};

typedef PhonePad *ControllerPtr;
typedef void (*PadCallback)(ControllerPtr);

class PhoneInput
{
public:
  void setup(PadCallback onConnect, PadCallback onDisconnect);
  void update();
  void enableNewBluetoothConnections(bool) {}

private:
  PadCallback _onConnect, _onDisconnect;
  PhonePad _pad;
  bool _connected = false;
};

extern PhoneInput BP32;
