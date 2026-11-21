// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_transport.h"

namespace dash {
namespace {

uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint16_t ReadBe16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

}  // namespace

bool BleTransport::ReadStatus(nina::Opcode opcode, uint8_t& status,
                              uint32_t timeout_ms) {
  Result r = frame_.RunCommand(opcode, 0, timeout_ms);
  if (r != Result::kOk) {
    return false;
  }
  r = frame_.BeginReply(opcode, timeout_ms);
  if (r != Result::kOk) {
    return false;
  }

  uint8_t len = 0;
  r = frame_.ReadParam8(&status, 1, &len);
  if (r != Result::kOk || len != 1) {
    frame_.Abort();
    return false;
  }
  return frame_.FinishReply() == Result::kOk;
}

bool BleTransport::Begin(uint32_t timeout_ms) {
  uint8_t status = 0xFF;
  if (!ReadStatus(nina::Opcode::kBleBegin, status, timeout_ms)) {
    return false;
  }
  // esp_err_t: zero is success. The WiFi status convention (0x01) does not
  // apply here.
  return status == 0;
}

bool BleTransport::End(uint32_t timeout_ms) {
  uint8_t status = 0;
  // The firmware answers 1 here, but the transaction succeeding is what
  // matters: stopping an already stopped controller is harmless.
  return ReadStatus(nina::Opcode::kBleEnd, status, timeout_ms);
}

int BleTransport::Available(uint32_t timeout_ms) {
  Result r = frame_.RunCommand(nina::Opcode::kBleAvailable, 0, timeout_ms);
  if (r != Result::kOk) {
    return -1;
  }
  r = frame_.BeginReply(nina::Opcode::kBleAvailable, timeout_ms);
  if (r != Result::kOk) {
    return -1;
  }

  uint8_t buffer[2] = {0, 0};
  uint8_t len = 0;
  r = frame_.ReadParam8(buffer, sizeof(buffer), &len);
  if (r != Result::kOk || len != 2) {
    frame_.Abort();
    return -1;
  }
  if (frame_.FinishReply() != Result::kOk) {
    return -1;
  }
  return ReadBe16(buffer);
}

int BleTransport::Read(void* out, uint16_t max_len, uint32_t timeout_ms) {
  if (out == nullptr || max_len == 0) {
    return 0;
  }

  Result r = frame_.BeginCommand(nina::Opcode::kBleRead, 1, timeout_ms);
  if (r != Result::kOk) {
    return -1;
  }

  // The read request is unusual: the opcode has the 0x40 bit set, but the
  // size parameter is still an 8-bit-length parameter carrying a little
  // endian uint16.
  uint8_t size[2] = {static_cast<uint8_t>(max_len & 0xFF),
                     static_cast<uint8_t>((max_len >> 8) & 0xFF)};
  frame_.PutParam8(size, sizeof(size));

  if (frame_.FinishCommand(timeout_ms) != Result::kOk) {
    return -1;
  }
  if (frame_.BeginReply(nina::Opcode::kBleRead, timeout_ms) != Result::kOk) {
    return -1;
  }

  uint16_t len = 0;
  r = frame_.ReadParam16(out, max_len, &len);
  if (r != Result::kOk) {
    frame_.Abort();
    return -1;
  }
  if (frame_.FinishReply() != Result::kOk) {
    return -1;
  }
  return len;
}

bool BleTransport::Write(const void* data, uint16_t len, uint32_t timeout_ms) {
  last_write_step_ = 0;
  if (data == nullptr || len == 0) {
    last_write_step_ = 1;
    return false;
  }

  Result r = frame_.BeginCommand(nina::Opcode::kBleWrite, 1, timeout_ms);
  if (r != Result::kOk) {
    last_write_step_ = 2;
    return false;
  }
  frame_.PutBuffer16(data, len);
  if (frame_.FinishCommand(timeout_ms) != Result::kOk) {
    last_write_step_ = 3;
    return false;
  }
  if (frame_.BeginReply(nina::Opcode::kBleWrite, timeout_ms) != Result::kOk) {
    last_write_step_ = 4;
    return false;
  }

  uint8_t buffer[2] = {0, 0};
  uint8_t reply_len = 0;
  r = frame_.ReadParam8(buffer, sizeof(buffer), &reply_len);
  if (r != Result::kOk || reply_len != 2) {
    frame_.Abort();
    last_write_step_ = 5;
    return false;
  }
  if (frame_.FinishReply() != Result::kOk) {
    last_write_step_ = 6;
    return false;
  }

  // The firmware echoes the number of bytes it handed to the controller.
  if (ReadLe16(buffer) != len) {
    last_write_step_ = 7;
    return false;
  }
  return true;
}

}  // namespace dash
