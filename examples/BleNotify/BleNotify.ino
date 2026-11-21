// DashNet example: BLE notifications.
//
// Advertises service FFE0 with a readable/notifying characteristic FFE2. The
// value is a 32-bit counter incremented once per second.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . \
//     examples/BleNotify

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

dash::BleService counter_service("FFE0");
dash::BleCharacteristic counter_characteristic(
    "FFE2", dash::BleProperty::kRead | dash::BleProperty::kNotify, 4);

uint32_t counter = 0;
uint32_t last_update = 0;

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
    return;
  }

  uint8_t initial[4] = {0, 0, 0, 0};
  counter_characteristic.SetValue(initial, sizeof(initial));
  counter_service.AddCharacteristic(counter_characteristic);
  if (!ble.AddService(counter_service)) {
    Serial.println(F("GATT service registration failed"));
    return;
  }

  ble.SetLocalName("DashNotify");
  if (!ble.Advertise()) {
    Serial.print(F("advertise failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    return;
  }
  Serial.println(F("advertising as DashNotify (notify characteristic FFE2)"));
}

void loop() {
  ble.Poll();

  const uint32_t now = millis();
  if (now - last_update >= 1000) {
    last_update = now;
    ++counter;
    uint8_t value[4] = {static_cast<uint8_t>(counter & 0xFF),
                        static_cast<uint8_t>((counter >> 8) & 0xFF),
                        static_cast<uint8_t>((counter >> 16) & 0xFF),
                        static_cast<uint8_t>((counter >> 24) & 0xFF)};
    counter_characteristic.SetValue(value, sizeof(value));
    counter_characteristic.Notify();
  }
  delay(10);
}
