// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// Local GATT services, characteristics and the ATT server.

#ifndef DASHNET_DASH_BLE_GATT_H_
#define DASHNET_DASH_BLE_GATT_H_

#include <stddef.h>
#include <stdint.h>

#include "dash/ble_hci.h"
#include "dash/ble_uuid.h"

namespace dash {

constexpr uint8_t kBleMaxValueLength = 32;
constexpr uint8_t kBleMaxCharacteristicsPerService = 8;
constexpr uint8_t kBleMaxServices = 8;
constexpr uint8_t kBleMaxCharacteristics = 16;
constexpr uint8_t kBleMaxAttributes = 64;
constexpr uint16_t kBleMaxAttMtu = 247;

enum class BleProperty : uint8_t {
  kBroadcast = 0x01,
  kRead = 0x02,
  kWriteWithoutResponse = 0x04,
  kWrite = 0x08,
  kNotify = 0x10,
  kIndicate = 0x20,
  kAuthenticatedSignedWrites = 0x40,
  kExtendedProperties = 0x80,
};

constexpr BleProperty operator|(BleProperty a, BleProperty b) {
  return static_cast<BleProperty>(static_cast<uint8_t>(a) |
                                  static_cast<uint8_t>(b));
}

constexpr bool HasProperty(BleProperty value, BleProperty bit) {
  return (static_cast<uint8_t>(value) & static_cast<uint8_t>(bit)) != 0;
}

enum class BleEvent : uint8_t {
  kWritten,
  kRead,
  kSubscribed,
  kUnsubscribed,
};

class BleGattServer;
class BleService;
class BleCharacteristic;

using BleEventHandler = void (*)(void* context,
                                 BleCharacteristic& characteristic);

// One local characteristic. Values are stored in a fixed 32-byte buffer.
class BleCharacteristic {
 public:
  BleCharacteristic(const char* uuid, BleProperty properties,
                    uint16_t max_len = 20);
  BleCharacteristic(const BleCharacteristic&) = delete;
  BleCharacteristic& operator=(const BleCharacteristic&) = delete;

  bool IsValid() const { return uuid_.IsValid(); }
  const BleUuid& Uuid() const { return uuid_; }
  BleProperty Properties() const {
    return static_cast<BleProperty>(properties_);
  }
  bool Has(BleProperty property) const {
    return HasProperty(Properties(), property);
  }

  uint16_t ValueHandle() const { return value_handle_; }
  const uint8_t* Value() const { return value_; }
  uint16_t ValueLength() const { return value_len_; }
  bool SetValue(const void* data, uint16_t len);

  bool Notify();
  bool Indicate();
  bool Subscribed() const;

  void SetEventHandler(BleEvent event, BleEventHandler handler,
                       void* context = nullptr);

  // Used by the GATT server; public so applications can inspect the state.
  uint16_t MaxValueLength() const { return max_len_; }

 private:
  friend class BleService;
  friend class BleGattServer;

  void Invoke(BleEvent event);

  BleUuid uuid_;
  uint8_t properties_;
  uint8_t value_[kBleMaxValueLength];
  uint16_t value_len_;
  uint16_t max_len_;

  uint8_t declaration_[19];
  uint8_t declaration_len_;
  uint8_t cccd_[2];

  BleGattServer* server_;
  uint16_t value_handle_;
  uint8_t index_;

  BleEventHandler written_handler_;
  void* written_context_;
  BleEventHandler read_handler_;
  void* read_context_;
  BleEventHandler subscribed_handler_;
  void* subscribed_context_;
  BleEventHandler unsubscribed_handler_;
  void* unsubscribed_context_;
};

// One local service. Add characteristics before AddService().
class BleService {
 public:
  explicit BleService(const char* uuid);
  BleService(const BleService&) = delete;
  BleService& operator=(const BleService&) = delete;

  bool IsValid() const { return uuid_.IsValid(); }
  const BleUuid& Uuid() const { return uuid_; }
  bool AddCharacteristic(BleCharacteristic& characteristic);

  uint8_t CharacteristicCount() const { return characteristic_count_; }
  BleCharacteristic* CharacteristicAt(uint8_t index) const;

 private:
  friend class BleGattServer;

