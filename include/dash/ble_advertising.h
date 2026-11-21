// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// Bounded builder for the 31-byte advertising payload.

#ifndef DASHNET_DASH_BLE_ADVERTISING_H_
#define DASHNET_DASH_BLE_ADVERTISING_H_

#include <stdint.h>

namespace dash {

// Builds the AD structures that fit in one LE advertising packet. The buffer
// is fixed, so no allocation is needed and overflow is reported instead of
// silently truncating whole structures.
class BleAdvertisingData {
 public:
  static constexpr uint8_t kMaxLength = 31;

  // AD types used by the builder.
  static constexpr uint8_t kTypeFlags = 0x01;
  static constexpr uint8_t kTypeServiceUuid16Complete = 0x03;
  static constexpr uint8_t kTypeShortLocalName = 0x08;
  static constexpr uint8_t kTypeCompleteLocalName = 0x09;
  static constexpr uint8_t kTypeAppearance = 0x19;
  static constexpr uint8_t kTypeManufacturerData = 0xFF;

  BleAdvertisingData();

  void Clear();
  bool IsEmpty() const { return length_ == 0; }

  bool AddFlags(uint8_t flags = 0x06);
  bool AddLocalName(const char* name, bool complete = true);
  bool AddAppearance(uint16_t appearance);
  bool AddServiceUuid16(uint16_t uuid);
  bool AddManufacturerData(const void* data, uint8_t len);

  const uint8_t* Data() const { return data_; }
  uint8_t Length() const { return length_; }

 private:
  bool Append(uint8_t type, const void* data, uint8_t len);

  uint8_t data_[kMaxLength];
  uint8_t length_;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_ADVERTISING_H_
