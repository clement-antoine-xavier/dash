// DashNet test support - a NINA module simulator.
// SPDX-License-Identifier: MIT

#ifndef DASHNET_TEST_SIM_FAKE_NINA_H_
#define DASHNET_TEST_SIM_FAKE_NINA_H_

#include <stddef.h>
#include <stdint.h>

#include <deque>
#include <functional>
#include <map>
#include <vector>

#include "dash/nina_commands.h"
#include "dash/nina_link.h"

namespace dashtest {

// Models the byte stream behaviour of the NINA firmware: chip-select windows,
// the ACK handshake, command frame parsing (including 4-byte padding) and
// canned replies.
class FakeNina : public dash::NinaLink {
 public:
  struct Frame {
    dash::nina::Opcode cmd = static_cast<dash::nina::Opcode>(0);
    std::vector<std::vector<uint8_t>> params;
  };

  using ReplyFn =
      std::function<std::vector<std::vector<uint8_t>>(const Frame&)>;

  // --- NinaLink -----------------------------------------------------------
  bool Begin() override;
  void End() override;
  bool WaitReady(uint32_t timeout_ms) override;
  bool Select(uint32_t timeout_ms) override;
  void Deselect() override;
  uint8_t Transfer(uint8_t data) override;
  bool DataReady() override;
  uint32_t Millis() override;
  void DelayMs(uint32_t ms) override;

  // --- configuration ------------------------------------------------------
  void SetReady(bool ready) { ready_ = ready; }
  void SetSelectFails(bool fails) { select_fails_ = fails; }
  void SetDataReady(bool ready) { data_ready_ = ready; }

  void SetReply(dash::nina::Opcode cmd,
                const std::vector<std::vector<uint8_t>>& params);
  void SetStatusReply(dash::nina::Opcode cmd, uint8_t status = 0x01);
  void SetErrorReply(dash::nina::Opcode cmd);
  // Dynamic reply, e.g. for polling a status that changes over time.
  void SetHandler(dash::nina::Opcode cmd, ReplyFn fn);

  // --- BLE vHCI pipe ------------------------------------------------------
  // KBleBegin, KBleAvailable, KBleRead, KBleWrite and friends are answered
  // automatically. Tests inject controller-to-host HCI bytes with
  // QueueBleHci() and inspect the HCI packets written by the host through
  // BleWrites().
  void QueueBleHci(const std::vector<uint8_t>& bytes);
  void QueueBleHci(const uint8_t* bytes, size_t len);
  size_t BlePending() const { return ble_to_host_.size(); }
  const std::vector<std::vector<uint8_t>>& BleWrites() const {
    return ble_writes_;
  }
  bool BleBegun() const { return ble_begun_; }
  void SetBleBeginStatus(uint8_t status) { ble_begin_status_ = status; }
  // Automatically answer host HCI command packets with a successful Command
  // Complete event. Useful for tests that exercise higher layers without
  // spelling out every controller reply.
  void SetHciAutoComplete(bool enabled) { hci_auto_complete_ = enabled; }

  // --- observation --------------------------------------------------------
  const std::vector<std::vector<uint8_t>>& TxFrames() const {
    return tx_frames_;
  }
  const std::vector<Frame>& Frames() const { return frames_; }
  bool LastParseOk() const { return last_parse_ok_; }
  bool ReplyConsumed() const { return reply_consumed_; }
  size_t Transactions() const { return tx_frames_.size(); }

 private:
  void Parse();
  void QueueReply(const Frame& frame);
  void QueueBleReply(const Frame& frame);
  void QueueError();
  void QueueParams(dash::nina::Opcode cmd,
                   const std::vector<std::vector<uint8_t>>& params);

  bool begun_ = false;
  bool ready_ = true;
  bool ack_ = false;
  bool selected_ = false;
  bool select_fails_ = false;
  bool data_ready_ = false;
  bool reply_phase_ = false;
  bool reply_consumed_ = true;
  bool last_parse_ok_ = false;
  uint32_t now_ = 0;

  std::vector<uint8_t> in_;
  std::vector<uint8_t> out_;
  size_t out_pos_ = 0;

  std::map<uint8_t, std::vector<std::vector<uint8_t>>> replies_;
  std::map<uint8_t, bool> errors_;
  std::map<uint8_t, ReplyFn> handlers_;

  bool ble_begun_ = false;
  uint8_t ble_begin_status_ = 0;
  bool hci_auto_complete_ = false;
  std::deque<uint8_t> ble_to_host_;
  std::vector<std::vector<uint8_t>> ble_writes_;

  std::vector<std::vector<uint8_t>> tx_frames_;
  std::vector<Frame> frames_;
};

}  // namespace dashtest

#endif  // DASHNET_TEST_SIM_FAKE_NINA_H_
