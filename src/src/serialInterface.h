
#include <Arduino.h>
#include <Preferences.h>

//
// =======================================================================================================
// LIVE SETTINGS (adjustable via USB, using the configurator)
// =======================================================================================================
//
// Commands: "?" = show all settings, "=name value" = change a setting, "w" = save, "d" = back to defaults & restart
// They are saved in the EEPROM, if ENABLE_WIRELESS is defined (shared with the configuration website), otherwise in "Preferences"

// name (max. 15 characters), variable, min, max (never more than 32 settings!)
#define LIVE_SETTINGS(X)                                  \
  X("steerLeft", CH1L, 800, 2200)                         \
  X("steerCenter", CH1C, 1300, 1700)                      \
  X("steerRight", CH1R, 800, 2200)                        \
  X("gearServo1", CH2L, 800, 2200)                        \
  X("gearServo2", CH2C, 800, 2200)                        \
  X("gearServo3", CH2R, 800, 2200)                        \
  X("couplerLocked", CH4L, 1000, 2000)                    \
  X("couplerOpen", CH4R, 1000, 2000)                      \
  X("escSpan", escPulseSpan, 500, 1200)                   \
  X("escPunch", escTakeoffPunch, 0, 150)                  \
  X("escReverse", escReversePlus, 0, 220)                 \
  X("crawlerRamp", crawlerEscRampTime, 0, 20)             \
  X("acceleration", globalAccelerationPercentage, 100, 200) \
  X("brakeMargin", brakeMargin, 0, 20)                    \
  X("motorFrequency", RZ7886_FREQUENCY, 200, 1000)        \
  X("dragBrake", RZ7886_DRAGBRAKE_DUTY, 0, 100)           \
  X("sideLight", sideLightsBrightness, 50, 255)           \
  X("rearLight", rearlightDimmedBrightness, 30, 255)      \
  X("reverseLight", reversingLightBrightness, 50, 255)    \
  X("fogLight", fogLightBrightness, 100, 255)             \
  X("cabLight", cabLightsBrightness, 50, 255)             \
  X("rearParking", rearlightParkingBrightness, 0, 5)      \
  X("headParking", headlightParkingBrightness, 0, 5)      \
  X("xenon", xenonLights, 0, 1)                           \
  X("ledIndicators", ledIndicators, 0, 1)                 \
  X("swapIndicators", swap_L_R_indicators, 0, 1)          \
  X("sidemarkers", indicatorsAsSidemarkers, 0, 1)         \
  X("fullBeam", separateFullBeam, 0, 1)                   \
  X("flashingBlue", flashingBlueLight, 0, 1)

static uint32_t changedSettings = 0; // One bit per setting

void loadLiveSettings()
{
#if not defined ENABLE_WIRELESS
  Preferences prefs;
  if (!prefs.begin("live", true))
    return; // Nothing saved yet
#define X(name, var, low, high) var = constrain(prefs.getInt(name, var), low, high);
  LIVE_SETTINGS(X)
#undef X
  prefs.end();
#endif
}

void saveLiveSettings()
{
#if defined ENABLE_WIRELESS
  eepromWrite();
#else
  Preferences prefs;
  prefs.begin("live", false);
  uint8_t i = 0;
#define X(name, var, low, high)        \
  if (changedSettings & (1UL << i++)) \
    prefs.putInt(name, var);
  LIVE_SETTINGS(X)
#undef X
  prefs.end();
#endif
  changedSettings = 0;
  Serial.println("#SAVED");
}

void resetLiveSettings()
{
#if defined ENABLE_WIRELESS
  EEPROM.write(adr_eprom_init, 0); // Defaults are written during next start
  EEPROM.commit();
#else
  Preferences prefs;
  prefs.begin("live", false);
  prefs.clear();
  prefs.end();
#endif
  Serial.println("#RESET");
  delay(100);
  ESP.restart();
}

void printLiveSettings()
{
  Serial.printf("#CFG {\"vehicle\":\"%s\",\"ready\":%i", VEHICLE_NAME, autoZeroDone);
#define X(name, var, low, high) Serial.printf(",\"%s\":[%i,%i,%i]", name, (int)var, low, high);
  LIVE_SETTINGS(X)
#undef X
  Serial.println("}");
}

void changeLiveSetting(const String &dat)
{
  const int space = dat.indexOf(' ');
  const String key = dat.substring(0, space);
  const int value = dat.substring(space + 1).toInt();
  bool found = false;
  uint8_t i = 0;
#define X(name, var, low, high)          \
  if (space > 0 && key == name)          \
  {                                      \
    var = constrain(value, low, high);   \
    changedSettings |= 1UL << i;         \
    found = true;                        \
    Serial.printf("#SET %s %i\n", name, (int)var); \
  }                                      \
  i++;
  LIVE_SETTINGS(X)
#undef X
  if (!found)
  {
    Serial.println("#ERROR unknown setting");
    return;
  }

  if (autoZeroDone)
  {
    if (key.startsWith("esc") || key == "motorFrequency")
      setupMcpwmESC(); // Apply new ESC range
  }
#if not defined PWM_COMMUNICATION
  else
  { // The remote is not connected yet: move the servo to the new position, so it is visible anyway
    if (key.startsWith("steer"))
      mcpwm_set_duty_in_us(MCPWM_UNIT_0, MCPWM_TIMER_0, MCPWM_OPR_A, constrain(value, 800, 2200));
    if (key.startsWith("gearServo"))
      mcpwm_set_duty_in_us(MCPWM_UNIT_0, MCPWM_TIMER_0, MCPWM_OPR_B, constrain(value, 800, 2200));
    if (key.startsWith("coupler"))
      mcpwm_set_duty_in_us(MCPWM_UNIT_0, MCPWM_TIMER_1, MCPWM_OPR_A, constrain(value, 1000, 2000));
  }
#endif
}

//
// =======================================================================================================
// SERIAL INTERFACE
// =======================================================================================================
//

void serialInterface()
{
#ifdef WEMOS_D1_MINI_ESP32 // Only available on this board!

  static bool parseSerial = false;
  String inp;

  // Serial commands availabale in buffer?
  if (Serial.available() > 0)
  {
    // Read command from serial port
    inp = Serial.readStringUntil('\n');
    parseSerial = true;
  }

  if (parseSerial)
  {
    parseSerial = false;
    char cmd = inp[0];             // First sign is the command
    String dat = inp.substring(1); // Second sign upwards is the value
    dat.trim();
    switch (cmd)
    {

    case '?':
      printLiveSettings();
      break;

    case '=':
      changeLiveSetting(dat);
      break;

    case 'w':
      saveLiveSettings();
      break;

    case 'd':
      resetLiveSettings();
      break;

    case 'p':
      escPulseSpan = constrain(dat.toInt(), 500, 1200);
      Serial.printf("ESC pulse span: %i \n", escPulseSpan);
      eepromWrite();
      delay(1000);
      ESP.restart();
      break;

    case 't':
      escTakeoffPunch = constrain(dat.toInt(), 0, 150);
      Serial.printf("ESC takeoff punch: %i \n", escTakeoffPunch);
      eepromWrite();
      delay(1000);
      ESP.restart();
      break;

    default:
      Serial.println("Invalid command! Valid commands are: (p700 = ESC pulse span 500 - 1200, t50 = ESC takeoff punch 0 - 150)");
      break;
    }
  }
#endif
}