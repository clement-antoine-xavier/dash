// DashNet example: BLE controlled LED.
//
// Advertises a custom service (FFE0) with one read/write characteristic
// (FFE1). Writing 1 turns the built-in LED on; writing 0 turns it off.
//
// Compile with:
//   arduino-cli compile -b arduino:samd:mkrwifi1010 --library . examples/BleLed

#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

dash::BleService led_service("FFE0");
dash::BleCharacteristic led_characteristic(
    "FFE1", dash::BleProperty::kRead | dash::BleProperty::kWrite, 1);

void OnLedWritten(void* /*context*/, dash::BleCharacteristic& characteristic) {
  if (characteristic.ValueLength() == 1) {
    digitalWrite(LED_BUILTIN, characteristic.Value()[0] ? HIGH : LOW);
    Serial.print(F("led: "));
    Serial.println(characteristic.Value()[0] ? 1 : 0);
  }
}

void setup() {
  Serial.begin(115200);
  const uint32_t wait_start = millis();
  while (!Serial && (millis() - wait_start) < 3000) {
  }

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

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

  const uint8_t initial = 0;
  led_characteristic.SetValue(&initial, sizeof(initial));
  led_characteristic.SetEventHandler(dash::BleEvent::kWritten, OnLedWritten);
  led_service.AddCharacteristic(led_characteristic);
  if (!ble.AddService(led_service)) {
    Serial.println(F("GATT service registration failed"));
    return;
  }

  ble.SetLocalName("DashLed");
  if (!ble.Advertise()) {
    Serial.print(F("advertise failed: "));
    Serial.println(ble.LastError() == nullptr ? "unknown" : ble.LastError());
    return;
  }
  Serial.println(
      F("advertising as DashLed (service FFE0, characteristic FFE1)"));
}

void loop() {
  ble.Poll();
  delay(100);
}
