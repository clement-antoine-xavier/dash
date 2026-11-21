// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_gatt_client.h"

#include <string.h>

namespace dash {
namespace {

constexpr uint16_t kCidAtt = 0x0004;
constexpr uint8_t kAttErrorResponse = 0x01;
constexpr uint8_t kAttExchangeMtuRequest = 0x02;
constexpr uint8_t kAttExchangeMtuResponse = 0x03;
constexpr uint8_t kAttFindInformationRequest = 0x04;
constexpr uint8_t kAttFindInformationResponse = 0x05;
constexpr uint8_t kAttReadByTypeRequest = 0x08;
constexpr uint8_t kAttReadByTypeResponse = 0x09;
constexpr uint8_t kAttReadRequest = 0x0A;
constexpr uint8_t kAttReadResponse = 0x0B;
constexpr uint8_t kAttReadBlobResponse = 0x0D;
constexpr uint8_t kAttReadByGroupTypeRequest = 0x10;
constexpr uint8_t kAttReadByGroupTypeResponse = 0x11;
constexpr uint8_t kAttWriteRequest = 0x12;
constexpr uint8_t kAttWriteResponse = 0x13;
constexpr uint8_t kAttHandleValueNotification = 0x1B;
constexpr uint8_t kAttHandleValueIndication = 0x1D;
constexpr uint8_t kAttHandleValueConfirmation = 0x1E;
constexpr uint8_t kAttWriteCommand = 0x52;

constexpr uint16_t kUuidPrimaryService = 0x2800;
constexpr uint16_t kUuidCharacteristic = 0x2803;
constexpr uint16_t kUuidCccd = 0x2902;

uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

void WriteLe16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value & 0xFF);
  p[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

bool IsResponseOpcode(uint8_t opcode) {
  return opcode == kAttErrorResponse || opcode == kAttExchangeMtuResponse ||
         opcode == kAttFindInformationResponse ||
         opcode == kAttReadByTypeResponse || opcode == kAttReadResponse ||
         opcode == kAttReadBlobResponse ||
         opcode == kAttReadByGroupTypeResponse || opcode == kAttWriteResponse;
}

}  // namespace

BleGattClient::BleGattClient(BleHci& hci)
    : hci_(hci),
      connected_(false),
      connection_handle_(0),
      att_mtu_(23),
      service_count_(0),
      characteristic_count_(0),
      response_len_(0),
      response_opcode_(0),
      response_ready_(false),
      requests_sent_(0),
      responses_received_(0),
      last_request_opcode_(0),
      l2cap_rx_len_(0),
      l2cap_expected_(0),
      value_handler_(nullptr),
      value_context_(nullptr) {}

void BleGattClient::OnConnect(uint16_t handle) {
  connected_ = true;
  connection_handle_ = handle;
  att_mtu_ = 23;
  response_len_ = 0;
  response_opcode_ = 0;
  response_ready_ = false;
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
  ClearDiscoveries();
}

void BleGattClient::OnDisconnect() {
  connected_ = false;
  connection_handle_ = 0;
  response_ready_ = false;
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
  ClearDiscoveries();
}

void BleGattClient::ClearDiscoveries() {
  service_count_ = 0;
  characteristic_count_ = 0;
}

void BleGattClient::OnAcl(uint16_t handle, uint8_t pb_flag, const uint8_t* data,
                          uint16_t len) {
  if (!connected_ || handle != connection_handle_ || data == nullptr ||
      len == 0) {
    return;
  }
  if (pb_flag == 0x02) {
    l2cap_rx_len_ = 0;
    l2cap_expected_ = 0;
  } else if (l2cap_rx_len_ == 0) {
    return;
  }
  if (static_cast<uint32_t>(l2cap_rx_len_) + len > sizeof(l2cap_rx_)) {
    l2cap_rx_len_ = 0;
    l2cap_expected_ = 0;
    return;
  }
  memcpy(&l2cap_rx_[l2cap_rx_len_], data, len);
  l2cap_rx_len_ = static_cast<uint16_t>(l2cap_rx_len_ + len);

  if (l2cap_rx_len_ < 4) {
    return;
  }
  const uint16_t l2cap_len = ReadLe16(l2cap_rx_);
  if (static_cast<uint32_t>(l2cap_len) + 4 > sizeof(l2cap_rx_)) {
    l2cap_rx_len_ = 0;
    return;
  }
  l2cap_expected_ = static_cast<uint16_t>(l2cap_len + 4);
  if (l2cap_rx_len_ < l2cap_expected_) {
    return;
  }
  if (ReadLe16(&l2cap_rx_[2]) == kCidAtt) {
    HandleAtt(&l2cap_rx_[4], l2cap_len);
  }
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
}

void BleGattClient::SendL2cap(const uint8_t* payload, uint16_t len) {
  if (!connected_ || payload == nullptr || len == 0 ||
      static_cast<uint32_t>(len) + 4 > sizeof(l2cap_tx_)) {
    return;
  }
  WriteLe16(&l2cap_tx_[0], len);
  WriteLe16(&l2cap_tx_[2], kCidAtt);
  memcpy(&l2cap_tx_[4], payload, len);
  const uint16_t total = static_cast<uint16_t>(len + 4);

  uint16_t max_packet = hci_.Info().acl_packet_length;
  if (max_packet < 27) {
    max_packet = 27;
  }
  if (max_packet > 251) {
    max_packet = 251;
  }

  uint16_t offset = 0;
  uint8_t pb_flag = 0x02;
  while (offset < total) {
    uint16_t chunk = static_cast<uint16_t>(total - offset);
    if (chunk > max_packet) {
      chunk = max_packet;
    }
    if (!hci_.SendAcl(connection_handle_, pb_flag, &l2cap_tx_[offset], chunk)) {
      return;
    }
    offset = static_cast<uint16_t>(offset + chunk);
    pb_flag = 0x01;
  }
}

bool BleGattClient::SendRequest(const uint8_t* pdu, uint16_t len,
                                uint8_t expected_opcode, uint32_t timeout_ms) {
  if (!connected_ || pdu == nullptr || len == 0) {
    return false;
  }
  response_ready_ = false;
  response_opcode_ = 0;
  response_len_ = 0;
  last_request_opcode_ = pdu[0];
  ++requests_sent_;
  SendL2cap(pdu, len);

  const uint32_t start = hci_.Transport().Link().Millis();
  while (connected_) {
    if (!hci_.Pump()) {
      hci_.Transport().Link().DelayMs(1);
    }
    if (response_ready_ && (response_opcode_ == expected_opcode ||
                            response_opcode_ == kAttErrorResponse)) {
      return true;
    }
    if (static_cast<uint32_t>(hci_.Transport().Link().Millis() - start) >=
        timeout_ms) {
      return false;
    }
  }
  return false;
}

void BleGattClient::HandleAtt(const uint8_t* pdu, uint16_t len) {
  if (len == 0) {
    return;
  }
  const uint8_t opcode = pdu[0];
  if (opcode == kAttHandleValueNotification ||
      opcode == kAttHandleValueIndication) {
    if (len < 3) {
      return;
    }
    const uint16_t handle = ReadLe16(&pdu[1]);
    for (uint8_t i = 0; i < characteristic_count_; ++i) {
      BleRemoteCharacteristic& characteristic = characteristics_[i];
      if (characteristic.value_handle != handle) {
        continue;
      }
      uint16_t value_len = static_cast<uint16_t>(len - 3);
      if (value_len > kBleMaxValueLength) {
        value_len = kBleMaxValueLength;
      }
      memcpy(characteristic.value, &pdu[3], value_len);
      characteristic.value_len = value_len;
      if (value_handler_ != nullptr) {
        value_handler_(value_context_, characteristic);
      }
      break;
    }
    if (opcode == kAttHandleValueIndication) {
      SendConfirmation(handle);
    }
    return;
  }

  if (!IsResponseOpcode(opcode)) {
    return;
  }
  response_opcode_ = opcode;
  response_len_ = len > sizeof(response_) ? sizeof(response_) : len;
  memcpy(response_, pdu, response_len_);
  response_ready_ = true;
  ++responses_received_;
}

void BleGattClient::SendConfirmation(uint16_t handle) {
  (void)handle;
  const uint8_t confirmation[1] = {kAttHandleValueConfirmation};
  SendL2cap(confirmation, sizeof(confirmation));
}

bool BleGattClient::ExchangeMtu(uint32_t timeout_ms) {
  const uint8_t request[3] = {kAttExchangeMtuRequest,
                              static_cast<uint8_t>(kBleMaxAttMtu & 0xFF),
                              static_cast<uint8_t>(kBleMaxAttMtu >> 8)};
  if (!SendRequest(request, sizeof(request), kAttExchangeMtuResponse,
                   timeout_ms)) {
    return false;
  }
  if (response_opcode_ != kAttExchangeMtuResponse || response_len_ < 3) {
    return false;
  }
  uint16_t mtu = ReadLe16(&response_[1]);
  if (mtu < 23) {
    mtu = 23;
  }
  if (mtu > kBleMaxAttMtu) {
    mtu = kBleMaxAttMtu;
  }
  att_mtu_ = mtu;
  return true;
}

bool BleGattClient::Discover(uint32_t timeout_ms) {
  if (!connected_) {
    return false;
  }
  ExchangeMtu(timeout_ms);
  if (!DiscoverServices(timeout_ms)) {
    return false;
  }
  return DiscoverCharacteristics(timeout_ms);
}

bool BleGattClient::DiscoverServices(uint32_t timeout_ms) {
  ClearDiscoveries();
  uint16_t start = 0x0001;
  while (start <= 0xFFFF && service_count_ < kBleMaxRemoteServices) {
    uint8_t request[7];
    request[0] = kAttReadByGroupTypeRequest;
    WriteLe16(&request[1], start);
    WriteLe16(&request[3], 0xFFFF);
    WriteLe16(&request[5], kUuidPrimaryService);
    if (!SendRequest(request, sizeof(request), kAttReadByGroupTypeResponse,
                     timeout_ms)) {
      // Some controllers do not answer a read past the last service. Treat a
      // timeout after at least one response as the end of the database.
      if (service_count_ != 0) {
        break;
      }
      return false;
    }
    if (response_opcode_ != kAttReadByGroupTypeResponse || response_len_ < 6) {
      break;
    }
    const uint8_t entry_len = response_[1];
    if (entry_len < 6) {
      break;
    }
    uint16_t pos = 2;
    uint16_t last_end = 0;
    while (static_cast<uint16_t>(pos + entry_len) <= response_len_ &&
           service_count_ < kBleMaxRemoteServices) {
      const uint16_t service_start = ReadLe16(&response_[pos]);
      const uint16_t service_end = ReadLe16(&response_[pos + 2]);
      const BleUuid uuid = BleUuid::FromWire(
          &response_[pos + 4], static_cast<uint8_t>(entry_len - 4));
      if (!uuid.IsValid() || service_end < service_start) {
        break;
      }
      AddService(uuid, service_start, service_end);
      last_end = service_end;
      pos = static_cast<uint16_t>(pos + entry_len);
    }
    if (last_end == 0 || last_end >= 0xFFFF) {
      break;
    }
    start = static_cast<uint16_t>(last_end + 1);
  }
  return service_count_ != 0;
}

void BleGattClient::AddService(const BleUuid& uuid, uint16_t start,
                               uint16_t end) {
  if (service_count_ >= kBleMaxRemoteServices) {
    return;
  }
  BleRemoteService& service = services_[service_count_];
  service.uuid = uuid;
  service.start_handle = start;
  service.end_handle = end;
  ++service_count_;
}

void BleGattClient::AddCharacteristic(const BleUuid& uuid, uint8_t properties,
                                      uint16_t value_handle,
                                      uint8_t service_index) {
  if (characteristic_count_ >= kBleMaxRemoteCharacteristics) {
    return;
  }
  BleRemoteCharacteristic& characteristic =
      characteristics_[characteristic_count_];
  characteristic.uuid = uuid;
  characteristic.properties = properties;
  characteristic.value_handle = value_handle;
  characteristic.cccd_handle = 0;
  characteristic.value_len = 0;
  characteristic.service_index = service_index;
  ++characteristic_count_;
}

bool BleGattClient::DiscoverCharacteristics(uint32_t timeout_ms) {
  const uint8_t original_count = characteristic_count_;
  bool timed_out = false;
  for (uint8_t s = 0; s < service_count_ && !timed_out; ++s) {
    const BleRemoteService service = services_[s];
    uint16_t start = service.start_handle;
    while (start <= service.end_handle &&
           characteristic_count_ < kBleMaxRemoteCharacteristics) {
      uint8_t request[7];
      request[0] = kAttReadByTypeRequest;
      WriteLe16(&request[1], start);
      WriteLe16(&request[3], service.end_handle);
      WriteLe16(&request[5], kUuidCharacteristic);
      if (!SendRequest(request, sizeof(request), kAttReadByTypeResponse,
                       timeout_ms)) {
        timed_out = characteristic_count_ != original_count;
        if (!timed_out) {
          return false;
        }
        break;
      }
      if (response_opcode_ != kAttReadByTypeResponse || response_len_ < 3) {
        break;
      }
      const uint8_t entry_len = response_[1];
      if (entry_len < 7) {
        break;
      }
      uint16_t pos = 2;
      uint16_t last_handle = 0;
      while (static_cast<uint16_t>(pos + entry_len) <= response_len_ &&
             characteristic_count_ < kBleMaxRemoteCharacteristics) {
        const uint16_t declaration_handle = ReadLe16(&response_[pos]);
        const uint8_t properties = response_[pos + 2];
        const uint16_t value_handle = ReadLe16(&response_[pos + 3]);
        const BleUuid uuid = BleUuid::FromWire(
            &response_[pos + 5], static_cast<uint8_t>(entry_len - 5));
        if (!uuid.IsValid()) {
          break;
        }
        AddCharacteristic(uuid, properties, value_handle, s);
        last_handle = declaration_handle;
        pos = static_cast<uint16_t>(pos + entry_len);
      }
      if (last_handle == 0 || last_handle >= service.end_handle) {
        break;
      }
      start = static_cast<uint16_t>(last_handle + 1);
    }
  }

  // Locate CCCDs for characteristics that can notify or indicate.
  for (uint8_t i = original_count; i < characteristic_count_; ++i) {
    BleRemoteCharacteristic& characteristic = characteristics_[i];
    const uint8_t subscription_mask =
        static_cast<uint8_t>(BleProperty::kNotify | BleProperty::kIndicate);
    if ((characteristic.properties & subscription_mask) == 0) {
      continue;
    }
    const BleRemoteService& service = services_[characteristic.service_index];
    uint8_t request[5];
    request[0] = kAttFindInformationRequest;
    WriteLe16(&request[1],
              static_cast<uint16_t>(characteristic.value_handle + 1));
    WriteLe16(&request[3], service.end_handle);
    if (!SendRequest(request, sizeof(request), kAttFindInformationResponse,
                     timeout_ms)) {
      continue;
    }
    if (response_opcode_ != kAttFindInformationResponse || response_len_ < 2) {
      continue;
    }
    const uint8_t format = response_[1];
    const uint8_t uuid_len = format == 0x01 ? 2 : 16;
    uint16_t pos = 2;
    while (static_cast<uint16_t>(pos + 2 + uuid_len) <= response_len_) {
      const uint16_t handle = ReadLe16(&response_[pos]);
      const BleUuid uuid = BleUuid::FromWire(&response_[pos + 2],
                                             static_cast<uint8_t>(uuid_len));
      if (uuid.Is16Bit() && uuid.Value16() == kUuidCccd) {
        characteristic.cccd_handle = handle;
        break;
      }
      pos = static_cast<uint16_t>(pos + 2 + uuid_len);
    }
  }
  return characteristic_count_ != original_count;
}

const BleRemoteService& BleGattClient::ServiceAt(uint8_t index) const {
  static const BleRemoteService kInvalid;
  if (index >= service_count_) {
    return kInvalid;
  }
  return services_[index];
}

BleRemoteCharacteristic* BleGattClient::CharacteristicAt(uint8_t index) {
  if (index >= characteristic_count_) {
    return nullptr;
  }
  return &characteristics_[index];
}

const BleRemoteCharacteristic* BleGattClient::CharacteristicAt(
    uint8_t index) const {
  if (index >= characteristic_count_) {
    return nullptr;
  }
  return &characteristics_[index];
}

const BleRemoteCharacteristic* BleGattClient::FindCharacteristic(
    const char* service_uuid, const char* characteristic_uuid) const {
  const BleUuid service = BleUuid::FromString(service_uuid);
  const BleUuid characteristic = BleUuid::FromString(characteristic_uuid);
  if (!service.IsValid() || !characteristic.IsValid()) {
    return nullptr;
  }
  for (uint8_t i = 0; i < characteristic_count_; ++i) {
    const BleRemoteCharacteristic& candidate = characteristics_[i];
    if (candidate.uuid == characteristic &&
        services_[candidate.service_index].uuid == service) {
      return &candidate;
    }
  }
  return nullptr;
}

BleRemoteCharacteristic* BleGattClient::FindCharacteristic(
    const char* service_uuid, const char* characteristic_uuid) {
  return const_cast<BleRemoteCharacteristic*>(
      static_cast<const BleGattClient*>(this)->FindCharacteristic(
          service_uuid, characteristic_uuid));
}

bool BleGattClient::Read(BleRemoteCharacteristic& characteristic,
                         uint32_t timeout_ms) {
  if (!connected_ || characteristic.value_handle == 0) {
    return false;
  }
  uint8_t request[3] = {
      kAttReadRequest, static_cast<uint8_t>(characteristic.value_handle & 0xFF),
      static_cast<uint8_t>(characteristic.value_handle >> 8)};
  if (!SendRequest(request, sizeof(request), kAttReadResponse, timeout_ms)) {
    return false;
  }
  if (response_opcode_ != kAttReadResponse || response_len_ < 1) {
    return false;
  }
  uint16_t len = static_cast<uint16_t>(response_len_ - 1);
  if (len > kBleMaxValueLength) {
    len = kBleMaxValueLength;
  }
  memcpy(characteristic.value, &response_[1], len);
  characteristic.value_len = len;
  return true;
}

bool BleGattClient::Write(BleRemoteCharacteristic& characteristic,
                          const void* data, uint16_t len, bool with_response,
                          uint32_t timeout_ms) {
  if (!connected_ || characteristic.value_handle == 0 ||
      (len != 0 && data == nullptr) || len > 512) {
    return false;
  }
  uint8_t request[3 + 512];
  request[0] = with_response ? kAttWriteRequest : kAttWriteCommand;
  WriteLe16(&request[1], characteristic.value_handle);
  if (len != 0) {
    memcpy(&request[3], data, len);
  }
  if (!with_response) {
    SendL2cap(request, static_cast<uint16_t>(3 + len));
    return true;
  }
  if (!SendRequest(request, static_cast<uint16_t>(3 + len), kAttWriteResponse,
                   timeout_ms)) {
    return false;
  }
  return response_opcode_ == kAttWriteResponse;
}

bool BleGattClient::Subscribe(BleRemoteCharacteristic& characteristic,
                              bool enable, uint32_t timeout_ms) {
  if (characteristic.cccd_handle == 0) {
    return false;
  }
  const uint8_t mask = static_cast<uint8_t>(
      characteristic.properties &
      static_cast<uint8_t>(BleProperty::kNotify | BleProperty::kIndicate));
  uint16_t value = 0;
  if (enable) {
    value = (mask & static_cast<uint8_t>(BleProperty::kNotify)) != 0 ? 0x0001
                                                                     : 0x0002;
  }
  return Write(characteristic, &value, sizeof(value), true, timeout_ms);
}

}  // namespace dash
