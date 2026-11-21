// DashNet example: scan for BLE peripherals.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library .
//   examples/BleScan

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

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
  Serial.print(count);
  Serial.println(F(" device(s):"));
  for (uint8_t i = 0; i < ble.ScanResultCount(); ++i) {
    const dash::BleScanResult& result = ble.ScanResultAt(i);
    char address[18];
    result.address.ToString(address, sizeof(address));
    Serial.print(F("  "));
    Serial.print(address);
    Serial.print(F("  type "));
    Serial.print(result.address_type);
    Serial.print(F("  rssi "));
    Serial.print(result.rssi);
    Serial.print(F(" dBm  "));
    if (result.connectable) {
      Serial.print(F("connectable  "));
    }
    Serial.print(result.name[0] == '\0' ? "(no name)" : result.name);
    for (uint8_t u = 0; u < result.service_uuid_count; ++u) {
      Serial.print(F("  uuid 0x"));
      Serial.print(result.service_uuids[u], HEX);
    }
    Serial.println();
  }
}

void loop() {}
