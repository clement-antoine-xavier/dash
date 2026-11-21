// DashNet - from-scratch WiFi and BLE driver for the Arduino MKR WiFi 1010.
// SPDX-License-Identifier: MIT
//
// Byte transport for the NINA firmware's BLE vHCI pipe.
//
// The module exposes the ESP32 Bluetooth controller through commands
// 0x4A..0x4F. This class turns those commands into a byte stream so the HCI
// layer above it can stay independent from the NINA framing rules.

#ifndef DASHNET_DASH_BLE_TRANSPORT_H_
#define DASHNET_DASH_BLE_TRANSPORT_H_

#include <stdint.h>

#include "dash/nina_commands.h"
#include "dash/nina_frame.h"

namespace dash {

class BleTransport {
 public:
  // The firmware's controller-to-host ring buffer is 256 bytes.
  static constexpr uint16_t kRingCapacity = 256;

  explicit BleTransport(NinaFrame& frame) : frame_(frame) {}

  // Starts the module's BT controller. Returns false if the firmware does not
  // support the BLE commands (NINA 3.0.0 or newer is required).
  bool Begin(uint32_t timeout_ms = 5000);

  // Stops the module's BT controller.
  bool End(uint32_t timeout_ms = 3000);

  // Number of HCI bytes waiting in the module. Returns -1 on a transport
  // error.
  int Available(uint32_t timeout_ms = 2000);

  // Reads up to max_len HCI bytes. Returns the number read, 0 when nothing is
  // buffered, or -1 on a transport error.
  int Read(void* out, uint16_t max_len, uint32_t timeout_ms = 3000);

  // Writes one HCI packet. The firmware only confirms that it handed the
  // packet to the controller; callers must still wait for the HCI command
  // complete/status event.
  bool Write(const void* data, uint16_t len, uint32_t timeout_ms = 3000);

  // Diagnostic code for the last Write() failure: 0 = success.
  uint8_t LastWriteStep() const { return last_write_step_; }

  NinaLink& Link() { return frame_.Link(); }

 private:
  bool ReadStatus(nina::Opcode opcode, uint8_t& status, uint32_t timeout_ms);

  NinaFrame& frame_;
  uint8_t last_write_step_ = 0;
};

}  // namespace dash

#endif  // DASHNET_DASH_BLE_TRANSPORT_H_
