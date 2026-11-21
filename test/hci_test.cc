// DashNet - native unit tests for the HCI core.
// SPDX-License-Identifier: MIT

#include <cstdio>
#include <cstring>
#include <vector>

#include "dash/ble_hci.h"
#include "dash/ble_transport.h"
#include "dash/nina_frame.h"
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

using dash::BleAddress;
using dash::BleControllerInfo;
using dash::BleHci;
using dash::BleTransport;
using dash::NinaFrame;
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

Bytes CommandStatus(uint16_t opcode, uint8_t status, uint8_t ncmd = 1) {
  Bytes params = {status, ncmd, static_cast<uint8_t>(opcode & 0xFF),
                  static_cast<uint8_t>(opcode >> 8)};
  return Event(0x0F, params);
}

Bytes AclPacket(uint16_t handle, uint8_t pb_flag, const Bytes& payload) {
  const uint16_t handle_word = static_cast<uint16_t>(
      (handle & 0x0FFF) | ((static_cast<uint16_t>(pb_flag) & 0x03) << 12));
  const uint16_t len = static_cast<uint16_t>(payload.size());
  Bytes packet = {0x02, static_cast<uint8_t>(handle_word & 0xFF),
                  static_cast<uint8_t>(handle_word >> 8),
                  static_cast<uint8_t>(len & 0xFF),
                  static_cast<uint8_t>(len >> 8)};
  packet.insert(packet.end(), payload.begin(), payload.end());
  return packet;
}

struct Fixture {
  FakeNina sim;
  NinaFrame frame;
  BleTransport transport;
  BleHci hci;

  Fixture() : frame(sim), transport(frame), hci(transport) { sim.Begin(); }
};

struct EventCapture {
  int count = 0;
  uint8_t event = 0;
  Bytes data;
};

void OnEvent(void* context, uint8_t event, const uint8_t* data, uint8_t len) {
  EventCapture* capture = static_cast<EventCapture*>(context);
  capture->count++;
  capture->event = event;
  capture->data.assign(data, data + len);
}

struct AclCapture {
  int count = 0;
  uint16_t handle = 0;
  uint8_t pb_flag = 0;
  Bytes data;
};

void OnAcl(void* context, uint16_t handle, uint8_t pb_flag, const uint8_t* data,
           uint16_t len) {
  AclCapture* capture = static_cast<AclCapture*>(context);
  capture->count++;
  capture->handle = handle;
  capture->pb_flag = pb_flag;
  capture->data.assign(data, data + len);
}

void TestCommandEncoding() {
  Fixture f;
  const uint8_t params[] = {0xAA, 0xBB};
  f.sim.QueueBleHci(CommandComplete(0x0C01, 0));

  CHECK(f.hci.SendCommand(0x0C01, params, sizeof(params)));
  CHECK(f.sim.BleWrites().size() == 1);
  CHECK(f.sim.BleWrites()[0] == Bytes({0x01, 0x01, 0x0C, 0x02, 0xAA, 0xBB}));
  CHECK(f.hci.Status() == 0);
}

void TestCommandFailure() {
  Fixture f;
  f.sim.QueueBleHci(CommandComplete(0x0C03, 0x0C));

  CHECK(!f.hci.Reset());
  CHECK(f.hci.Status() == 0x0C);
}

void TestCommandTimeout() {
  Fixture f;
  CHECK(!f.hci.Reset(2));
  CHECK(f.hci.LastError() != nullptr);
}

void TestCommandStatus() {
  Fixture f;
  f.sim.QueueBleHci(CommandStatus(0x0406, 0));

  const uint8_t params[] = {0x00, 0x00};
  CHECK(f.hci.SendCommand(0x0406, params, sizeof(params), 100, false));
  CHECK(f.hci.Status() == 0);
}

void TestReadLocalVersion() {
  Fixture f;
  f.sim.QueueBleHci(CommandComplete(
      0x1001, 0, {0x09, 0x34, 0x12, 0x09, 0x02, 0x00, 0x00, 0x00}));

  BleControllerInfo info;
  CHECK(f.hci.ReadLocalVersion(info));
  CHECK(info.hci_version == 0x09);
  CHECK(info.hci_revision == 0x1234);
  CHECK(info.lmp_version == 0x09);
  CHECK(info.manufacturer == 0x0002);
  CHECK(info.lmp_subversion == 0x0000);
}

void TestReadBdAddr() {
  Fixture f;
  f.sim.QueueBleHci(
      CommandComplete(0x1009, 0, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}));

  BleAddress address;
  CHECK(f.hci.ReadBdAddr(address));
  CHECK(address.bytes[0] == 0x06);
  CHECK(address.bytes[5] == 0x01);
  char text[18];
  CHECK(address.ToString(text, sizeof(text)) == 17);
  CHECK(std::strcmp(text, "06:05:04:03:02:01") == 0);
}

void TestReadLeBufferSize() {
  Fixture f;
  f.sim.QueueBleHci(CommandComplete(0x2002, 0, {0xFB, 0x00, 0x04}));

  uint16_t packet_length = 0;
  uint8_t packet_count = 0;
  CHECK(f.hci.ReadLeBufferSize(packet_length, packet_count));
  CHECK(packet_length == 251);
  CHECK(packet_count == 4);
}

