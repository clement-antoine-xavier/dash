// DashNet - native unit tests for the public BLE entry point.
// SPDX-License-Identifier: MIT

#include "dash/ble.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "sim/fake_nina.h"

namespace {

int g_failures = 0;

#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                               \
    }                                                             \
  } while (0)

using dash::BleHci;
using dash::Bluetooth;
using dashtest::FakeNina;
using Bytes = std::vector<uint8_t>;

Bytes Event(uint8_t code, const Bytes& params) {
  Bytes packet = {0x04, code, static_cast<uint8_t>(params.size())};
  packet.insert(packet.end(), params.begin(), params.end());
  return packet;
}

Bytes CommandComplete(uint16_t opcode, uint8_t status,
                      const Bytes& return_params = Bytes()) {
  Bytes params = {1, static_cast<uint8_t>(opcode & 0xFF),
                  static_cast<uint8_t>(opcode >> 8), status};
  params.insert(params.end(), return_params.begin(), return_params.end());
  return Event(0x0E, params);
}

Bytes LeConnectionComplete(uint16_t handle, const uint8_t peer[6]) {
  Bytes params = {
      BleHci::kLeSubeventConnectionComplete,
      0x00,  // status
      static_cast<uint8_t>(handle & 0xFF),
      static_cast<uint8_t>(handle >> 8),
      0x01,  // role: peripheral
      0x00,  // peer address type: public
  };
  params.insert(params.end(), peer, peer + 6);
  const uint8_t tail[] = {0x28, 0x00, 0x00, 0x00, 0xC8, 0x00, 0x00};
  params.insert(params.end(), tail, tail + sizeof(tail));
  return Event(BleHci::kEventLeMeta, params);
}

Bytes LeEnhancedConnectionComplete(uint16_t handle, const uint8_t peer[6]) {
  Bytes params = {
      BleHci::kLeSubeventEnhancedConnectionComplete,
      0x00,  // status
      static_cast<uint8_t>(handle & 0xFF),
      static_cast<uint8_t>(handle >> 8),
      0x01,  // role: peripheral
      0x00,  // peer address type: public
  };
  params.insert(params.end(), peer, peer + 6);
  const uint8_t zeros[12] = {0};
  params.insert(params.end(), zeros, zeros + sizeof(zeros));
  const uint8_t tail[] = {0x28, 0x00, 0x00, 0x00, 0xC8, 0x00, 0x00};
  params.insert(params.end(), tail, tail + sizeof(tail));
  return Event(BleHci::kEventLeMeta, params);
}

Bytes DisconnectionComplete(uint16_t handle, uint8_t reason) {
  const Bytes params = {0x00, static_cast<uint8_t>(handle & 0xFF),
                        static_cast<uint8_t>(handle >> 8), reason};
  return Event(BleHci::kEventDisconnectionComplete, params);
}

void QueueBeginReplies(FakeNina& sim) {
  sim.QueueBleHci(CommandComplete(0x0C03, 0));
  sim.QueueBleHci(CommandComplete(
      0x1001, 0, {0x09, 0x34, 0x12, 0x09, 0x02, 0x00, 0x00, 0x00}));
  sim.QueueBleHci(CommandComplete(0x0C01, 0));
  sim.QueueBleHci(CommandComplete(0x2001, 0));
  sim.QueueBleHci(
      CommandComplete(0x1009, 0, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}));
  sim.QueueBleHci(CommandComplete(0x2002, 0, {0xFB, 0x00, 0x04}));
}

void TestBeginAndIdentity() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);

  uint8_t address[6] = {0};
  CHECK(!ble.Address(address));
  CHECK(!ble.IsBegun());

  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  CHECK(ble.IsBegun());
  CHECK(sim.BleBegun());

  CHECK(ble.Address(address));
  CHECK(address[0] == 0x06);
  CHECK(address[5] == 0x01);

  char text[18];
  CHECK(ble.AddressString(text, sizeof(text)));
  CHECK(std::strcmp(text, "06:05:04:03:02:01") == 0);
  CHECK(!ble.AddressString(text, 8));

  CHECK(ble.HciVersion() == 0x09);
  CHECK(ble.Manufacturer() == 0x0002);
  CHECK(ble.AclPacketLength() == 251);
  CHECK(ble.AclPacketCount() == 4);

  ble.End();
  CHECK(!ble.IsBegun());
  CHECK(!sim.BleBegun());
}

