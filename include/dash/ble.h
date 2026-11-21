// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// Public BLE entry point. This is the foundation layer: controller bring-up,
// HCI and ACL transport. GAP, GATT and the ArduinoBLE-style facades build on
// top of it.

#ifndef DASHNET_DASH_BLE_H_
#define DASHNET_DASH_BLE_H_

#include <stddef.h>
#include <stdint.h>

#include "dash/ble_advertising.h"
#include "dash/ble_gatt.h"
#include "dash/ble_gatt_client.h"
#include "dash/ble_hci.h"
#include "dash/ble_transport.h"
#include "dash/nina_link.h"

namespace dash {

constexpr uint8_t kBleMaxScanResults = 8;

// One advertising report from a central scan. Multiple reports from the same
// address (advertisement + scan response) are merged.
struct BleScanResult {
  BleAddress address;
  uint8_t address_type;
  uint8_t event_type;
  bool connectable;
  int8_t rssi;
  char name[32];
  uint8_t service_uuid_count;
  uint16_t service_uuids[4];
  uint8_t manufacturer_data_len;
  uint8_t manufacturer_data[16];
  uint8_t data_len;
  uint8_t data[31];

  BleScanResult()
      : address_type(0),
        event_type(0),
        connectable(false),
        rssi(0),
        service_uuid_count(0),
        manufacturer_data_len(0),
        data_len(0) {
    name[0] = '\0';
    for (uint8_t i = 0; i < 4; ++i) {
      service_uuids[i] = 0;
    }
    for (uint8_t i = 0; i < 16; ++i) {
      manufacturer_data[i] = 0;
    }
    for (uint8_t i = 0; i < 31; ++i) {
      data[i] = 0;
    }
  }
};

class Net;

// One Bluetooth Low Energy radio bound to the onboard NINA-W102.
//
// The radio shares the SPI link with WiFi. Begin() assumes that Net::Begin()
// already reset and identified the module; it starts the BLE controller
// without resetting the NINA again, so WiFi and BLE can coexist.
class Bluetooth {
 public:
  explicit Bluetooth(Net& net);
  explicit Bluetooth(NinaLink& link);
  Bluetooth(const Bluetooth&) = delete;
  Bluetooth& operator=(const Bluetooth&) = delete;

  // Checks the NINA firmware version, starts the BT controller and brings up
  // HCI (reset, event masks, identity, ACL buffer).
  bool Begin(uint32_t timeout_ms = 5000);

  // Stops the BT controller.
  void End();

  // True after a successful Begin().
  bool IsBegun() const { return begun_; }

  // Drains controller events. Event-driven users should call this regularly.
  void Poll(uint32_t timeout_ms = 0);

  // ---- peripheral advertising --------------------------------------------
  // The name is stored in the advertising payload. Call before Advertise().
  bool SetLocalName(const char* name);
  const char* LocalName() const { return local_name_; }
  bool SetAppearance(uint16_t appearance);
  uint16_t Appearance() const { return appearance_; }
  // Advertising interval in milliseconds; clamped to 20..10240 ms.
  bool SetAdvertisingInterval(uint16_t interval_ms);

  bool Advertise();
  bool StopAdvertising();
  bool Advertising() const { return advertising_; }
  bool Connected() const { return connected_; }
  uint16_t ConnectionHandle() const { return connection_handle_; }
  bool PeerAddress(uint8_t out[6]) const;
  uint8_t DisconnectReason() const { return disconnect_reason_; }

  // ---- GATT server --------------------------------------------------------
  // Adds a local service. Build the service and its characteristics before
  // calling this; handles are assigned in registration order.
  bool AddService(BleService& service);

  // ---- central: scanning and connections ---------------------------------
  // StartScan() is non-blocking; Scan() stops automatically after duration.
  bool StartScan(uint16_t interval_ms = 100, uint16_t window_ms = 30,
                 bool active = true);
  bool StopScan();
  int Scan(uint32_t duration_ms = 5000);
  void ClearScanResults();
  uint8_t ScanResultCount() const { return scan_count_; }
  const BleScanResult& ScanResultAt(uint8_t index) const;
  bool Scanning() const { return scanning_; }

  bool Connect(const BleScanResult& result, uint32_t timeout_ms = 10000);
  bool Connect(const BleAddress& address, uint8_t address_type,
               uint32_t timeout_ms = 10000);
  bool Disconnect(uint32_t timeout_ms = 2000);

  BleGattClient& GattClient() { return client_; }
  const BleGattClient& GattClient() const { return client_; }

  // ---- identification -----------------------------------------------------
  bool Address(uint8_t out[6]) const;
  bool AddressString(char* out, size_t cap) const;
  uint8_t HciVersion() const { return hci_.Info().hci_version; }
  uint16_t Manufacturer() const { return hci_.Info().manufacturer; }
  uint16_t AclPacketLength() const { return hci_.Info().acl_packet_length; }
  uint8_t AclPacketCount() const { return hci_.Info().acl_packet_count; }

  const char* LastError() const;

  // Escape hatch for the GAP/GATT layers and for diagnostics.
  BleHci& Hci() { return hci_; }
  BleTransport& Transport() { return transport_; }
  BleGattServer& Gatt() { return gatt_; }

 private:
  enum class Role : uint8_t { kNone, kCentral, kPeripheral };

  static void OnHciEvent(void* context, uint8_t event, const uint8_t* data,
                         uint8_t len);
  static void OnAcl(void* context, uint16_t handle, uint8_t pb_flag,
                    const uint8_t* data, uint16_t len);
  void HandleHciEvent(uint8_t event, const uint8_t* data, uint8_t len);
  void HandleAdvertisingReports(const uint8_t* data, uint8_t len);
  void ParseAdvertisingData(BleScanResult& result, const uint8_t* data,
                            uint8_t len);
  BleScanResult* FindScanResult(const BleAddress& address,
                                uint8_t address_type);

  Net* net_;
  NinaFrame frame_;
  BleTransport transport_;
  BleHci hci_;
  BleGattServer gatt_;
  BleGattClient client_;
  bool begun_;
  const char* error_;

  char local_name_[32];
  uint16_t appearance_;
  uint16_t advertising_interval_ms_;
  bool advertising_;
  bool connected_;
  bool advertise_after_disconnect_;
  bool pending_advertise_;
  uint16_t connection_handle_;
  BleAddress peer_address_;
  uint8_t disconnect_reason_;
  Role role_;
  bool scanning_;
  bool connect_failed_;
  BleScanResult scan_results_[kBleMaxScanResults];
  uint8_t scan_count_;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_H_
