// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_advertising.h"

#include <string.h>

namespace dash {

BleAdvertisingData::BleAdvertisingData() : length_(0) {
  memset(data_, 0, sizeof(data_));
}

void BleAdvertisingData::Clear() {
  length_ = 0;
  memset(data_, 0, sizeof(data_));
}

bool BleAdvertisingData::Append(uint8_t type, const void* data, uint8_t len) {
  const uint16_t needed = static_cast<uint16_t>(len) + 2;
  if (static_cast<uint16_t>(length_) + needed > kMaxLength) {
    return false;
  }

  data_[length_] = static_cast<uint8_t>(len + 1);
  data_[length_ + 1] = type;
  if (len != 0) {
    memcpy(&data_[length_ + 2], data, len);
  }
  length_ = static_cast<uint8_t>(length_ + needed);
  return true;
}

bool BleAdvertisingData::AddFlags(uint8_t flags) {
  return Append(kTypeFlags, &flags, 1);
}

bool BleAdvertisingData::AddLocalName(const char* name, bool complete) {
  if (name == nullptr) {
    return false;
  }
  const size_t full_len = strlen(name);
  if (full_len == 0 || length_ + 2 >= kMaxLength) {
    return false;
  }
  const uint8_t available = static_cast<uint8_t>(kMaxLength - length_ - 2);
  const uint8_t len =
      full_len > available ? available : static_cast<uint8_t>(full_len);
  const bool fits_complete = complete && full_len <= available;
  return Append(fits_complete ? kTypeCompleteLocalName : kTypeShortLocalName,
                name, len);
}

bool BleAdvertisingData::AddAppearance(uint16_t appearance) {
  uint8_t bytes[2] = {static_cast<uint8_t>(appearance & 0xFF),
                      static_cast<uint8_t>((appearance >> 8) & 0xFF)};
  return Append(kTypeAppearance, bytes, sizeof(bytes));
}

bool BleAdvertisingData::AddServiceUuid16(uint16_t uuid) {
  uint8_t bytes[2] = {static_cast<uint8_t>(uuid & 0xFF),
                      static_cast<uint8_t>((uuid >> 8) & 0xFF)};
  return Append(kTypeServiceUuid16Complete, bytes, sizeof(bytes));
}

bool BleAdvertisingData::AddManufacturerData(const void* data, uint8_t len) {
  if (data == nullptr || len == 0) {
    return false;
  }
  return Append(kTypeManufacturerData, data, len);
}

}  // namespace dash
