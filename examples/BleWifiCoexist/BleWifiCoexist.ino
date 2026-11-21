// DashNet example: WiFi and BLE on the same NINA module.
//
// 1. Starts BLE advertising.
// 2. Runs a WiFi scan while BLE advertising is enabled.
// 3. Stops advertising, runs a BLE scan, then advertises again.
//
// This exercises the shared NINA SPI protocol with both stacks enabled.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . \
//     examples/BleWifiCoexist

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

void PrintBleAddress(const uint8_t* address) {
  for (uint8_t i = 0; i < 6; ++i) {
    if (address[i] < 0x10) {
      Serial.print('0');
    }
    Serial.print(address[i], HEX);
    if (i != 5) {
      Serial.print(':');
    }
  }
  Serial.println();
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

  uint8_t address[6] = {0};
  if (ble.Address(address)) {
    Serial.print(F("BLE address: "));
    PrintBleAddress(address);
  }
  ble.SetLocalName("DashCoexist");
  if (!ble.Advertise()) {
    Serial.println(F("BLE advertise failed"));
    return;
  }
  Serial.println(F("BLE advertising"));

  dash::ScanEntry networks[10];
  const int wifi_count = net.Scan(networks, 10);
  if (wifi_count < 0) {
    Serial.println(F("WiFi scan failed"));
  } else {
    Serial.print(F("WiFi scan while advertising: "));
    Serial.print(wifi_count);
    Serial.println(F(" network(s)"));
    for (int i = 0; i < wifi_count; ++i) {
      Serial.print(F("  "));
      Serial.print(networks[i].rssi);
      Serial.print(F(" dBm  "));
      Serial.println(networks[i].ssid);
    }
  }

  ble.StopAdvertising();
  const int ble_count = ble.Scan(4000);
  Serial.print(F("BLE scan after WiFi: "));
  Serial.println(ble_count);
  for (uint8_t i = 0; i < ble.ScanResultCount(); ++i) {
    const dash::BleScanResult& result = ble.ScanResultAt(i);
    char ble_address[18];
    result.address.ToString(ble_address, sizeof(ble_address));
    Serial.print(F("  "));
    Serial.print(ble_address);
    Serial.print(F("  rssi "));
    Serial.print(result.rssi);
    Serial.print(F(" dBm  "));
    Serial.println(result.name[0] == '\0' ? "(no name)" : result.name);
  }

  if (!ble.Advertise()) {
    Serial.println(F("BLE re-advertise failed"));
    return;
  }
  Serial.println(F("BLE advertising again"));
}

void loop() {
  ble.Poll();
  delay(100);
}
