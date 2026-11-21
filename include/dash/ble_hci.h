// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// HCI host core: command encoding, event dispatch and ACL framing.

#ifndef DASHNET_DASH_BLE_HCI_H_
#define DASHNET_DASH_BLE_HCI_H_

#include <stddef.h>
#include <stdint.h>

#include "dash/ble_transport.h"

namespace dash {

// Bluetooth device address in display order (most significant byte first).
struct BleAddress {
  uint8_t bytes[6];

  BleAddress() : bytes{0, 0, 0, 0, 0, 0} {}

  bool IsZero() const {
    for (uint8_t i = 0; i < 6; ++i) {
      if (bytes[i] != 0) {
        return false;
      }
    }
    return true;
  }

  // HCI transports the address least significant byte first.
  static BleAddress FromHci(const uint8_t in[6]) {
    BleAddress out;
    for (uint8_t i = 0; i < 6; ++i) {
      out.bytes[i] = in[5 - i];
    }
    return out;
  }

  // Writes "AA:BB:CC:DD:EE:FF\0" and returns the number of characters
  // written, excluding the terminator. Returns 0 if the buffer is too small.
  size_t ToString(char* out, size_t cap) const {
    if (out == nullptr || cap < 18) {
      if (out != nullptr && cap > 0) {
        out[0] = '\0';
      }
      return 0;
    }
    const char* hex = "0123456789ABCDEF";
    size_t pos = 0;
    for (uint8_t i = 0; i < 6; ++i) {
      out[pos++] = hex[(bytes[i] >> 4) & 0x0F];
      out[pos++] = hex[bytes[i] & 0x0F];
      if (i != 5) {
        out[pos++] = ':';
      }
    }
    out[pos] = '\0';
    return pos;
  }

  bool operator==(const BleAddress& other) const {
    for (uint8_t i = 0; i < 6; ++i) {
      if (bytes[i] != other.bytes[i]) {
        return false;
      }
    }
    return true;
  }

  bool operator!=(const BleAddress& other) const { return !(*this == other); }
};

// Controller identification returned by the HCI information commands.
struct BleControllerInfo {
  uint8_t hci_version;
  uint16_t hci_revision;
  uint8_t lmp_version;
  uint16_t manufacturer;
  uint16_t lmp_subversion;
  uint16_t acl_packet_length;
  uint8_t acl_packet_count;

  BleControllerInfo()
      : hci_version(0),
        hci_revision(0),
        lmp_version(0),
        manufacturer(0),
        lmp_subversion(0),
        acl_packet_length(0),
        acl_packet_count(0) {}
};

// Minimal HCI host used by the BLE layers.
//
// One command may be outstanding at a time. Poll() drains the NINA pipe and
// dispatches complete HCI packets. The class never allocates.
class BleHci {
 public:
  static constexpr uint8_t kPacketCommand = 0x01;
  static constexpr uint8_t kPacketAcl = 0x02;
  static constexpr uint8_t kPacketEvent = 0x04;

  static constexpr uint8_t kEventDisconnectionComplete = 0x05;
  static constexpr uint8_t kEventEncryptionChange = 0x08;
  static constexpr uint8_t kEventCommandComplete = 0x0E;
  static constexpr uint8_t kEventCommandStatus = 0x0F;
  static constexpr uint8_t kEventNumberOfCompletedPackets = 0x13;
  static constexpr uint8_t kEventLeMeta = 0x3E;

  // Standard HCI opcodes used by this layer.
  static constexpr uint16_t kOpcodeDisconnect = 0x0406;
  static constexpr uint16_t kOpcodeSetEventMask = 0x0C01;
  static constexpr uint16_t kOpcodeReset = 0x0C03;
  static constexpr uint16_t kOpcodeReadLocalVersion = 0x1001;
  static constexpr uint16_t kOpcodeReadBdAddr = 0x1009;
  static constexpr uint16_t kOpcodeLeSetEventMask = 0x2001;
  static constexpr uint16_t kOpcodeLeReadBufferSize = 0x2002;
  static constexpr uint16_t kOpcodeLeSetAdvertisingParameters = 0x2006;
  static constexpr uint16_t kOpcodeLeSetAdvertisingData = 0x2008;
  static constexpr uint16_t kOpcodeLeSetScanResponseData = 0x2009;
  static constexpr uint16_t kOpcodeLeSetAdvertiseEnable = 0x200A;
  static constexpr uint16_t kOpcodeLeSetScanParameters = 0x200B;
  static constexpr uint16_t kOpcodeLeSetScanEnable = 0x200C;
  static constexpr uint16_t kOpcodeLeCreateConnection = 0x200D;
  static constexpr uint16_t kOpcodeLeCreateConnectionCancel = 0x200E;

  static constexpr uint8_t kLeSubeventConnectionComplete = 0x01;
  static constexpr uint8_t kLeSubeventAdvertisingReport = 0x02;
  static constexpr uint8_t kLeSubeventEnhancedConnectionComplete = 0x0A;

  using EventHandler = void (*)(void* context, uint8_t event,
                                const uint8_t* data, uint8_t len);
  using AclHandler = void (*)(void* context, uint16_t handle, uint8_t pb_flag,
                              const uint8_t* data, uint16_t len);

