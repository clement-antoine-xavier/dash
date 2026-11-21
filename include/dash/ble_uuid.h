// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// 16-bit and 128-bit Bluetooth UUIDs.

#ifndef DASHNET_DASH_BLE_UUID_H_
#define DASHNET_DASH_BLE_UUID_H_

#include <stddef.h>
#include <stdint.h>

namespace dash {

// Stores a 16-bit UUID or a 128-bit UUID in canonical (big-endian) order.
// ToWire() converts to the little-endian representation used by ATT.
class BleUuid {
 public:
  BleUuid() : valid_(false), is_16bit_(false), value16_(0) {
    for (uint8_t i = 0; i < 16; ++i) {
      value128_[i] = 0;
    }
  }

  static BleUuid From16(uint16_t value);
  static BleUuid From128(const uint8_t canonical[16]);
  // data is 2 bytes (16-bit, little endian) or 16 bytes (128-bit, little
  // endian) as carried by ATT.
  static BleUuid FromWire(const uint8_t* data, uint8_t len);
  // Accepts "180F", "0000180F", or the canonical
  // "0000180f-0000-1000-8000-00805f9b34fb" form.
  static BleUuid FromString(const char* text);

  bool IsValid() const { return valid_; }
  bool Is16Bit() const { return is_16bit_; }
  uint16_t Value16() const { return value16_; }
  const uint8_t* Value128() const { return value128_; }

  uint8_t WireLength() const { return is_16bit_ ? 2 : 16; }
  uint8_t ToWire(uint8_t* out, uint8_t cap) const;

  bool Equals(const BleUuid& other) const;
  bool operator==(const BleUuid& other) const { return Equals(other); }
  bool operator!=(const BleUuid& other) const { return !Equals(other); }

  // "180F" or "0000180f-0000-1000-8000-00805f9b34fb".
  size_t ToString(char* out, size_t cap) const;

 private:
  bool valid_;
  bool is_16bit_;
  uint16_t value16_;
  uint8_t value128_[16];
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_UUID_H_
