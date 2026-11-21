// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble_gatt.h"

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
constexpr uint8_t kAttReadBlobRequest = 0x0C;
constexpr uint8_t kAttReadBlobResponse = 0x0D;
constexpr uint8_t kAttReadByGroupTypeRequest = 0x10;
constexpr uint8_t kAttReadByGroupTypeResponse = 0x11;
constexpr uint8_t kAttWriteRequest = 0x12;
constexpr uint8_t kAttWriteResponse = 0x13;
constexpr uint8_t kAttPrepareWriteRequest = 0x16;
constexpr uint8_t kAttExecuteWriteRequest = 0x18;
constexpr uint8_t kAttHandleValueNotification = 0x1B;
constexpr uint8_t kAttHandleValueIndication = 0x1D;
constexpr uint8_t kAttHandleValueConfirmation = 0x1E;
constexpr uint8_t kAttWriteCommand = 0x52;

constexpr uint8_t kAttErrorInvalidHandle = 0x01;
constexpr uint8_t kAttErrorReadNotPermitted = 0x02;
constexpr uint8_t kAttErrorWriteNotPermitted = 0x03;
constexpr uint8_t kAttErrorRequestNotSupported = 0x06;
constexpr uint8_t kAttErrorInvalidOffset = 0x07;
constexpr uint8_t kAttErrorAttributeNotFound = 0x0A;
constexpr uint8_t kAttErrorInvalidLength = 0x0D;

constexpr uint16_t kUuidPrimaryService = 0x2800;
constexpr uint16_t kUuidCharacteristic = 0x2803;
constexpr uint16_t kUuidCccd = 0x2902;

constexpr uint16_t kDefaultAttMtu = 23;

uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