  explicit BleHci(BleTransport& transport)
      : transport_(transport),
        rx_len_(0),
        response_len_(0),
        status_(0xFF),
        command_pending_(false),
        command_done_(false),
        wait_for_complete_(true),
        pending_opcode_(0),
        event_handler_(nullptr),
        event_context_(nullptr),
        acl_handler_(nullptr),
        acl_context_(nullptr),
        error_(nullptr) {}

  // Brings the controller up: reset, event masks, identity and ACL buffer
  // information.
  bool Begin(uint32_t timeout_ms = 5000);
  void End();

  bool Reset(uint32_t timeout_ms = 2000);
  bool ReadLocalVersion(BleControllerInfo& out, uint32_t timeout_ms = 2000);
  bool ReadBdAddr(BleAddress& out, uint32_t timeout_ms = 2000);
  bool SetEventMask(uint64_t mask, uint32_t timeout_ms = 2000);
  bool SetLeEventMask(uint64_t mask, uint32_t timeout_ms = 2000);
  bool ReadLeBufferSize(uint16_t& packet_length, uint8_t& packet_count,
                        uint32_t timeout_ms = 2000);
  bool LeSetAdvertisingParameters(uint16_t min_interval, uint16_t max_interval,
                                  uint8_t type, uint8_t own_address_type,
                                  uint8_t channel_map, uint8_t filter_policy,
                                  uint32_t timeout_ms = 2000);
  bool LeSetAdvertisingData(const uint8_t* data, uint8_t len,
                            uint32_t timeout_ms = 2000);
  bool LeSetScanResponseData(const uint8_t* data, uint8_t len,
                             uint32_t timeout_ms = 2000);
  bool LeSetAdvertiseEnable(bool enable, uint32_t timeout_ms = 2000);
  bool LeSetScanParameters(uint8_t scan_type, uint16_t interval,
                           uint16_t window, uint8_t own_address_type,
                           uint8_t filter_policy, uint32_t timeout_ms = 2000);
  bool LeSetScanEnable(bool enable, bool filter_duplicates,
                       uint32_t timeout_ms = 2000);
  bool LeCreateConnection(uint16_t scan_interval, uint16_t scan_window,
                          uint8_t filter_policy, uint8_t peer_address_type,
                          const uint8_t peer_address[6],
                          uint8_t own_address_type, uint16_t min_interval,
                          uint16_t max_interval, uint16_t latency,
                          uint16_t supervision_timeout, uint16_t min_ce,
                          uint16_t max_ce, uint32_t timeout_ms = 2000);
  bool LeCreateConnectionCancel(uint32_t timeout_ms = 2000);

  // Sends one HCI command and waits for its completion. Commands that answer
  // with a Command Status followed by a separate event (LE Create Connection,
  // Disconnect) must pass wait_for_complete = false.
  bool SendCommand(uint16_t opcode, const void* params, uint8_t param_len,
                   uint32_t timeout_ms = 1000, bool wait_for_complete = true);

  const uint8_t* Response() const { return response_; }
  uint8_t ResponseLength() const { return response_len_; }
  uint8_t Status() const { return status_; }

  // Sends one HCI ACL fragment. pb_flag is 0x00 (continuation), 0x01
  // (continuation of a flushed PDU) or 0x02 (start of a PDU).
  bool SendAcl(uint16_t handle, uint8_t pb_flag, const void* data, uint16_t len,
               uint32_t timeout_ms = 1000);

  // Drains the pipe and dispatches complete packets. A zero timeout performs
  // one non-blocking pass.
  void Poll(uint32_t timeout_ms = 0);
  // Processes at most one complete HCI packet. Returns false when no packet
  // was available or the transport failed.
  bool Pump();

  void SetEventHandler(EventHandler handler, void* context = nullptr) {
    event_handler_ = handler;
    event_context_ = context;
  }
  void SetAclHandler(AclHandler handler, void* context = nullptr) {
    acl_handler_ = handler;
    acl_context_ = context;
  }

  BleTransport& Transport() { return transport_; }
  const BleControllerInfo& Info() const { return info_; }
  const BleAddress& Address() const { return address_; }
  const char* LastError() const { return error_; }

 private:
  static constexpr uint16_t kRxCapacity = 1 + 4 + 255;
  static constexpr uint16_t kTxCapacity = 1 + 4 + 255;
  static constexpr uint16_t kMaxAclPayload = 255;

  int ProcessOnce();
  int ReadIntoBuffer(uint16_t want);
  void DispatchEvent(const uint8_t* packet);
  void DispatchAcl(const uint8_t* packet);
  uint32_t Millis() { return transport_.Link().Millis(); }

  BleTransport& transport_;
  uint8_t rx_[kRxCapacity];
  uint16_t rx_len_;
  uint8_t tx_[kTxCapacity];
  uint8_t response_[255];
  uint8_t response_len_;
  uint8_t status_;
  bool command_pending_;
  bool command_done_;
  bool wait_for_complete_;
  uint16_t pending_opcode_;

  EventHandler event_handler_;
  void* event_context_;
  AclHandler acl_handler_;
  void* acl_context_;

  BleControllerInfo info_;
  BleAddress address_;
  const char* error_;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_HCI_H_
