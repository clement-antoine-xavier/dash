// DashNet example: explore a nearby BLE peripheral.
//
// Connects to the first connectable device found, discovers its services and
// characteristics, and reads every readable characteristic.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . \
//     examples/BlePeripheralExplorer

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

void PrintUuid(const dash::BleUuid& uuid) {
  char text[37];
  uuid.ToString(text, sizeof(text));
  Serial.print(text);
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
  const dash::BleScanResult* fallback = nullptr;
  for (uint8_t i = 0; i < ble.ScanResultCount(); ++i) {
    const dash::BleScanResult& result = ble.ScanResultAt(i);
    if (!result.connectable) {
      continue;
    }
    if (fallback == nullptr) {
      fallback = &result;
    }
    // Prefer a public-address peripheral; phones usually use random addresses.
    if (result.address_type == 0) {
      target = &result;
      break;
    }
  }
  if (target == nullptr) {
    target = fallback;
  }
  if (target == nullptr) {
    Serial.println(F("no connectable device found"));
    return;
  }

  char address[18];
  target->address.ToString(address, sizeof(address));
  Serial.print(F("connecting to "));
  Serial.print(address);
  if (target->name[0] != '\0') {
    Serial.print(F(" ("));
    Serial.print(target->name);
    Serial.print(F(")"));
  }
  Serial.println();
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

  Serial.print(F("mtu "));
  Serial.println(ble.GattClient().Mtu());
  for (uint8_t s = 0; s < ble.GattClient().ServiceCount(); ++s) {
    const dash::BleRemoteService& service = ble.GattClient().ServiceAt(s);
    Serial.print(F("service "));
    PrintUuid(service.uuid);
    Serial.print(F("  handles "));
    Serial.print(service.start_handle);
    Serial.print('-');
    Serial.println(service.end_handle);
  }

  for (uint8_t i = 0; i < ble.GattClient().CharacteristicCount(); ++i) {
    dash::BleRemoteCharacteristic* characteristic =
        ble.GattClient().CharacteristicAt(i);
    Serial.print(F("  characteristic "));
    PrintUuid(characteristic->uuid);
    Serial.print(F("  properties 0x"));
    Serial.print(characteristic->properties, HEX);
    Serial.print(F("  value handle "));
    Serial.println(characteristic->value_handle);

    if ((characteristic->properties &
         static_cast<uint8_t>(dash::BleProperty::kRead)) == 0) {
      continue;
    }
    if (!ble.GattClient().Read(*characteristic)) {
      Serial.println(F("    read failed"));
      continue;
    }
    Serial.print(F("    value "));
    for (uint16_t v = 0; v < characteristic->value_len; ++v) {
      if (characteristic->value[v] < 0x10) {
        Serial.print('0');
      }
      Serial.print(characteristic->value[v], HEX);
    }
    Serial.println();
  }

  ble.Disconnect();
  Serial.println(F("disconnected"));
}

void loop() {}
