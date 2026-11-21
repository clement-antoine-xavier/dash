// DashNet example: BLE controller bring-up.
//
// Prints the NINA firmware, the controller's Bluetooth address and the HCI
// information. BLE requires NINA firmware 3.0.0 or newer; this sketch reports
// a clear error on older modules.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library .
//   examples/BleInfo

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

void PrintAddress(const uint8_t* address) {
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

  Serial.print(F("DashNet "));
  Serial.println(dash::Version());

  if (!net.Begin()) {
    Serial.println(F("NINA bring-up failed"));
    return;
  }
  Serial.print(F("firmware "));
  Serial.println(net.FirmwareVersion());

  if (!ble.Begin()) {
    Serial.print(F("BLE bring-up failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    Serial.println(F("BLE requires NINA firmware 3.0.0 or newer"));
    return;
  }

  uint8_t address[6] = {0};
  if (ble.Address(address)) {
    Serial.print(F("ble address: "));
    PrintAddress(address);
  } else {
    Serial.println(F("ble address: read failed"));
  }

  Serial.print(F("hci version: "));
  Serial.println(ble.HciVersion());
  Serial.print(F("manufacturer: 0x"));
  Serial.println(ble.Manufacturer(), HEX);
  Serial.print(F("acl buffer: "));
  Serial.print(ble.AclPacketLength());
  Serial.print(F(" bytes x "));
  Serial.println(ble.AclPacketCount());
}

void loop() {
  ble.Poll();
  delay(1000);
}