void TestBeginFailure() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);

  sim.SetErrorReply(dash::nina::Opcode::kBleBegin);
  CHECK(!ble.Begin());
  CHECK(!ble.IsBegun());
  CHECK(ble.LastError() != nullptr);
}

void TestPollWithoutBegin() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  ble.Poll();
  CHECK(sim.Transactions() == 0);
}

void TestAdvertisingConnectionAndRestart() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);

  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);

  CHECK(ble.SetLocalName("Dash"));
  CHECK(ble.Advertise());
  CHECK(ble.Advertising());
  CHECK(sim.BleWrites().size() == 9);

  const Bytes& advertising_data = sim.BleWrites()[7];
  CHECK(advertising_data.size() == 36);
  CHECK(advertising_data[3] == 0x20);
  CHECK(advertising_data[4] == 9);  // flags (3) + complete name (6)
  CHECK(advertising_data[5] == 0x02 && advertising_data[6] == 0x01 &&
        advertising_data[7] == 0x06);
  CHECK(advertising_data[8] == 0x05 && advertising_data[9] == 0x09 &&
        advertising_data[10] == 'D');

  const uint8_t peer[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  sim.QueueBleHci(LeEnhancedConnectionComplete(0x0040, peer));
  ble.Poll();

  CHECK(ble.Connected());
  CHECK(!ble.Advertising());
  CHECK(ble.ConnectionHandle() == 0x0040);
  uint8_t peer_out[6] = {0};
  CHECK(ble.PeerAddress(peer_out));
  CHECK(peer_out[0] == 0x06 && peer_out[5] == 0x01);

  sim.QueueBleHci(DisconnectionComplete(0x0040, 0x13));
  ble.Poll();

  CHECK(!ble.Connected());
  CHECK(ble.DisconnectReason() == 0x13);
  CHECK(ble.Advertising());  // restarted automatically

  CHECK(ble.StopAdvertising());
  CHECK(!ble.Advertising());
  CHECK(sim.BleWrites().back() == Bytes({0x01, 0x0A, 0x20, 0x01, 0x00}));
}

void TestAdvertisingIntervalClamp() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);

  CHECK(ble.SetAdvertisingInterval(1));
  CHECK(ble.Advertise());
  // 20 ms -> 32 units (0x20).
  CHECK(sim.BleWrites()[6][4] == 0x20 && sim.BleWrites()[6][5] == 0x00);
}

void TestAdvertisingDataTruncation() {
  dash::BleAdvertisingData data;
  CHECK(data.AddFlags());
  // Flags consume 3 bytes, leaving 26 name bytes plus a 2-byte AD header.
  CHECK(data.AddLocalName("012345678901234567890123456789"));
  CHECK(data.Length() == dash::BleAdvertisingData::kMaxLength);
  CHECK(data.Data()[3] == 27);
  CHECK(data.Data()[4] == dash::BleAdvertisingData::kTypeShortLocalName);
  CHECK(data.Data()[5] == '0');
  CHECK(data.Data()[30] == '5');
}

void TestLegacyConnectionEvent() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);
  CHECK(ble.SetLocalName("Dash"));
  CHECK(ble.Advertise());

  const uint8_t peer[6] = {0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
  sim.QueueBleHci(LeConnectionComplete(0x0042, peer));
  ble.Poll();

  CHECK(ble.Connected());
  CHECK(ble.ConnectionHandle() == 0x0042);
  uint8_t out[6] = {0};
  CHECK(ble.PeerAddress(out));
  CHECK(out[0] == 0x0F && out[5] == 0x0A);
}

}  // namespace

int main() {
  TestBeginAndIdentity();
  TestBeginFailure();
  TestPollWithoutBegin();
  TestAdvertisingConnectionAndRestart();
  TestAdvertisingIntervalClamp();
  TestAdvertisingDataTruncation();
  TestLegacyConnectionEvent();

  if (g_failures != 0) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("ble_test: ok\n");
  return 0;
}