void TestEventDispatch() {
  Fixture f;
  EventCapture capture;
  f.hci.SetEventHandler(OnEvent, &capture);

  const Bytes le_report = {0x02, 0x01, 0x00, 0x00, 0x00, 0x06, 0x05, 0x04, 0x03,
                           0x02, 0x01, 0x02, 0x0A, 0x09, 'D',  'a',  's',  'h'};
  f.sim.QueueBleHci(Event(0x3E, le_report));
  f.hci.Poll(0);

  CHECK(capture.count == 1);
  CHECK(capture.event == 0x3E);
  CHECK(capture.data == le_report);
}

void TestAclDispatch() {
  Fixture f;
  AclCapture capture;
  f.hci.SetAclHandler(OnAcl, &capture);

  const Bytes payload = {0x03, 0x00, 0x04, 0x00, 0x02, 0x01};
  f.sim.QueueBleHci(AclPacket(0x0040, 0x02, payload));
  f.hci.Poll(0);

  CHECK(capture.count == 1);
  CHECK(capture.handle == 0x0040);
  CHECK(capture.pb_flag == 0x02);
  CHECK(capture.data == payload);
}

void TestSendAcl() {
  Fixture f;
  const Bytes payload = {0x03, 0x00, 0x04, 0x00};
  CHECK(f.hci.SendAcl(0x0040, 0x02, payload.data(),
                      static_cast<uint16_t>(payload.size())));
  CHECK(f.sim.BleWrites().size() == 1);
  CHECK(f.sim.BleWrites()[0] ==
        Bytes({0x02, 0x40, 0x20, 0x04, 0x00, 0x03, 0x00, 0x04, 0x00}));
}

void TestAdvertisingCommands() {
  Fixture f;
  f.sim.QueueBleHci(CommandComplete(0x2006, 0));
  f.sim.QueueBleHci(CommandComplete(0x2008, 0));
  f.sim.QueueBleHci(CommandComplete(0x200A, 0));

  CHECK(
      f.hci.LeSetAdvertisingParameters(0x00A0, 0x00A0, 0x00, 0x00, 0x07, 0x00));

  const Bytes ad = {0x02, 0x01, 0x06, 0x05, 0x09, 'D', 'a', 's', 'h'};
  CHECK(f.hci.LeSetAdvertisingData(ad.data(), static_cast<uint8_t>(ad.size())));
  CHECK(f.hci.LeSetAdvertiseEnable(true));

  CHECK(f.sim.BleWrites().size() == 3);
  const Bytes& params = f.sim.BleWrites()[0];
  CHECK(params.size() == 19);
  CHECK(params[0] == 0x01 && params[1] == 0x06 && params[2] == 0x20);
  CHECK(params[3] == 0x0F);
  CHECK(params[4] == 0xA0 && params[5] == 0x00);
  CHECK(params[17] == 0x07 && params[18] == 0x00);

  const Bytes& data = f.sim.BleWrites()[1];
  CHECK(data.size() == 36);
  CHECK(data[3] == 0x20);                             // 32-byte parameter
  CHECK(data[4] == static_cast<uint8_t>(ad.size()));  // advertising data length
  CHECK(data[5] == 0x02 && data[6] == 0x01 && data[7] == 0x06);
  CHECK(data[8] == 0x05 && data[9] == 0x09 && data[10] == 'D');

  const Bytes& enable = f.sim.BleWrites()[2];
  CHECK(enable == Bytes({0x01, 0x0A, 0x20, 0x01, 0x01}));
}

void TestBeginSequence() {
  Fixture f;
  f.sim.QueueBleHci(CommandComplete(0x0C03, 0));  // reset
  f.sim.QueueBleHci(CommandComplete(
      0x1001, 0, {0x09, 0x34, 0x12, 0x09, 0x02, 0x00, 0x00, 0x00}));
  f.sim.QueueBleHci(CommandComplete(0x0C01, 0));  // standard event mask
  f.sim.QueueBleHci(CommandComplete(0x2001, 0));  // LE event mask
  f.sim.QueueBleHci(
      CommandComplete(0x1009, 0, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}));
  f.sim.QueueBleHci(CommandComplete(0x2002, 0, {0xFB, 0x00, 0x04}));

  CHECK(f.hci.Begin());
  CHECK(f.sim.BleBegun());
  CHECK(f.sim.BleWrites().size() == 6);
  CHECK(f.sim.BleWrites()[0] == Bytes({0x01, 0x03, 0x0C, 0x00}));
  CHECK(f.sim.BleWrites()[2] == Bytes({0x01, 0x01, 0x0C, 0x08, 0xFF, 0xFF, 0xFF,
                                       0xFF, 0xFF, 0xFF, 0xFF, 0x3F}));
  CHECK(f.sim.BleWrites()[3] == Bytes({0x01, 0x01, 0x20, 0x08, 0xFF, 0x03, 0x00,
                                       0x00, 0x00, 0x00, 0x00, 0x00}));
  CHECK(f.hci.Info().acl_packet_length == 251);
  CHECK(f.hci.Info().acl_packet_count == 4);
  CHECK(f.hci.Address().bytes[0] == 0x06);
}

}  // namespace

int main() {
  TestCommandEncoding();
  TestCommandFailure();
  TestCommandTimeout();
  TestCommandStatus();
  TestReadLocalVersion();
  TestReadBdAddr();
  TestReadLeBufferSize();
  TestEventDispatch();
  TestAclDispatch();
  TestSendAcl();
  TestAdvertisingCommands();
  TestBeginSequence();

  if (g_failures != 0) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("hci_test: ok\n");
  return 0;
}
