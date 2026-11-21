// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// GATT client: service/characteristic discovery, read, write and subscribe.

#ifndef DASHNET_DASH_BLE_GATT_CLIENT_H_
#define DASHNET_DASH_BLE_GATT_CLIENT_H_

#include <stdint.h>

#include "dash/ble_gatt.h"
#include "dash/ble_hci.h"
#include "dash/ble_uuid.h"

namespace dash {

constexpr uint8_t kBleMaxRemoteServices = 8;
constexpr uint8_t kBleMaxRemoteCharacteristics = 16;

struct BleRemoteService {
  BleUuid uuid;
  uint16_t start_handle;
  uint16_t end_handle;

  BleRemoteService() : start_handle(0), end_handle(0) {}
};

struct BleRemoteCharacteristic {
  BleUuid uuid;
  uint8_t properties;
  uint16_t value_handle;
  uint16_t cccd_handle;
  uint8_t value[kBleMaxValueLength];
  uint16_t value_len;
  uint8_t service_index;

  BleRemoteCharacteristic()
      : properties(0),
        value_handle(0),
        cccd_handle(0),
        value_len(0),
        service_index(0) {
    for (uint8_t i = 0; i < kBleMaxValueLength; ++i) {
      value[i] = 0;
    }
  }
};

using BleRemoteValueHandler = void (*)(void* context,
                                       BleRemoteCharacteristic& characteristic);

class BleGattClient {
 public:
  explicit BleGattClient(BleHci& hci);

  void OnConnect(uint16_t handle);
  void OnDisconnect();
  void OnAcl(uint16_t handle, uint8_t pb_flag, const uint8_t* data,
             uint16_t len);

  bool Discover(uint32_t timeout_ms = 5000);
  bool DiscoverServices(uint32_t timeout_ms = 5000);
  bool DiscoverCharacteristics(uint32_t timeout_ms = 5000);

  uint8_t ServiceCount() const { return service_count_; }
  const BleRemoteService& ServiceAt(uint8_t index) const;
  uint8_t CharacteristicCount() const { return characteristic_count_; }
  BleRemoteCharacteristic* CharacteristicAt(uint8_t index);
  const BleRemoteCharacteristic* CharacteristicAt(uint8_t index) const;
  BleRemoteCharacteristic* FindCharacteristic(const char* service_uuid,
                                              const char* characteristic_uuid);
  const BleRemoteCharacteristic* FindCharacteristic(
      const char* service_uuid, const char* characteristic_uuid) const;

  bool Read(BleRemoteCharacteristic& characteristic,
            uint32_t timeout_ms = 3000);
  bool Write(BleRemoteCharacteristic& characteristic, const void* data,
             uint16_t len, bool with_response = true,
             uint32_t timeout_ms = 3000);
  bool Subscribe(BleRemoteCharacteristic& characteristic, bool enable = true,
                 uint32_t timeout_ms = 3000);

  uint16_t Mtu() const { return att_mtu_; }
  bool Connected() const { return connected_; }
  uint16_t ConnectionHandle() const { return connection_handle_; }
  uint32_t RequestsSent() const { return requests_sent_; }
  uint32_t ResponsesReceived() const { return responses_received_; }
  uint8_t LastRequestOpcode() const { return last_request_opcode_; }
  uint8_t LastResponseOpcode() const { return response_opcode_; }

  void SetValueHandler(BleRemoteValueHandler handler, void* context = nullptr) {
    value_handler_ = handler;
    value_context_ = context;
  }

 private:
  bool ExchangeMtu(uint32_t timeout_ms);
  bool SendRequest(const uint8_t* pdu, uint16_t len, uint8_t expected_opcode,
                   uint32_t timeout_ms);
  void HandleAtt(const uint8_t* pdu, uint16_t len);
  void SendL2cap(const uint8_t* payload, uint16_t len);
  void SendConfirmation(uint16_t handle);
  void AddService(const BleUuid& uuid, uint16_t start, uint16_t end);
  void AddCharacteristic(const BleUuid& uuid, uint8_t properties,
                         uint16_t value_handle, uint8_t service_index);
  void ClearDiscoveries();

  BleHci& hci_;
  bool connected_;
  uint16_t connection_handle_;
  uint16_t att_mtu_;

  BleRemoteService services_[kBleMaxRemoteServices];
  uint8_t service_count_;
  BleRemoteCharacteristic characteristics_[kBleMaxRemoteCharacteristics];
  uint8_t characteristic_count_;

  uint8_t response_[kBleMaxAttMtu];
  uint16_t response_len_;
  uint8_t response_opcode_;
  bool response_ready_;
  uint32_t requests_sent_;
  uint32_t responses_received_;
  uint8_t last_request_opcode_;

  uint8_t l2cap_rx_[512];
  uint16_t l2cap_rx_len_;
  uint16_t l2cap_expected_;
  uint8_t l2cap_tx_[512];

  BleRemoteValueHandler value_handler_;
  void* value_context_;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_GATT_CLIENT_H_
