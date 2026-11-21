// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_uuid.h"

#include <string.h>

namespace dash {
namespace {

int HexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

bool ParseHex(const char* text, uint8_t* out, size_t out_len) {
  for (size_t i = 0; i < out_len; ++i) {
    const int high = HexValue(text[i * 2]);
    const int low = HexValue(text[i * 2 + 1]);
    if (high < 0 || low < 0) {
      return false;
    }
    out[i] = static_cast<uint8_t>((high << 4) | low);
  }
  return true;
}

bool IsBluetoothBase(const uint8_t value[16]) {
  static const uint8_t kBaseTail[12] = {0x00, 0x00, 0x10, 0x00, 0x80, 0x00,
                                        0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};
  return value[0] == 0 && value[1] == 0 &&
         memcmp(&value[4], kBaseTail, sizeof(kBaseTail)) == 0;
}

}  // namespace

BleUuid BleUuid::From16(uint16_t value) {
  BleUuid uuid;
  uuid.valid_ = true;
  uuid.is_16bit_ = true;
  uuid.value16_ = value;
  static const uint8_t kBase[16] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                    0x10, 0x00, 0x80, 0x00, 0x00, 0x80,
                                    0x5F, 0x9B, 0x34, 0xFB};
  memcpy(uuid.value128_, kBase, sizeof(kBase));
  uuid.value128_[2] = static_cast<uint8_t>((value >> 8) & 0xFF);
  uuid.value128_[3] = static_cast<uint8_t>(value & 0xFF);
  return uuid;
}

BleUuid BleUuid::From128(const uint8_t canonical[16]) {
  BleUuid uuid;
  uuid.valid_ = true;
  uuid.is_16bit_ = false;
  uuid.value16_ = 0;
  memcpy(uuid.value128_, canonical, 16);
  if (IsBluetoothBase(canonical)) {
    uuid.is_16bit_ = true;
    uuid.value16_ = static_cast<uint16_t>(
        (static_cast<uint16_t>(canonical[2]) << 8) | canonical[3]);
  }
  return uuid;
}

BleUuid BleUuid::FromWire(const uint8_t* data, uint8_t len) {
  if (data == nullptr) {
    return BleUuid();
  }
  if (len == 2) {
    return From16(
        static_cast<uint16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8)));
  }
  if (len == 16) {
    uint8_t canonical[16];
    for (uint8_t i = 0; i < 16; ++i) {
      canonical[i] = data[15 - i];
    }
    return From128(canonical);
  }
  return BleUuid();
}

BleUuid BleUuid::FromString(const char* text) {
  if (text == nullptr) {
    return BleUuid();
  }

  // Skip a leading "0x" if present.
  if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    text += 2;
  }

  size_t length = strlen(text);
  if (length == 4) {
    uint8_t bytes[2];
    if (!ParseHex(text, bytes, 2)) {
      return BleUuid();
    }
    return From16(static_cast<uint16_t>((static_cast<uint16_t>(bytes[0]) << 8) |
                                        bytes[1]));
  }

  if (length == 32 || length == 36) {
    char compact[33];
    size_t pos = 0;
    for (size_t i = 0; i < length && pos < 32; ++i) {
      if (text[i] == '-') {
        continue;
      }
      compact[pos++] = text[i];
    }
    if (pos != 32) {
      return BleUuid();
    }
    compact[32] = '\0';
    uint8_t canonical[16];
    if (!ParseHex(compact, canonical, 16)) {
      return BleUuid();
    }
    return From128(canonical);
  }

  return BleUuid();
}

uint8_t BleUuid::ToWire(uint8_t* out, uint8_t cap) const {
  if (!valid_ || out == nullptr) {
    return 0;
  }
  if (is_16bit_) {
    if (cap < 2) {
      return 0;
    }
    out[0] = static_cast<uint8_t>(value16_ & 0xFF);
    out[1] = static_cast<uint8_t>((value16_ >> 8) & 0xFF);
    return 2;
  }
  if (cap < 16) {
    return 0;
  }
  for (uint8_t i = 0; i < 16; ++i) {
    out[i] = value128_[15 - i];
  }
  return 16;
}

bool BleUuid::Equals(const BleUuid& other) const {
  if (!valid_ || !other.valid_) {
    return false;
  }
  if (is_16bit_ && other.is_16bit_) {
    return value16_ == other.value16_;
  }
  return memcmp(value128_, other.value128_, sizeof(value128_)) == 0;
}

size_t BleUuid::ToString(char* out, size_t cap) const {
  if (!valid_ || out == nullptr) {
    if (out != nullptr && cap > 0) {
      out[0] = '\0';
    }
    return 0;
  }

  const char* hex = "0123456789abcdef";
  if (is_16bit_) {
    if (cap < 5) {
      out[0] = '\0';
      return 0;
    }
    out[0] = hex[(value16_ >> 12) & 0x0F];
    out[1] = hex[(value16_ >> 8) & 0x0F];
    out[2] = hex[(value16_ >> 4) & 0x0F];
    out[3] = hex[value16_ & 0x0F];
    out[4] = '\0';
    return 4;
  }

  if (cap < 37) {
    out[0] = '\0';
    return 0;
  }
  size_t pos = 0;
  for (uint8_t i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      out[pos++] = '-';
    }
    out[pos++] = hex[(value128_[i] >> 4) & 0x0F];
    out[pos++] = hex[value128_[i] & 0x0F];
  }
  out[pos] = '\0';
  return pos;
}

}  // namespace dash
