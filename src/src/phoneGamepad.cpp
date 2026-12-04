#if defined PHONE_APP

#include "phoneGamepad.h"

PhoneInput BP32;

// Protocol of the Dabble app ------------------------------------------------------------------------------------
// Frame: 0xFF, module, function, number of arguments, length & data of each argument, 0x00
// See: https://github.com/STEMpedia/DabbleESP32

static const uint8_t MODULE_APP = 0, MODULE_GAMEPAD = 1;
static const uint8_t BOARD_REQUEST = 3;
static const uint8_t BOARD_ANSWER[] = {0xFF, MODULE_APP, BOARD_REQUEST, 1, 4, 6, 1, 5, 1, 0x00}; // 6 = ESP32, library 1.5.1

// Written by the Bluetooth task, read by the main loop: mode, keys & direction in one value
static volatile uint32_t gamepadData = 0;
static volatile bool phoneConnected = false;

// Returns true, if the app wants to know which board this is
static bool receiveByte(uint8_t data)
{
  static uint8_t frame[8];
  static uint8_t count = 0;

  if (count == 0 && data != 0xFF)
    return false;
  frame[count++] = data;

  if (count >= 4 && frame[1] == MODULE_APP)
  {
    count = 0;
    return frame[2] == BOARD_REQUEST;
  }
  if (count >= 2 && frame[1] > MODULE_GAMEPAD) // Other pages of the app are not used
    count = 0;
  if (count == 8)
  {
    if (frame[3] == 1 && frame[4] == 2 && frame[7] == 0x00)
      gamepadData = frame[2] << 16 | frame[5] << 8 | frame[6];
    count = 0;
  }
  return false;
}

// Bluetooth LE --------------------------------------------------------------------------------------------

#include <BLE2902.h>
#include <BLEDevice.h>

static const char *BLUETOOTH_NAME = "RC Car";
static BLECharacteristic *transmit;

class ServerCallbacks : public BLEServerCallbacks
{
  void onConnect(BLEServer *server, esp_ble_gatts_cb_param_t *param) override
  {
    // 15 - 30 ms interval. The car has to stop quickly, if the phone is out of range: 2 s is the minimum for iPhones
    server->updateConnParams(param->connect.remote_bda, 12, 24, 0, 200);
    gamepadData = 0;
    phoneConnected = true;
  }
  void onDisconnect(BLEServer *server) override
  {
    phoneConnected = false;
    gamepadData = 0;
    BLEDevice::startAdvertising();
  }
};

class ReceiveCallbacks : public BLECharacteristicCallbacks
{
  void onWrite(BLECharacteristic *receive) override
  {
    for (uint8_t b : receive->getValue())
    {
      if (receiveByte(b))
      {
        transmit->setValue((uint8_t *)BOARD_ANSWER, sizeof(BOARD_ANSWER));
        transmit->notify();
      }
    }
  }
};

static void inputBegin()
{
  BLEDevice::init(BLUETOOTH_NAME);
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  BLEService *service = server->createService("6E400001-B5A3-F393-E0A9-E50E24DCCA9E");
  transmit = service->createCharacteristic("6E400003-B5A3-F393-E0A9-E50E24DCCA9E", BLECharacteristic::PROPERTY_NOTIFY);
  transmit->addDescriptor(new BLE2902());
  BLECharacteristic *receive = service->createCharacteristic("6E400002-B5A3-F393-E0A9-E50E24DCCA9E",
                                                             BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  receive->setCallbacks(new ReceiveCallbacks());
  service->start();
  BLEDevice::startAdvertising();
  Serial.printf("Open the \"Dabble\" app on your phone and connect to \"%s\"\n", BLUETOOTH_NAME);
}

void PhoneInput::setup(PadCallback onConnect, PadCallback onDisconnect)
{
  _onConnect = onConnect;
  _onDisconnect = onDisconnect;
  inputBegin();
}

void PhoneInput::update()
{
  const bool connected = phoneConnected;
  if (connected)
  {
    const uint32_t data = gamepadData;
    if (data)
      _pad.set(data >> 16, data >> 8, data);
    else
      _pad.release();
  }
  if (connected != _connected)
  {
    _connected = connected;
    _pad.release();
    connected ? _onConnect(&_pad) : _onDisconnect(&_pad);
  }
}

#endif
