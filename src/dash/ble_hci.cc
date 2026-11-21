// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_hci.h"

#include <string.h>

namespace dash {
namespace {

// Events the host wants to receive. The LE meta event is bit 61; the other
// bits cover disconnection and encryption changes.
constexpr uint64_t kEventMask = 0x3FFFFFFFFFFFFFFFULL;
constexpr uint64_t kLeEventMask = 0x00000000000003FFULL;

void PutLe16(uint8_t* out, uint16_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFF);
  out[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

void PutLe64(uint8_t* out, uint64_t value) {
  for (uint8_t i = 0; i < 8; ++i) {
    out[i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
  }
}

uint16_t GetLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

}  // namespace

bool BleHci::Begin(uint32_t timeout_ms) {
  error_ = nullptr;
  rx_len_ = 0;
  command_pending_ = false;
  command_done_ = false;
  status_ = 0xFF;

  if (!transport_.Begin(timeout_ms)) {
    error_ = "BLE controller start failed (NINA firmware 3.0.0+ required)";
    return false;
  }
  if (!Reset(timeout_ms)) {
    error_ = "HCI reset failed";
    return false;
  }
  if (!ReadLocalVersion(info_, timeout_ms)) {
    error_ = "HCI read local version failed";
    return false;
  }
  if (!SetEventMask(kEventMask, timeout_ms)) {
    error_ = "HCI set event mask failed";
    return false;
  }
  if (!SetLeEventMask(kLeEventMask, timeout_ms)) {
    error_ = "HCI set LE event mask failed";
    return false;
  }
  if (!ReadBdAddr(address_, timeout_ms)) {
    error_ = "HCI read BD_ADDR failed";
    return false;
  }

  uint16_t packet_length = 0;
  uint8_t packet_count = 0;
  if (!ReadLeBufferSize(packet_length, packet_count, timeout_ms)) {
    error_ = "HCI read LE buffer size failed";
    return false;
  }
  info_.acl_packet_length = packet_length;
  info_.acl_packet_count = packet_count;
  return true;
}

void BleHci::End() {
  transport_.End();
  rx_len_ = 0;
  command_pending_ = false;
  command_done_ = false;
  status_ = 0xFF;
}

bool BleHci::Reset(uint32_t timeout_ms) {
  return SendCommand(kOpcodeReset, nullptr, 0, timeout_ms);
}

bool BleHci::ReadLocalVersion(BleControllerInfo& out, uint32_t timeout_ms) {
  if (!SendCommand(kOpcodeReadLocalVersion, nullptr, 0, timeout_ms)) {
    return false;
  }
  if (response_len_ < 8) {
    error_ = "short HCI local version reply";
    return false;
  }
  out.hci_version = response_[0];
  out.hci_revision = GetLe16(&response_[1]);
  out.lmp_version = response_[3];
  out.manufacturer = GetLe16(&response_[4]);
  out.lmp_subversion = GetLe16(&response_[6]);
  return true;
}

bool BleHci::ReadBdAddr(BleAddress& out, uint32_t timeout_ms) {
  if (!SendCommand(kOpcodeReadBdAddr, nullptr, 0, timeout_ms)) {
    return false;
  }
  if (response_len_ < 6) {
    error_ = "short HCI BD_ADDR reply";
    return false;
  }
  out = BleAddress::FromHci(response_);
  return true;
}

bool BleHci::SetEventMask(uint64_t mask, uint32_t timeout_ms) {
  uint8_t params[8];
  PutLe64(params, mask);
  return SendCommand(kOpcodeSetEventMask, params, sizeof(params), timeout_ms);
}

bool BleHci::SetLeEventMask(uint64_t mask, uint32_t timeout_ms) {
  uint8_t params[8];
  PutLe64(params, mask);
  return SendCommand(kOpcodeLeSetEventMask, params, sizeof(params), timeout_ms);
}

bool BleHci::ReadLeBufferSize(uint16_t& packet_length, uint8_t& packet_count,
                              uint32_t timeout_ms) {
  if (!SendCommand(kOpcodeLeReadBufferSize, nullptr, 0, timeout_ms)) {
    return false;
  }
  if (response_len_ < 3) {
    error_ = "short HCI LE buffer size reply";
    return false;
  }
  packet_length = GetLe16(response_);
  packet_count = response_[2];
  return true;
}

bool BleHci::LeSetAdvertisingParameters(uint16_t min_interval,
                                        uint16_t max_interval, uint8_t type,
                                        uint8_t own_address_type,
                                        uint8_t channel_map,
                                        uint8_t filter_policy,
                                        uint32_t timeout_ms) {
  uint8_t params[15];
  memset(params, 0, sizeof(params));
  PutLe16(&params[0], min_interval);
  PutLe16(&params[2], max_interval);
  params[4] = type;
  params[5] = own_address_type;
  params[6] = 0;  // peer address type: public
  // params[7..12]: peer address, all zero (unused for undirected advertising)
  params[13] = channel_map;
  params[14] = filter_policy;
  return SendCommand(kOpcodeLeSetAdvertisingParameters, params, sizeof(params),
                     timeout_ms);
}

bool BleHci::LeSetAdvertisingData(const uint8_t* data, uint8_t len,
                                  uint32_t timeout_ms) {
  if (len > 31 || (len != 0 && data == nullptr)) {
    return false;
  }
  uint8_t params[32];
  memset(params, 0, sizeof(params));
  params[0] = len;
  if (len != 0) {
    memcpy(&params[1], data, len);
  }
  return SendCommand(kOpcodeLeSetAdvertisingData, params, sizeof(params),
                     timeout_ms);
}

bool BleHci::LeSetScanResponseData(const uint8_t* data, uint8_t len,
                                   uint32_t timeout_ms) {
  if (len > 31 || (len != 0 && data == nullptr)) {
    return false;
  }
  uint8_t params[32];
  memset(params, 0, sizeof(params));
  params[0] = len;
  if (len != 0) {
    memcpy(&params[1], data, len);
  }
  return SendCommand(kOpcodeLeSetScanResponseData, params, sizeof(params),
                     timeout_ms);
}

bool BleHci::LeSetAdvertiseEnable(bool enable, uint32_t timeout_ms) {
  const uint8_t value = enable ? 1 : 0;
  return SendCommand(kOpcodeLeSetAdvertiseEnable, &value, 1, timeout_ms);
}

bool BleHci::LeSetScanParameters(uint8_t scan_type, uint16_t interval,
                                 uint16_t window, uint8_t own_address_type,
                                 uint8_t filter_policy, uint32_t timeout_ms) {
  uint8_t params[7];
  params[0] = scan_type;
  PutLe16(&params[1], interval);
  PutLe16(&params[3], window);
  params[5] = own_address_type;
  params[6] = filter_policy;
  return SendCommand(kOpcodeLeSetScanParameters, params, sizeof(params),
                     timeout_ms);
}

bool BleHci::LeSetScanEnable(bool enable, bool filter_duplicates,
                             uint32_t timeout_ms) {
  const uint8_t params[2] = {static_cast<uint8_t>(enable ? 1 : 0),
                             static_cast<uint8_t>(filter_duplicates ? 1 : 0)};
  return SendCommand(kOpcodeLeSetScanEnable, params, sizeof(params),
                     timeout_ms);
}

bool BleHci::LeCreateConnection(uint16_t scan_interval, uint16_t scan_window,
                                uint8_t filter_policy,
                                uint8_t peer_address_type,
                                const uint8_t peer_address[6],
                                uint8_t own_address_type, uint16_t min_interval,
                                uint16_t max_interval, uint16_t latency,
                                uint16_t supervision_timeout, uint16_t min_ce,
                                uint16_t max_ce, uint32_t timeout_ms) {
  if (peer_address == nullptr) {
    return false;
  }
  uint8_t params[25];
  PutLe16(&params[0], scan_interval);
  PutLe16(&params[2], scan_window);
  params[4] = filter_policy;
  params[5] = peer_address_type;
  memcpy(&params[6], peer_address, 6);
  params[12] = own_address_type;
  PutLe16(&params[13], min_interval);
  PutLe16(&params[15], max_interval);
  PutLe16(&params[17], latency);
  PutLe16(&params[19], supervision_timeout);
  PutLe16(&params[21], min_ce);
  PutLe16(&params[23], max_ce);
  // The controller acknowledges this command with Command Status; the result
  // arrives as an LE Connection Complete event.
  return SendCommand(kOpcodeLeCreateConnection, params, sizeof(params),
                     timeout_ms, false);
}

bool BleHci::LeCreateConnectionCancel(uint32_t timeout_ms) {
  return SendCommand(kOpcodeLeCreateConnectionCancel, nullptr, 0, timeout_ms);
}

bool BleHci::SendCommand(uint16_t opcode, const void* params, uint8_t param_len,
                         uint32_t timeout_ms, bool wait_for_complete) {
  if (command_pending_) {
    error_ = "HCI command already in flight";
    return false;
  }
  if (param_len != 0 && params == nullptr) {
    error_ = "missing HCI command parameters";
    return false;
  }

  tx_[0] = kPacketCommand;
  PutLe16(&tx_[1], opcode);
  tx_[3] = param_len;
  if (param_len != 0) {
    memcpy(&tx_[4], params, param_len);
  }

  command_pending_ = true;
  command_done_ = false;
  wait_for_complete_ = wait_for_complete;
  pending_opcode_ = opcode;
  status_ = 0xFF;
  response_len_ = 0;

  if (!transport_.Write(tx_, static_cast<uint16_t>(4 + param_len))) {
    command_pending_ = false;
    error_ = "HCI command write failed";
    return false;
  }

  const uint32_t start = Millis();
  for (;;) {
    const int progress = ProcessOnce();
    if (progress < 0) {
      command_pending_ = false;
      return false;
    }
    if (command_done_) {
      break;
    }
    if (static_cast<uint32_t>(Millis() - start) >= timeout_ms) {
      command_pending_ = false;
      error_ = "HCI command timeout";
      return false;
    }
    transport_.Link().DelayMs(1);
  }

  command_pending_ = false;
  if (status_ != 0) {
    error_ = "HCI command failed";
    return false;
  }
  return true;
}

bool BleHci::SendAcl(uint16_t handle, uint8_t pb_flag, const void* data,
                     uint16_t len, uint32_t timeout_ms) {
  if (data == nullptr || len == 0 || len > kMaxAclPayload) {
    return false;
  }

  const uint16_t handle_word = static_cast<uint16_t>(
      (handle & 0x0FFF) | ((static_cast<uint16_t>(pb_flag) & 0x03) << 12));
  tx_[0] = kPacketAcl;
  PutLe16(&tx_[1], handle_word);
  PutLe16(&tx_[3], len);
  memcpy(&tx_[5], data, len);

  if (!transport_.Write(tx_, static_cast<uint16_t>(5 + len))) {
    error_ = "HCI ACL write failed";
    return false;
  }
  (void)timeout_ms;
  return true;
}

void BleHci::Poll(uint32_t timeout_ms) {
  const uint32_t start = Millis();
  for (;;) {
    const int progress = ProcessOnce();
    if (progress < 0) {
      return;
    }
    if (timeout_ms == 0) {
      if (progress == 0) {
        return;
      }
      continue;
    }
    if (static_cast<uint32_t>(Millis() - start) >= timeout_ms) {
      return;
    }
    if (progress == 0) {
      transport_.Link().DelayMs(1);
    }
  }
}

bool BleHci::Pump() { return ProcessOnce() > 0; }

int BleHci::ReadIntoBuffer(uint16_t want) {
  if (rx_len_ >= kRxCapacity || want <= rx_len_) {
    return 0;
  }
  const int available = transport_.Available();
  if (available < 0) {
    error_ = "BLE transport read failed";
    return -1;
  }
  if (available == 0) {
    return 0;
  }

  uint16_t remaining = static_cast<uint16_t>(want - rx_len_);
  uint16_t space = static_cast<uint16_t>(kRxCapacity - rx_len_);
  if (remaining > space) {
    remaining = space;
  }
  if (static_cast<uint16_t>(available) < remaining) {
    remaining = static_cast<uint16_t>(available);
  }
  if (remaining == 0) {
    return 0;
  }

  const int read = transport_.Read(&rx_[rx_len_], remaining);
  if (read < 0) {
    error_ = "BLE transport read failed";
    return -1;
  }
  if (read == 0) {
    return 0;
  }
  rx_len_ = static_cast<uint16_t>(rx_len_ + read);
  return read;
}

int BleHci::ProcessOnce() {
  for (;;) {
    if (rx_len_ == 0) {
      const int read = ReadIntoBuffer(3);
      if (read <= 0) {
        return read;
      }
    }

    const uint8_t type = rx_[0];
    uint16_t needed = 0;

    if (type == kPacketEvent) {
      if (rx_len_ < 3) {
        const int read = ReadIntoBuffer(3);
        if (read <= 0) {
          return read;
        }
        continue;
      }
      needed = static_cast<uint16_t>(3 + rx_[2]);
    } else if (type == kPacketAcl) {
      if (rx_len_ < 5) {
        const int read = ReadIntoBuffer(5);
        if (read <= 0) {
          return read;
        }
        continue;
      }
      needed = static_cast<uint16_t>(
          5 + (rx_[3] | (static_cast<uint16_t>(rx_[4]) << 8)));
    } else {
      // Unknown byte: resynchronise one byte at a time.
      memmove(rx_, &rx_[1], static_cast<size_t>(rx_len_ - 1));
      --rx_len_;
      continue;
    }

    if (needed > kRxCapacity) {
      rx_len_ = 0;
      error_ = "HCI packet too large";
      return -1;
    }
    if (rx_len_ < needed) {
      const int read = ReadIntoBuffer(needed);
      if (read <= 0) {
        return read;
      }
      continue;
    }

    if (type == kPacketEvent) {
      DispatchEvent(&rx_[1]);
    } else {
      DispatchAcl(rx_);
    }

    const uint16_t remaining = static_cast<uint16_t>(rx_len_ - needed);
    if (remaining != 0) {
      memmove(rx_, &rx_[needed], remaining);
    }
    rx_len_ = remaining;
    return 1;
  }
}

void BleHci::DispatchEvent(const uint8_t* packet) {
  const uint8_t event = packet[0];
  const uint8_t len = packet[1];
  const uint8_t* params = &packet[2];

  if (event == kEventCommandComplete) {
    if (len < 4) {
      return;
    }
    const uint16_t opcode = GetLe16(&params[1]);
    const uint8_t status = params[3];
    if (command_pending_ && opcode == pending_opcode_) {
      status_ = status;
      const uint8_t reply_len = static_cast<uint8_t>(len - 4);
      response_len_ = reply_len;
      if (reply_len != 0) {
        memcpy(response_, &params[4], reply_len);
      }
      command_done_ = true;
    }
    return;
  }

  if (event == kEventCommandStatus) {
    if (len < 4) {
      return;
    }
    const uint8_t status = params[0];
    const uint16_t opcode = GetLe16(&params[2]);
    if (command_pending_ && opcode == pending_opcode_) {
      status_ = status;
      if (status != 0 || !wait_for_complete_) {
        command_done_ = true;
      }
    }
    return;
  }

  if (event_handler_ != nullptr) {
    event_handler_(event_context_, event, params, len);
  }
}

void BleHci::DispatchAcl(const uint8_t* packet) {
  const uint16_t handle_word = GetLe16(&packet[1]);
  const uint16_t handle = static_cast<uint16_t>(handle_word & 0x0FFF);
  const uint8_t pb_flag = static_cast<uint8_t>((handle_word >> 12) & 0x03);
  const uint16_t len = GetLe16(&packet[3]);

  if (acl_handler_ != nullptr) {
    acl_handler_(acl_context_, handle, pb_flag, &packet[5], len);
  }
}

}  // namespace dash
