// DashNet - native unit tests for the NINA BLE vHCI pipe.
// SPDX-License-Identifier: MIT

#include "dash/ble_transport.h"

#include <cstdio>
#include <vector>

#include "dash/nina_commands.h"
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

using dash::BleTransport;
using dash::NinaFrame;
using dashtest::FakeNina;
using Bytes = std::vector<uint8_t>;
namespace nina = dash::nina;

void TestBeginAndEnd() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  CHECK(transport.Begin());
  CHECK(sim.BleBegun());
  CHECK(!sim.Frames().empty());
  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleBegin);

  CHECK(transport.End());
  CHECK(!sim.BleBegun());
  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleEnd);
}

void TestBeginFailure() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  sim.SetBleBeginStatus(5);
  CHECK(!transport.Begin());

  sim.SetErrorReply(nina::Opcode::kBleBegin);
  CHECK(!transport.Begin());
  CHECK(sim.ReplyConsumed());
}

void TestAvailableEncoding() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  CHECK(transport.Available() == 0);
  sim.QueueBleHci({0x04, 0x0E, 0x04});
  CHECK(transport.Available() == 3);
  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleAvailable);
  CHECK(sim.Frames().back().params.empty());
  // The controller reports the count big endian.
  CHECK(sim.TxFrames().size() >= 1);
}

void TestReadAndChunking() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  sim.QueueBleHci({1, 2, 3, 4, 5, 6});

  uint8_t buffer[8] = {0};
  CHECK(transport.Read(buffer, 4) == 4);
  CHECK(buffer[0] == 1 && buffer[1] == 2 && buffer[2] == 3 && buffer[3] == 4);
  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleRead);
  // The size parameter is little endian.
  CHECK(sim.Frames().back().params.size() == 1);
  CHECK(sim.Frames().back().params[0] == Bytes({4, 0}));

  CHECK(transport.Available() == 2);
  CHECK(transport.Read(buffer, 2) == 2);
  CHECK(buffer[0] == 5 && buffer[1] == 6);
}

void TestReadLargerThanRingReturnsZero() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  sim.QueueBleHci({1, 2, 3});
  uint8_t buffer[8] = {0};
  CHECK(transport.Read(buffer, 5) == 0);
  CHECK(sim.BlePending() == 3);

  CHECK(transport.Read(buffer, 3) == 3);
  CHECK(buffer[0] == 1 && buffer[1] == 2 && buffer[2] == 3);
}

void TestReadEmpty() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  uint8_t buffer[8] = {0};
  CHECK(transport.Read(buffer, sizeof(buffer)) == 0);
  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleRead);
}

void TestWriteEncoding() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  const uint8_t packet[] = {0x01, 0x03, 0x0C, 0x00};
  CHECK(transport.Write(packet, sizeof(packet)));

  CHECK(sim.Frames().back().cmd == nina::Opcode::kBleWrite);
  CHECK(sim.Frames().back().params.size() == 1);
  CHECK(sim.Frames().back().params[0] ==
        Bytes(packet, packet + sizeof(packet)));
  CHECK(sim.BleWrites().size() == 1);
  CHECK(sim.BleWrites()[0] == Bytes(packet, packet + sizeof(packet)));
}

void TestWriteMismatchFails() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  sim.SetReply(nina::Opcode::kBleWrite, {{0, 0}});
  const uint8_t packet[] = {0x01, 0x03, 0x0C, 0x00};
  CHECK(!transport.Write(packet, sizeof(packet)));
}

void TestLargeRingRead() {
  FakeNina sim;
  CHECK(sim.Begin());
  NinaFrame frame(sim);
  BleTransport transport(frame);

  Bytes data;
  for (int i = 0; i < 256; ++i) {
    data.push_back(static_cast<uint8_t>(i));
  }
  sim.QueueBleHci(data);
  CHECK(transport.Available() == 256);

  uint8_t buffer[128];
  CHECK(transport.Read(buffer, sizeof(buffer)) == 128);
  CHECK(buffer[0] == 0 && buffer[127] == 127);
  CHECK(transport.Available() == 128);
  CHECK(transport.Read(buffer, sizeof(buffer)) == 128);
  CHECK(buffer[0] == 128 && buffer[127] == 255);
}

}  // namespace

int main() {
  TestBeginAndEnd();
  TestBeginFailure();
  TestAvailableEncoding();
  TestReadAndChunking();
  TestReadLargerThanRingReturnsZero();
  TestReadEmpty();
  TestWriteEncoding();
  TestWriteMismatchFails();
  TestLargeRingRead();

  if (g_failures != 0) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("ble_transport_test: ok\n");
  return 0;
}
