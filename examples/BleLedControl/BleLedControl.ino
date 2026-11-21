// DashNet example: connect to a BLE peripheral and control its LED.
//
// Scans for a device advertising service FFE0, connects, discovers FFE0/FFE1,
// writes 1 and reads the value back. Use it with a peripheral exposing the
// same service/characteristic as examples/BleLed.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . \
//     examples/BleLedControl

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

bool HasService(const dash::BleScanResult& result, uint16_t uuid) {
  for (uint8_t i = 0; i < result.service_uuid_count; ++i) {
    if (result.service_uuids[i] == uuid) {
      return true;
    }
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  const uint32_t wait_start = millis();
  while (!Serial && (millis() - wait_start) < 3000) {
  }

  if (!net.Begin()) {
    Serial.println(F("NINA bring-up failed"));
    return;
  }
  if (!ble.Begin()) {
    Serial.print(F("BLE bring-up failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    return;
  }

  const int count = ble.Scan(5000);
  if (count < 0) {
    Serial.println(F("scan failed"));
    return;
  }

  const dash::BleScanResult* target = nullptr;
  for (uint8_t i = 0; i < ble.ScanResultCount(); ++i) {
    const dash::BleScanResult& result = ble.ScanResultAt(i);
    if (HasService(result, 0xFFE0)) {
      target = &result;
      break;
    }
  }
  if (target == nullptr) {
    Serial.println(F("no peripheral with service FFE0 found"));
    return;
  }

  char address[18];
  target->address.ToString(address, sizeof(address));
  Serial.print(F("connecting to "));
  Serial.println(address);
  ble.StopScan();
  if (!ble.Connect(*target)) {
    Serial.print(F("connect failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    return;
  }

  if (!ble.GattClient().Discover()) {
    Serial.println(F("GATT discovery failed"));
    ble.Disconnect();
    return;
  }
  Serial.print(F("connected, mtu "));
  Serial.println(ble.GattClient().Mtu());

  dash::BleRemoteCharacteristic* led =
      ble.GattClient().FindCharacteristic("FFE0", "FFE1");
  if (led == nullptr) {
    Serial.println(F("FFE0/FFE1 not found"));
    ble.Disconnect();
    return;
  }

  const uint8_t on = 1;
  if (!ble.GattClient().Write(*led, &on, 1, true)) {
    Serial.println(F("write failed"));
  } else if (!ble.GattClient().Read(*led)) {
    Serial.println(F("read failed"));
  } else {
    Serial.print(F("wrote 1, read "));
    for (uint16_t i = 0; i < led->value_len; ++i) {
      Serial.print(led->value[i], HEX);
    }
    Serial.println();
  }

  ble.Disconnect();
  Serial.println(F("disconnected"));
}

void loop() {}