void WriteLe16(uint8_t* p, uint16_t value) {
  p[0] = static_cast<uint8_t>(value & 0xFF);
  p[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

bool HasNotifyOrIndicate(uint8_t properties) {
  const uint8_t mask =
      static_cast<uint8_t>(static_cast<uint8_t>(BleProperty::kNotify) |
                           static_cast<uint8_t>(BleProperty::kIndicate));
  return (properties & mask) != 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// BleCharacteristic
// ---------------------------------------------------------------------------

BleCharacteristic::BleCharacteristic(const char* uuid, BleProperty properties,
                                     uint16_t max_len)
    : uuid_(BleUuid::FromString(uuid)),
      properties_(static_cast<uint8_t>(properties)),
      value_len_(0),
      max_len_(max_len > kBleMaxValueLength ? kBleMaxValueLength : max_len),
      declaration_len_(0),
      server_(nullptr),
      value_handle_(0),
      index_(0),
      written_handler_(nullptr),
      written_context_(nullptr),
      read_handler_(nullptr),
      read_context_(nullptr),
      subscribed_handler_(nullptr),
      subscribed_context_(nullptr),
      unsubscribed_handler_(nullptr),
      unsubscribed_context_(nullptr) {
  memset(value_, 0, sizeof(value_));
  memset(declaration_, 0, sizeof(declaration_));
  memset(cccd_, 0, sizeof(cccd_));
}

bool BleCharacteristic::SetValue(const void* data, uint16_t len) {
  if (len > max_len_ || (len != 0 && data == nullptr)) {
    return false;
  }
  if (len != 0) {
    memcpy(value_, data, len);
  }
  value_len_ = len;
  return true;
}

bool BleCharacteristic::Notify() {
  return server_ != nullptr && server_->Notify(*this, false);
}

bool BleCharacteristic::Indicate() {
  return server_ != nullptr && server_->Notify(*this, true);
}

bool BleCharacteristic::Subscribed() const { return (cccd_[0] & 0x03) != 0; }

void BleCharacteristic::SetEventHandler(BleEvent event, BleEventHandler handler,
                                        void* context) {
  switch (event) {
    case BleEvent::kWritten:
      written_handler_ = handler;
      written_context_ = context;
      break;
    case BleEvent::kRead:
      read_handler_ = handler;
      read_context_ = context;
      break;
    case BleEvent::kSubscribed:
      subscribed_handler_ = handler;
      subscribed_context_ = context;
      break;
    case BleEvent::kUnsubscribed:
      unsubscribed_handler_ = handler;
      unsubscribed_context_ = context;
      break;
  }
}

void BleCharacteristic::Invoke(BleEvent event) {
  BleEventHandler handler = nullptr;
  void* context = nullptr;
  switch (event) {
    case BleEvent::kWritten:
      handler = written_handler_;
      context = written_context_;
      break;
    case BleEvent::kRead:
      handler = read_handler_;
      context = read_context_;
      break;
    case BleEvent::kSubscribed:
      handler = subscribed_handler_;
      context = subscribed_context_;
      break;
    case BleEvent::kUnsubscribed:
      handler = unsubscribed_handler_;
      context = unsubscribed_context_;
      break;
  }
  if (handler != nullptr) {
    handler(context, *this);
  }
}

// ---------------------------------------------------------------------------
// BleService
// ---------------------------------------------------------------------------

BleService::BleService(const char* uuid)
    : uuid_(BleUuid::FromString(uuid)),
      characteristic_count_(0),
      declaration_len_(0),
      start_handle_(0),
      end_handle_(0),
      server_(nullptr) {
  for (uint8_t i = 0; i < kBleMaxCharacteristicsPerService; ++i) {
    characteristics_[i] = nullptr;
  }
  memset(declaration_, 0, sizeof(declaration_));
}

bool BleService::AddCharacteristic(BleCharacteristic& characteristic) {
  if (server_ != nullptr ||
      characteristic_count_ >= kBleMaxCharacteristicsPerService ||
      characteristic.server_ != nullptr || !characteristic.IsValid()) {
    return false;
  }
  characteristics_[characteristic_count_++] = &characteristic;
  return true;
}

BleCharacteristic* BleService::CharacteristicAt(uint8_t index) const {
  if (index >= characteristic_count_) {
    return nullptr;
  }
  return characteristics_[index];
}

// ---------------------------------------------------------------------------
// BleGattServer
// ---------------------------------------------------------------------------

BleGattServer::BleGattServer(BleHci& hci)
    : hci_(hci),
      attribute_count_(0),
      next_handle_(1),
      service_count_(0),
      characteristic_count_(0),
      connected_(false),
      connection_handle_(0),
      att_mtu_(kDefaultAttMtu),
      pending_indication_(false),
      l2cap_rx_len_(0),
      l2cap_expected_(0),
      gap_service_("1800"),
      gap_name_("2A00", BleProperty::kRead, kBleMaxValueLength),
      gap_appearance_("2A01", BleProperty::kRead, 2) {
  BuildGapService();
}

bool BleGattServer::BuildGapService() {
  if (!gap_service_.AddCharacteristic(gap_name_) ||
      !gap_service_.AddCharacteristic(gap_appearance_)) {
    return false;
  }
  const uint8_t appearance[2] = {0, 0};
  gap_appearance_.SetValue(appearance, sizeof(appearance));
  return AddService(gap_service_);
}

bool BleGattServer::AddService(BleService& service) {
  if (!service.IsValid() || service.server_ != nullptr ||
      service_count_ >= kBleMaxServices) {
    return false;
  }

  uint8_t needed_attributes = 1;
  uint8_t needed_characteristics = 0;
  for (uint8_t i = 0; i < service.CharacteristicCount(); ++i) {
    BleCharacteristic* characteristic = service.CharacteristicAt(i);
    if (characteristic == nullptr || !characteristic->IsValid() ||
        characteristic->server_ != nullptr) {
      return false;
    }
    ++needed_characteristics;
    needed_attributes += 2;
    if (HasNotifyOrIndicate(characteristic->properties_)) {
      ++needed_attributes;
    }
  }

  if (static_cast<uint16_t>(attribute_count_) + needed_attributes >
          kBleMaxAttributes ||
      static_cast<uint16_t>(characteristic_count_) + needed_characteristics >
          kBleMaxCharacteristics) {
    return false;
  }

  service.declaration_len_ =
      service.uuid_.ToWire(service.declaration_, sizeof(service.declaration_));
  if (service.declaration_len_ == 0) {
    return false;
  }

  Attribute* declaration =
      AddAttribute(Kind::kService, service.uuid_, 0, service.declaration_,
                   service.declaration_len_, nullptr, service.declaration_len_,
                   true, false, nullptr, &service);
  if (declaration == nullptr) {
    return false;
  }
  service.start_handle_ = declaration->handle;

  for (uint8_t i = 0; i < service.CharacteristicCount(); ++i) {
    BleCharacteristic* characteristic = service.CharacteristicAt(i);
    characteristic->server_ = this;
    characteristic->index_ = characteristic_count_;
    characteristics_[characteristic_count_++] = characteristic;

    const uint16_t value_handle = static_cast<uint16_t>(next_handle_ + 1);
    characteristic->value_handle_ = value_handle;
    characteristic->declaration_[0] = characteristic->properties_;
    WriteLe16(&characteristic->declaration_[1], value_handle);
    const uint8_t uuid_len =
        characteristic->uuid_.ToWire(&characteristic->declaration_[3],
                                     sizeof(characteristic->declaration_) - 3);
    characteristic->declaration_len_ = static_cast<uint8_t>(3 + uuid_len);

    if (AddAttribute(Kind::kCharacteristicDeclaration, characteristic->uuid_,
                     characteristic->properties_, characteristic->declaration_,
                     characteristic->declaration_len_, nullptr,
                     characteristic->declaration_len_, true, false,
                     characteristic, &service) == nullptr) {
      return false;
    }

    const bool readable = (characteristic->properties_ &
                           static_cast<uint8_t>(BleProperty::kRead)) != 0;
    const bool writable =
        (characteristic->properties_ &
         static_cast<uint8_t>(BleProperty::kWrite |
                              BleProperty::kWriteWithoutResponse)) != 0;
    if (AddAttribute(Kind::kCharacteristicValue, characteristic->uuid_,
                     characteristic->properties_, characteristic->value_, 0,
                     &characteristic->value_len_, characteristic->max_len_,
                     readable, writable, characteristic, &service) == nullptr) {
      return false;
    }

    if (HasNotifyOrIndicate(characteristic->properties_)) {
      characteristic->cccd_[0] = 0;
      characteristic->cccd_[1] = 0;
      if (AddAttribute(Kind::kCccd, BleUuid::From16(kUuidCccd), 0,
                       characteristic->cccd_, 2, nullptr, 2, true, true,
                       characteristic, &service) == nullptr) {
        return false;
      }
    }
  }

  service.end_handle_ = static_cast<uint16_t>(next_handle_ - 1);
  service.server_ = this;
  services_[service_count_++] = &service;
  return true;
}

BleGattServer::Attribute* BleGattServer::AddAttribute(
    Kind kind, const BleUuid& uuid, uint8_t properties, uint8_t* value,
    uint16_t len, uint16_t* dynamic_len, uint16_t max_len, bool readable,
    bool writable, BleCharacteristic* characteristic, BleService* service) {
  if (attribute_count_ >= kBleMaxAttributes) {
    return nullptr;
  }
  Attribute& attribute = attributes_[attribute_count_++];
  attribute.handle = next_handle_++;
  attribute.kind = kind;
  attribute.uuid = uuid;
  attribute.properties = properties;
  attribute.value = value;
  attribute.len = len;
  attribute.dynamic_len = dynamic_len;
  attribute.max_len = max_len;
  attribute.readable = readable;
  attribute.writable = writable;
  attribute.characteristic = characteristic;
  attribute.service = service;
  return &attribute;
}

BleGattServer::Attribute* BleGattServer::FindAttribute(uint16_t handle) {
  for (uint8_t i = 0; i < attribute_count_; ++i) {
    if (attributes_[i].handle == handle) {
      return &attributes_[i];
    }
  }
  return nullptr;
}

BleGattServer::Attribute* BleGattServer::FindCharacteristicValue(
    uint16_t handle) {
  for (uint8_t i = 0; i < attribute_count_; ++i) {
    if (attributes_[i].handle == handle &&
        attributes_[i].kind == Kind::kCharacteristicValue) {
      return &attributes_[i];
    }
  }
  return nullptr;
}

const BleUuid& BleGattServer::ServiceUuidAt(uint8_t index) const {
  static const BleUuid kInvalid;
  if (index >= service_count_) {
    return kInvalid;
  }
  return services_[index]->Uuid();
}

void BleGattServer::SetDeviceName(const char* name) {
  if (name == nullptr) {
    gap_name_.SetValue(nullptr, 0);
    return;
  }
  size_t len = strlen(name);
  if (len > gap_name_.MaxValueLength()) {
    len = gap_name_.MaxValueLength();
  }
  gap_name_.SetValue(name, static_cast<uint16_t>(len));
}

void BleGattServer::SetAppearance(uint16_t appearance) {
  uint8_t bytes[2];
  WriteLe16(bytes, appearance);
  gap_appearance_.SetValue(bytes, sizeof(bytes));
}

void BleGattServer::OnConnect(uint16_t handle) {
  connected_ = true;
  connection_handle_ = handle;
  att_mtu_ = kDefaultAttMtu;
  pending_indication_ = false;
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
  for (uint8_t i = 0; i < characteristic_count_; ++i) {
    characteristics_[i]->cccd_[0] = 0;
    characteristics_[i]->cccd_[1] = 0;
  }
}

void BleGattServer::OnDisconnect() {
  for (uint8_t i = 0; i < characteristic_count_; ++i) {
    if ((characteristics_[i]->cccd_[0] & 0x03) != 0) {
      characteristics_[i]->Invoke(BleEvent::kUnsubscribed);
    }
    characteristics_[i]->cccd_[0] = 0;
    characteristics_[i]->cccd_[1] = 0;
  }
  connected_ = false;
  connection_handle_ = 0;
  pending_indication_ = false;
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
}

void BleGattServer::OnAcl(uint16_t handle, uint8_t pb_flag, const uint8_t* data,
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
  ProcessL2cap();
}

void BleGattServer::ProcessL2cap() {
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

  const uint16_t cid = ReadLe16(&l2cap_rx_[2]);
  if (cid == kCidAtt) {
    HandleAtt(&l2cap_rx_[4], l2cap_len);
  }
  // LE signaling and SMP are intentionally ignored in this milestone.
  l2cap_rx_len_ = 0;
  l2cap_expected_ = 0;
}

void BleGattServer::SendL2cap(uint16_t cid, const uint8_t* payload,
                              uint16_t len) {
  if (!connected_ || payload == nullptr || len == 0 ||
      static_cast<uint32_t>(len) + 4 > sizeof(l2cap_tx_)) {
    return;
  }
  WriteLe16(&l2cap_tx_[0], len);
  WriteLe16(&l2cap_tx_[2], cid);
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

void BleGattServer::SendAtt(const uint8_t* pdu, uint16_t len) {
  SendL2cap(kCidAtt, pdu, len);
}

void BleGattServer::SendError(uint8_t request, uint16_t handle, uint8_t error) {
  uint8_t response[5];
  response[0] = kAttErrorResponse;
  response[1] = request;
  WriteLe16(&response[2], handle);
  response[4] = error;
  SendAtt(response, sizeof(response));
}

void BleGattServer::HandleAtt(const uint8_t* pdu, uint16_t len) {
  if (len == 0) {
    return;
  }
  const uint8_t opcode = pdu[0];
  switch (opcode) {
    case kAttExchangeMtuRequest:
      if (len >= 3) {
        HandleExchangeMtu(ReadLe16(&pdu[1]));
      } else {
        SendError(opcode, 0, kAttErrorInvalidLength);
      }
      return;
    case kAttFindInformationRequest:
      if (len >= 5) {
        HandleFindInformation(ReadLe16(&pdu[1]), ReadLe16(&pdu[3]));
      } else {
        SendError(opcode, 0, kAttErrorInvalidLength);
      }
      return;
    case kAttReadByTypeRequest: {
      if (len < 7) {
        SendError(opcode, 0, kAttErrorInvalidLength);
        return;
      }
      const BleUuid type =
          BleUuid::FromWire(&pdu[5], static_cast<uint8_t>(len - 5));
      if (!type.IsValid()) {
        SendError(opcode, 0, kAttErrorInvalidLength);
        return;
      }
      HandleReadByType(ReadLe16(&pdu[1]), ReadLe16(&pdu[3]), type);
      return;
    }
    case kAttReadRequest:
      if (len >= 3) {
        HandleRead(ReadLe16(&pdu[1]), 0);
      } else {
        SendError(opcode, 0, kAttErrorInvalidLength);
      }
      return;
    case kAttReadBlobRequest:
      if (len >= 5) {
        HandleRead(ReadLe16(&pdu[1]), ReadLe16(&pdu[3]));
      } else {
        SendError(opcode, 0, kAttErrorInvalidLength);
      }
      return;
    case kAttReadByGroupTypeRequest: {
      if (len < 7) {
        SendError(opcode, 0, kAttErrorInvalidLength);
        return;
      }
      const BleUuid type =
          BleUuid::FromWire(&pdu[5], static_cast<uint8_t>(len - 5));
      if (!type.IsValid()) {
        SendError(opcode, 0, kAttErrorInvalidLength);
        return;
      }
      HandleReadByGroupType(ReadLe16(&pdu[1]), ReadLe16(&pdu[3]), type);
      return;
    }
    case kAttWriteRequest:
      if (len >= 3) {
        HandleWrite(ReadLe16(&pdu[1]), &pdu[3], len - 3, true);
      } else {
        SendError(opcode, 0, kAttErrorInvalidLength);
      }
      return;
    case kAttWriteCommand:
      if (len >= 3) {
        HandleWrite(ReadLe16(&pdu[1]), &pdu[3], len - 3, false);
      }
      return;
    case kAttPrepareWriteRequest:
    case kAttExecuteWriteRequest:
      SendError(opcode, len >= 3 ? ReadLe16(&pdu[1]) : 0,
                kAttErrorRequestNotSupported);
      return;
    case kAttHandleValueConfirmation:
      pending_indication_ = false;
      return;
    default:
      SendError(opcode, 0, kAttErrorRequestNotSupported);
      return;
  }
}

void BleGattServer::HandleExchangeMtu(uint16_t client_mtu) {
  uint16_t mtu = client_mtu;
  if (mtu < kDefaultAttMtu) {
    mtu = kDefaultAttMtu;
  }
  if (mtu > kBleMaxAttMtu) {
    mtu = kBleMaxAttMtu;
  }
  att_mtu_ = mtu;
  uint8_t response[3];
  response[0] = kAttExchangeMtuResponse;
  WriteLe16(&response[1], mtu);
  SendAtt(response, sizeof(response));
}

void BleGattServer::HandleFindInformation(uint16_t start, uint16_t end) {
  uint8_t format = 0;
  for (uint8_t i = 0; i < attribute_count_; ++i) {
    const Attribute& attribute = attributes_[i];
    if (attribute.handle >= start && attribute.handle <= end) {
      format = attribute.uuid.Is16Bit() ? 0x01 : 0x02;
      break;
    }
  }
  if (format == 0) {
    SendError(kAttFindInformationRequest, start, kAttErrorAttributeNotFound);
    return;
  }

  att_response_[0] = kAttFindInformationResponse;
  att_response_[1] = format;
  uint16_t pos = 2;
  const uint8_t uuid_len = format == 0x01 ? 2 : 16;
  for (uint8_t i = 0; i < attribute_count_; ++i) {
    const Attribute& attribute = attributes_[i];
    if (attribute.handle < start || attribute.handle > end ||
        attribute.uuid.WireLength() != uuid_len) {
      continue;
    }
    if (static_cast<uint16_t>(pos + 2 + uuid_len) > att_mtu_) {
      break;
    }
    WriteLe16(&att_response_[pos], attribute.handle);
    attribute.uuid.ToWire(&att_response_[pos + 2], uuid_len);
    pos = static_cast<uint16_t>(pos + 2 + uuid_len);
  }
  if (pos == 2) {
    SendError(kAttFindInformationRequest, start, kAttErrorAttributeNotFound);
    return;
  }
  SendAtt(att_response_, pos);
}

void BleGattServer::HandleReadByGroupType(uint16_t start, uint16_t end,
                                          const BleUuid& group_type) {
  if (!group_type.Is16Bit() || group_type.Value16() != kUuidPrimaryService) {
    SendError(kAttReadByGroupTypeRequest, start, kAttErrorRequestNotSupported);
    return;
  }

  uint8_t entry_len = 0;
  for (uint8_t i = 0; i < service_count_; ++i) {
    const BleService& service = *services_[i];
    if (service.start_handle_ >= start && service.start_handle_ <= end) {
      entry_len = static_cast<uint8_t>(4 + service.uuid_.WireLength());
      break;
    }
  }
  if (entry_len == 0) {
    SendError(kAttReadByGroupTypeRequest, start, kAttErrorAttributeNotFound);
    return;
  }

  att_response_[0] = kAttReadByGroupTypeResponse;
  att_response_[1] = entry_len;
  uint16_t pos = 2;
  for (uint8_t i = 0; i < service_count_; ++i) {
    const BleService& service = *services_[i];
    if (service.start_handle_ < start || service.start_handle_ > end ||
        static_cast<uint8_t>(4 + service.uuid_.WireLength()) != entry_len) {
      continue;
    }
    if (static_cast<uint16_t>(pos + entry_len) > att_mtu_) {
      break;
    }
    WriteLe16(&att_response_[pos], service.start_handle_);
    WriteLe16(&att_response_[pos + 2], service.end_handle_);
    service.uuid_.ToWire(&att_response_[pos + 4], entry_len - 4);
    pos = static_cast<uint16_t>(pos + entry_len);
  }
  if (pos == 2) {
    SendError(kAttReadByGroupTypeRequest, start, kAttErrorAttributeNotFound);
    return;
  }
  SendAtt(att_response_, pos);
}

void BleGattServer::HandleReadByType(uint16_t start, uint16_t end,
                                     const BleUuid& type) {
  if (type.Is16Bit() && type.Value16() == kUuidCharacteristic) {
    uint8_t entry_len = 0;
    for (uint8_t i = 0; i < attribute_count_; ++i) {
      const Attribute& attribute = attributes_[i];
      if (attribute.kind == Kind::kCharacteristicDeclaration &&
          attribute.handle >= start && attribute.handle <= end) {
        entry_len = static_cast<uint8_t>(2 + attribute.len);
        break;
      }
    }
    if (entry_len == 0) {
      SendError(kAttReadByTypeRequest, start, kAttErrorAttributeNotFound);
      return;
    }
    att_response_[0] = kAttReadByTypeResponse;
    att_response_[1] = entry_len;
    uint16_t pos = 2;
    for (uint8_t i = 0; i < attribute_count_; ++i) {
      const Attribute& attribute = attributes_[i];
      if (attribute.kind != Kind::kCharacteristicDeclaration ||
          attribute.handle < start || attribute.handle > end ||
          attribute.len + 2 != entry_len) {
        continue;
      }
      if (static_cast<uint16_t>(pos + entry_len) > att_mtu_) {
        break;
      }
      WriteLe16(&att_response_[pos], attribute.handle);
      memcpy(&att_response_[pos + 2], attribute.value, attribute.len);
      pos = static_cast<uint16_t>(pos + entry_len);
    }
    if (pos == 2) {
      SendError(kAttReadByTypeRequest, start, kAttErrorAttributeNotFound);
      return;
    }
    SendAtt(att_response_, pos);
    return;
  }

  Attribute* found = nullptr;
  for (uint8_t i = 0; i < attribute_count_; ++i) {
    Attribute& attribute = attributes_[i];
    if (attribute.kind == Kind::kCharacteristicValue &&
        attribute.handle >= start && attribute.handle <= end &&
        attribute.uuid == type) {
      found = &attribute;
      break;
    }
  }
  if (found == nullptr) {
    SendError(kAttReadByTypeRequest, start, kAttErrorAttributeNotFound);
    return;
  }

  uint16_t value_len = found->Length();
  if (static_cast<uint16_t>(value_len + 4) > att_mtu_) {
    value_len = static_cast<uint16_t>(att_mtu_ - 4);
  }
  att_response_[0] = kAttReadByTypeResponse;
  att_response_[1] = static_cast<uint8_t>(value_len + 2);
  WriteLe16(&att_response_[2], found->handle);
  if (value_len != 0) {
    memcpy(&att_response_[4], found->value, value_len);
  }
  SendAtt(att_response_, static_cast<uint16_t>(4 + value_len));
}

void BleGattServer::HandleRead(uint16_t handle, uint16_t offset) {
  Attribute* attribute = FindAttribute(handle);
  if (attribute == nullptr) {
    SendError(offset == 0 ? kAttReadRequest : kAttReadBlobRequest, handle,
              kAttErrorInvalidHandle);
    return;
  }
  if (!attribute->readable) {
    SendError(offset == 0 ? kAttReadRequest : kAttReadBlobRequest, handle,
              kAttErrorReadNotPermitted);
    return;
  }
  if (attribute->characteristic != nullptr) {
    attribute->characteristic->Invoke(BleEvent::kRead);
  }

  const uint16_t total = attribute->Length();
  if (offset > total) {
    SendError(kAttReadBlobRequest, handle, kAttErrorInvalidOffset);
    return;
  }
  uint16_t max_value = static_cast<uint16_t>(att_mtu_ - 1);
  uint16_t value_len = static_cast<uint16_t>(total - offset);
  if (value_len > max_value) {
    value_len = max_value;
  }
  att_response_[0] = offset == 0 ? kAttReadResponse : kAttReadBlobResponse;
  if (value_len != 0 && attribute->value != nullptr) {
    memcpy(&att_response_[1], &attribute->value[offset], value_len);
  }
  SendAtt(att_response_, static_cast<uint16_t>(1 + value_len));
}

void BleGattServer::HandleWrite(uint16_t handle, const uint8_t* value,
                                uint16_t len, bool with_response) {
  Attribute* attribute = FindAttribute(handle);
  if (attribute == nullptr) {
    if (with_response) {
      SendError(kAttWriteRequest, handle, kAttErrorInvalidHandle);
    }
    return;
  }
  if (!attribute->writable) {
    if (with_response) {
      SendError(kAttWriteRequest, handle, kAttErrorWriteNotPermitted);
    }
    return;
  }
  if (len > attribute->max_len) {
    if (with_response) {
      SendError(kAttWriteRequest, handle, kAttErrorInvalidLength);
    }
    return;
  }

  if (attribute->kind == Kind::kCccd) {
    if (len != 2 || attribute->characteristic == nullptr) {
      if (with_response) {
        SendError(kAttWriteRequest, handle, kAttErrorInvalidLength);
      }
      return;
    }
    HandleCccdWrite(*attribute->characteristic, ReadLe16(value));
  } else if (attribute->kind == Kind::kCharacteristicValue) {
    if (len != 0) {
      memcpy(attribute->value, value, len);
    }
    if (attribute->dynamic_len != nullptr) {
      *attribute->dynamic_len = len;
    }
    if (attribute->characteristic != nullptr) {
      OnCharacteristicWritten(*attribute->characteristic);
    }
  }

  if (with_response) {
    const uint8_t response[1] = {kAttWriteResponse};
    SendAtt(response, sizeof(response));
  }
}

void BleGattServer::HandleCccdWrite(BleCharacteristic& characteristic,
                                    uint16_t value) {
  const bool was_subscribed = (characteristic.cccd_[0] & 0x03) != 0;
  characteristic.cccd_[0] = static_cast<uint8_t>(value & 0xFF);
  characteristic.cccd_[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  const bool is_subscribed = (characteristic.cccd_[0] & 0x03) != 0;
  if (!was_subscribed && is_subscribed) {
    characteristic.Invoke(BleEvent::kSubscribed);
  } else if (was_subscribed && !is_subscribed) {
    characteristic.Invoke(BleEvent::kUnsubscribed);
  }
}

void BleGattServer::OnCharacteristicWritten(BleCharacteristic& characteristic) {
  characteristic.Invoke(BleEvent::kWritten);
}

bool BleGattServer::Notify(BleCharacteristic& characteristic, bool indicate) {
  if (!connected_ || characteristic.server_ != this ||
      characteristic.value_handle_ == 0 || !characteristic.Subscribed()) {
    return false;
  }
  if (indicate && pending_indication_) {
    return false;
  }

  uint16_t value_len = characteristic.value_len_;
  uint16_t max_value = static_cast<uint16_t>(att_mtu_ - 3);
  if (value_len > max_value) {
    value_len = max_value;
  }

  uint8_t pdu[kBleMaxAttMtu];
  pdu[0] = indicate ? kAttHandleValueIndication : kAttHandleValueNotification;
  WriteLe16(&pdu[1], characteristic.value_handle_);
  if (value_len != 0) {
    memcpy(&pdu[3], characteristic.value_, value_len);
  }
  SendAtt(pdu, static_cast<uint16_t>(3 + value_len));
  if (indicate) {
    pending_indication_ = true;
  }
  return true;
}

}  // namespace dash
