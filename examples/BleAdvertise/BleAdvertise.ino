// DashNet example: advertise as a BLE peripheral.
//
// This is the B2 hardware gate. A phone or another BLE central should see a
// device named "DashNet". The sketch does not expose GATT services yet, so a
// central may connect and then find no services.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . \
//     examples/BleAdvertise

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
  }

  ble.SetLocalName("DashNet");
  if (!ble.Advertise()) {
    Serial.print(F("advertise failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    return;
  }
  Serial.println(F("advertising as DashNet"));
}

void loop() {
  ble.Poll();

  static bool was_connected = false;
  const bool connected = ble.Connected();
  if (connected != was_connected) {
    if (connected) {
      Serial.print(F("connected, central "));
      uint8_t address[6] = {0};
      if (ble.PeerAddress(address)) {
        PrintAddress(address);
      }
    } else {
      Serial.print(F("disconnected, reason 0x"));
      Serial.println(ble.DisconnectReason(), HEX);
    }
    was_connected = connected;
  }

  delay(100);
}