  BleUuid uuid_;
  BleCharacteristic* characteristics_[kBleMaxCharacteristicsPerService];
  uint8_t characteristic_count_;
  uint8_t declaration_[16];
  uint8_t declaration_len_;
  uint16_t start_handle_;
  uint16_t end_handle_;
  BleGattServer* server_;
};

// ATT server and local attribute table. One instance is owned by Bluetooth.
class BleGattServer {
 public:
  explicit BleGattServer(BleHci& hci);
  BleGattServer(const BleGattServer&) = delete;
  BleGattServer& operator=(const BleGattServer&) = delete;

  bool AddService(BleService& service);
  uint8_t ServiceCount() const { return service_count_; }
  const BleUuid& ServiceUuidAt(uint8_t index) const;

  void SetDeviceName(const char* name);
  void SetAppearance(uint16_t appearance);

  void OnConnect(uint16_t handle);
  void OnDisconnect();
  void OnAcl(uint16_t handle, uint8_t pb_flag, const uint8_t* data,
             uint16_t len);

  bool Notify(BleCharacteristic& characteristic, bool indicate);

  uint16_t Mtu() const { return att_mtu_; }
  bool Connected() const { return connected_; }
  uint16_t ConnectionHandle() const { return connection_handle_; }

 private:
  enum class Kind : uint8_t {
    kService,
    kCharacteristicDeclaration,
    kCharacteristicValue,
    kCccd,
  };

  struct Attribute {
    uint16_t handle;
    Kind kind;
    BleUuid uuid;
    uint8_t properties;
    uint8_t* value;
    uint16_t len;
    uint16_t* dynamic_len;
    uint16_t max_len;
    bool readable;
    bool writable;
    BleCharacteristic* characteristic;
    BleService* service;

    uint16_t Length() const {
      return dynamic_len != nullptr ? *dynamic_len : len;
    }
  };

  bool BuildGapService();
  Attribute* AddAttribute(Kind kind, const BleUuid& uuid, uint8_t properties,
                          uint8_t* value, uint16_t len, uint16_t* dynamic_len,
                          uint16_t max_len, bool readable, bool writable,
                          BleCharacteristic* characteristic,
                          BleService* service);
  Attribute* FindAttribute(uint16_t handle);
  Attribute* FindCharacteristicValue(uint16_t handle);

  void ProcessL2cap();
  void HandleAtt(const uint8_t* pdu, uint16_t len);
  void HandleRead(uint16_t handle, uint16_t offset);
  void HandleWrite(uint16_t handle, const uint8_t* value, uint16_t len,
                   bool with_response);
  void HandleFindInformation(uint16_t start, uint16_t end);
  void HandleReadByGroupType(uint16_t start, uint16_t end,
                             const BleUuid& group_type);
  void HandleReadByType(uint16_t start, uint16_t end, const BleUuid& type);
  void HandleExchangeMtu(uint16_t client_mtu);
  void HandleCccdWrite(BleCharacteristic& characteristic, uint16_t value);
  void SendError(uint8_t request, uint16_t handle, uint8_t error);
  void SendAtt(const uint8_t* pdu, uint16_t len);
  void SendL2cap(uint16_t cid, const uint8_t* payload, uint16_t len);
  void OnCharacteristicWritten(BleCharacteristic& characteristic);

  BleHci& hci_;
  Attribute attributes_[kBleMaxAttributes];
  uint8_t attribute_count_;
  uint16_t next_handle_;

  BleService* services_[kBleMaxServices];
  uint8_t service_count_;
  BleCharacteristic* characteristics_[kBleMaxCharacteristics];
  uint8_t characteristic_count_;

  bool connected_;
  uint16_t connection_handle_;
  uint16_t att_mtu_;
  bool pending_indication_;

  uint8_t l2cap_rx_[512];
  uint16_t l2cap_rx_len_;
  uint16_t l2cap_expected_;
  uint8_t l2cap_tx_[512];
  uint8_t att_response_[kBleMaxAttMtu];

  // Generic Access service, registered like any other service.
  BleService gap_service_;
  BleCharacteristic gap_name_;
  BleCharacteristic gap_appearance_;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_GATT_H_
