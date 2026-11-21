// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT

#include "dash/ble.h"

#include <string.h>

#include "dash/dash_net.h"

namespace dash {
namespace {

// Returns the major part of "3.0.2", or -1 when the string is not a version.
int MajorVersion(const char* version) {
  if (version == nullptr || *version == '\0') {
    return -1;
  }
  int major = 0;
  int digits = 0;
  while (*version >= '0' && *version <= '9') {
    major = major * 10 + (*version - '0');
    ++version;
    ++digits;
    if (digits > 3) {
      return -1;
    }
  }
  return digits == 0 ? -1 : major;
}

constexpr int kBleFirmwareMajor = 3;
constexpr uint16_t kDefaultAdvertisingIntervalMs = 100;
constexpr uint16_t kMinAdvertisingIntervalMs = 20;
constexpr uint16_t kMaxAdvertisingIntervalMs = 10240;

// HCI advertising intervals are in 0.625 ms units.
uint16_t AdvertisingUnits(uint16_t interval_ms) {
  const uint32_t units = (static_cast<uint32_t>(interval_ms) * 8 + 2) / 5;
  if (units < 0x0020) {
    return 0x0020;
  }
  if (units > 0x4000) {
    return 0x4000;
  }
  return static_cast<uint16_t>(units);
}

}  // namespace

Bluetooth::Bluetooth(Net& net)
    : net_(&net),
      frame_(net.Link()),
      transport_(frame_),
      hci_(transport_),
      gatt_(hci_),
      client_(hci_),
      begun_(false),
      error_(nullptr),
      appearance_(0),
      advertising_interval_ms_(kDefaultAdvertisingIntervalMs),
      advertising_(false),
      connected_(false),
      advertise_after_disconnect_(false),
      pending_advertise_(false),
      connection_handle_(0),
      disconnect_reason_(0),
      role_(Role::kNone),
      scanning_(false),
      connect_failed_(false),
      scan_count_(0) {
  local_name_[0] = '\0';
  hci_.SetEventHandler(&Bluetooth::OnHciEvent, this);
  hci_.SetAclHandler(&Bluetooth::OnAcl, this);
}

Bluetooth::Bluetooth(NinaLink& link)
    : net_(nullptr),
      frame_(link),
      transport_(frame_),
      hci_(transport_),
      gatt_(hci_),
      client_(hci_),
      begun_(false),
      error_(nullptr),
      appearance_(0),
      advertising_interval_ms_(kDefaultAdvertisingIntervalMs),
      advertising_(false),
      connected_(false),
      advertise_after_disconnect_(false),
      pending_advertise_(false),
      connection_handle_(0),
      disconnect_reason_(0),
      role_(Role::kNone),
      scanning_(false),
      connect_failed_(false),
      scan_count_(0) {
  local_name_[0] = '\0';
  hci_.SetEventHandler(&Bluetooth::OnHciEvent, this);
  hci_.SetAclHandler(&Bluetooth::OnAcl, this);
}

bool Bluetooth::Begin(uint32_t timeout_ms) {
  if (begun_) {
    return true;
  }
  error_ = nullptr;

  if (net_ != nullptr &&
      MajorVersion(net_->FirmwareVersion()) < kBleFirmwareMajor) {
    error_ = "NINA firmware 3.0.0 or newer is required for BLE";
    return false;
  }

  if (!hci_.Begin(timeout_ms)) {
    error_ = hci_.LastError();
    return false;
  }
  advertising_ = false;
  connected_ = false;
  advertise_after_disconnect_ = false;
  pending_advertise_ = false;
  connection_handle_ = 0;
  disconnect_reason_ = 0;
  peer_address_ = BleAddress();
  role_ = Role::kNone;
  scanning_ = false;
  connect_failed_ = false;
  scan_count_ = 0;
  gatt_.OnDisconnect();
  client_.OnDisconnect();
  begun_ = true;
  return true;
}

void Bluetooth::End() {
  if (begun_) {
    scanning_ = false;
    gatt_.OnDisconnect();
    client_.OnDisconnect();
    hci_.End();
    begun_ = false;
    advertising_ = false;
    connected_ = false;
    advertise_after_disconnect_ = false;
    pending_advertise_ = false;
    role_ = Role::kNone;
  }
}

void Bluetooth::Poll(uint32_t timeout_ms) {
  if (!begun_) {
    return;
  }
  hci_.Poll(timeout_ms);
  if (pending_advertise_) {
    pending_advertise_ = false;
    if (!connected_) {
      Advertise();
    }
  }
}

bool Bluetooth::SetLocalName(const char* name) {
  if (name == nullptr) {
    return false;
  }
  const bool restart = advertising_;
  if (restart && !StopAdvertising()) {
    return false;
  }

  size_t i = 0;
  while (name[i] != '\0' && i < sizeof(local_name_) - 1) {
    local_name_[i] = name[i];
    ++i;
  }
  local_name_[i] = '\0';
  gatt_.SetDeviceName(local_name_);

  if (restart) {
    return Advertise();
  }
  return true;
}

bool Bluetooth::SetAppearance(uint16_t appearance) {
  const bool restart = advertising_;
  if (restart && !StopAdvertising()) {
    return false;
  }
  appearance_ = appearance;
  gatt_.SetAppearance(appearance);
  if (restart) {
    return Advertise();
  }
  return true;
}

bool Bluetooth::SetAdvertisingInterval(uint16_t interval_ms) {
  if (interval_ms < kMinAdvertisingIntervalMs) {
    interval_ms = kMinAdvertisingIntervalMs;
  } else if (interval_ms > kMaxAdvertisingIntervalMs) {
    interval_ms = kMaxAdvertisingIntervalMs;
  }

  const bool restart = advertising_;
  if (restart && !StopAdvertising()) {
    return false;
  }
  advertising_interval_ms_ = interval_ms;
  if (restart) {
    return Advertise();
  }
  return true;
}

bool Bluetooth::Advertise() {
  if (!begun_ || connected_) {
    return false;
  }

  BleAdvertisingData data;
  data.AddFlags();
  if (appearance_ != 0) {
    data.AddAppearance(appearance_);
  }
  for (uint8_t i = 0; i < gatt_.ServiceCount(); ++i) {
    const BleUuid& uuid = gatt_.ServiceUuidAt(i);
    if (uuid.Is16Bit() && uuid.Value16() != 0x1800 &&
        uuid.Value16() != 0x1801) {
      data.AddServiceUuid16(uuid.Value16());
    }
  }
  if (local_name_[0] != '\0') {
    data.AddLocalName(local_name_);
  }

  uint8_t payload[BleAdvertisingData::kMaxLength];
  memset(payload, 0, sizeof(payload));
  if (data.Length() != 0) {
    memcpy(payload, data.Data(), data.Length());
  }

  const uint16_t interval = AdvertisingUnits(advertising_interval_ms_);
  if (!hci_.LeSetAdvertisingParameters(interval, interval, 0x00, 0x00, 0x07,
                                       0x00)) {
    return false;
  }
  if (!hci_.LeSetAdvertisingData(payload, data.Length())) {
    return false;
  }
  if (!hci_.LeSetAdvertiseEnable(true)) {
    return false;
  }

  advertising_ = true;
  advertise_after_disconnect_ = true;
  return true;
}

bool Bluetooth::StopAdvertising() {
  if (begun_ && advertising_) {
    if (!hci_.LeSetAdvertiseEnable(false)) {
      return false;
    }
  }
  advertising_ = false;
  advertise_after_disconnect_ = false;
  return true;
}

bool Bluetooth::PeerAddress(uint8_t out[6]) const {
  if (!connected_ || out == nullptr) {
    return false;
  }
  for (uint8_t i = 0; i < 6; ++i) {
    out[i] = peer_address_.bytes[i];
  }
  return true;
}

void Bluetooth::OnHciEvent(void* context, uint8_t event, const uint8_t* data,
                           uint8_t len) {
  static_cast<Bluetooth*>(context)->HandleHciEvent(event, data, len);
}

void Bluetooth::HandleHciEvent(uint8_t event, const uint8_t* data,
                               uint8_t len) {
  if (event == BleHci::kEventLeMeta && len >= 1 &&
      data[0] == BleHci::kLeSubeventAdvertisingReport) {
    HandleAdvertisingReports(&data[1], static_cast<uint8_t>(len - 1));
    return;
  }

  if (event == BleHci::kEventLeMeta && len >= 19 &&
      (data[0] == BleHci::kLeSubeventConnectionComplete ||
       data[0] == BleHci::kLeSubeventEnhancedConnectionComplete)) {
    const bool enhanced =
        data[0] == BleHci::kLeSubeventEnhancedConnectionComplete;
    if (enhanced && len < 31) {
      return;
    }
    const uint8_t* p = &data[1];
    const uint8_t status = p[0];
    if (status != 0) {
      connect_failed_ = true;
      return;
    }
    const uint16_t handle =
        static_cast<uint16_t>(p[1] | (static_cast<uint16_t>(p[2]) << 8));
    const uint8_t role = p[3];
    connected_ = true;
    connection_handle_ = handle;
    peer_address_ = BleAddress::FromHci(&p[5]);
    disconnect_reason_ = 0;
    if (role == 0x00) {
      role_ = Role::kCentral;
      advertise_after_disconnect_ = false;
      advertising_ = false;
      gatt_.OnDisconnect();
      client_.OnConnect(handle);
    } else {
      role_ = Role::kPeripheral;
      advertise_after_disconnect_ = advertising_;
      advertising_ = false;
      client_.OnDisconnect();
      gatt_.OnConnect(handle);
    }
    return;
  }

  if (event == BleHci::kEventDisconnectionComplete && len >= 4) {
    const uint16_t handle =
        static_cast<uint16_t>(data[1] | (static_cast<uint16_t>(data[2]) << 8));
    if (connected_ && handle == connection_handle_) {
      connected_ = false;
      connection_handle_ = 0;
      disconnect_reason_ = data[3];
      gatt_.OnDisconnect();
      client_.OnDisconnect();
      role_ = Role::kNone;
      if (advertise_after_disconnect_) {
        pending_advertise_ = true;
      }
    }
  }
}

bool Bluetooth::AddService(BleService& service) {
  return gatt_.AddService(service);
}

void Bluetooth::OnAcl(void* context, uint16_t handle, uint8_t pb_flag,
                      const uint8_t* data, uint16_t len) {
  Bluetooth* bluetooth = static_cast<Bluetooth*>(context);
  if (bluetooth->role_ == Role::kCentral) {
    bluetooth->client_.OnAcl(handle, pb_flag, data, len);
  } else {
    bluetooth->gatt_.OnAcl(handle, pb_flag, data, len);
  }
}

bool Bluetooth::StartScan(uint16_t interval_ms, uint16_t window_ms,
                          bool active) {
  if (!begun_ || connected_) {
    return false;
  }
  if (scanning_ && !StopScan()) {
    return false;
  }
  if (advertising_) {
    StopAdvertising();
  }
  ClearScanResults();

  uint16_t interval = AdvertisingUnits(interval_ms);
  uint16_t window = AdvertisingUnits(window_ms);
  if (window > interval) {
    window = interval;
  }
  if (!hci_.LeSetScanParameters(active ? 0x01 : 0x00, interval, window, 0x00,
                                0x00)) {
    return false;
  }
  if (!hci_.LeSetScanEnable(true, true)) {
    return false;
  }
  scanning_ = true;
  return true;
}

bool Bluetooth::StopScan() {
  if (!begun_ || !scanning_) {
    scanning_ = false;
    return true;
  }
  for (uint8_t attempt = 0; attempt < 5; ++attempt) {
    hci_.Poll(0);
    if (hci_.LeSetScanEnable(false, false)) {
      scanning_ = false;
      return true;
    }
    for (uint8_t drain = 0; drain < 5; ++drain) {
      hci_.Poll(10);
    }
    hci_.Transport().Link().DelayMs(50);
  }
  return false;
}

int Bluetooth::Scan(uint32_t duration_ms) {
  if (!StartScan()) {
    return -1;
  }
  const uint32_t start = hci_.Transport().Link().Millis();
  while (static_cast<uint32_t>(hci_.Transport().Link().Millis() - start) <
         duration_ms) {
    hci_.Poll(10);
  }
  StopScan();
  return static_cast<int>(scan_count_);
}

void Bluetooth::ClearScanResults() { scan_count_ = 0; }

const BleScanResult& Bluetooth::ScanResultAt(uint8_t index) const {
  static const BleScanResult kInvalid;
  if (index >= scan_count_) {
    return kInvalid;
  }
  return scan_results_[index];
}

BleScanResult* Bluetooth::FindScanResult(const BleAddress& address,
                                         uint8_t address_type) {
  for (uint8_t i = 0; i < scan_count_; ++i) {
    if (scan_results_[i].address == address &&
        scan_results_[i].address_type == address_type) {
      return &scan_results_[i];
    }
  }
  return nullptr;
}

void Bluetooth::HandleAdvertisingReports(const uint8_t* data, uint8_t len) {
  if (len < 1) {
    return;
  }
  const uint8_t reports = data[0];
  uint8_t pos = 1;
  for (uint8_t report = 0; report < reports; ++report) {
    if (static_cast<uint16_t>(pos) + 10 > len) {
      return;
    }
    const uint8_t event_type = data[pos];
    const uint8_t address_type = data[pos + 1];
    const uint8_t data_len = data[pos + 8];
    if (static_cast<uint16_t>(pos) + 10 + data_len > len) {
      return;
    }
    const uint8_t* advertising_data = &data[pos + 9];
    const int8_t rssi = static_cast<int8_t>(data[pos + 9 + data_len]);

    BleAddress address = BleAddress::FromHci(&data[pos + 2]);
    BleScanResult* result = FindScanResult(address, address_type);
    const bool is_new = result == nullptr;
    if (is_new) {
      if (scan_count_ >= kBleMaxScanResults) {
        return;
      }
      result = &scan_results_[scan_count_++];
      *result = BleScanResult();
      result->address = address;
      result->address_type = address_type;
    }

    const bool scan_response = event_type == 0x04;
    if (is_new || !scan_response) {
      result->event_type = event_type;
      result->connectable = (event_type == 0x00 || event_type == 0x01);
      result->data_len = data_len > 31 ? 31 : data_len;
      for (uint8_t i = 0; i < result->data_len; ++i) {
        result->data[i] = advertising_data[i];
      }
    }
    result->rssi = rssi;
    ParseAdvertisingData(*result, advertising_data, data_len);
    pos = static_cast<uint8_t>(pos + 10 + data_len);
  }
}

void Bluetooth::ParseAdvertisingData(BleScanResult& result, const uint8_t* data,
                                     uint8_t len) {
  uint8_t pos = 0;
  while (static_cast<uint16_t>(pos) + 1 < len) {
    const uint8_t field_len = data[pos];
    if (field_len == 0 || static_cast<uint16_t>(pos) + 1 + field_len > len) {
      break;
    }
    const uint8_t type = data[pos + 1];
    const uint8_t* value = &data[pos + 2];
    const uint8_t value_len = static_cast<uint8_t>(field_len - 1);

    if (type == 0x08 || type == 0x09) {
      const uint8_t name_len = value_len > 31 ? 31 : value_len;
      for (uint8_t i = 0; i < name_len; ++i) {
        result.name[i] = static_cast<char>(value[i]);
      }
      result.name[name_len] = '\0';
    } else if (type == 0x02 || type == 0x03) {
      for (uint8_t i = 0; i + 1 < value_len && result.service_uuid_count < 4;
           i = static_cast<uint8_t>(i + 2)) {
        const uint16_t uuid = static_cast<uint16_t>(
            value[i] | (static_cast<uint16_t>(value[i + 1]) << 8));
        bool duplicate = false;
        for (uint8_t j = 0; j < result.service_uuid_count; ++j) {
          if (result.service_uuids[j] == uuid) {
            duplicate = true;
            break;
          }
        }
        if (!duplicate) {
          result.service_uuids[result.service_uuid_count++] = uuid;
        }
      }
    } else if (type == 0xFF) {
      uint8_t copy_len = value_len > 16 ? 16 : value_len;
      result.manufacturer_data_len = copy_len;
      for (uint8_t i = 0; i < copy_len; ++i) {
        result.manufacturer_data[i] = value[i];
      }
    }
    pos = static_cast<uint8_t>(pos + 1 + field_len);
  }
}

bool Bluetooth::Connect(const BleScanResult& result, uint32_t timeout_ms) {
  return Connect(result.address, result.address_type, timeout_ms);
}

bool Bluetooth::Connect(const BleAddress& address, uint8_t address_type,
                        uint32_t timeout_ms) {
  if (!begun_ || connected_ || address.IsZero()) {
    return false;
  }
  if (scanning_) {
    StopScan();
  }
  if (scanning_) {
    error_ = "could not stop scan";
    return false;
  }
  if (advertising_) {
    StopAdvertising();
  }

  connect_failed_ = false;
  uint8_t peer[6];
  for (uint8_t i = 0; i < 6; ++i) {
    peer[i] = address.bytes[5 - i];
  }
  if (!hci_.LeCreateConnection(AdvertisingUnits(100), AdvertisingUnits(50),
                               0x00, address_type, peer, 0x00, 0x0018, 0x0028,
                               0x0000, 0x002A, 0x0000, 0x0000)) {
    return false;
  }

  const uint32_t start = hci_.Transport().Link().Millis();
  while (!connected_ && !connect_failed_ &&
         static_cast<uint32_t>(hci_.Transport().Link().Millis() - start) <
             timeout_ms) {
    hci_.Poll(10);
  }
  if (!connected_) {
    hci_.LeCreateConnectionCancel();
    error_ = "connection timeout";
    return false;
  }
  if (role_ != Role::kCentral) {
    error_ = "connected in peripheral role";
    return false;
  }
  return true;
}

bool Bluetooth::Disconnect(uint32_t timeout_ms) {
  if (!begun_ || !connected_) {
    return true;
  }
  uint8_t params[2];
  params[0] = static_cast<uint8_t>(connection_handle_ & 0xFF);
  params[1] = static_cast<uint8_t>(connection_handle_ >> 8);
  if (!hci_.SendCommand(BleHci::kOpcodeDisconnect, params, sizeof(params), 2000,
                        false)) {
    return false;
  }
  const uint32_t start = hci_.Transport().Link().Millis();
  while (connected_ && static_cast<uint32_t>(hci_.Transport().Link().Millis() -
                                             start) < timeout_ms) {
    hci_.Poll(10);
  }
  return !connected_;
}

bool Bluetooth::Address(uint8_t out[6]) const {
  if (!begun_ || out == nullptr || hci_.Address().IsZero()) {
    return false;
  }
  for (uint8_t i = 0; i < 6; ++i) {
    out[i] = hci_.Address().bytes[i];
  }
  return true;
}

bool Bluetooth::AddressString(char* out, size_t cap) const {
  if (!begun_ || out == nullptr || hci_.Address().IsZero()) {
    return false;
  }
  return hci_.Address().ToString(out, cap) != 0;
}

const char* Bluetooth::LastError() const {
  if (error_ != nullptr) {
    return error_;
  }
  return hci_.LastError();
}

}  // namespace dash
