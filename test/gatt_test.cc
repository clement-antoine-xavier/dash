// DashNet - native unit tests for the ATT/GATT server.
// SPDX-License-Identifier: MIT

#include <cstdio>
#include <cstring>
#include <vector>

#include "dash/ble.h"
#include "dash/ble_gatt.h"
#include "dash/ble_uuid.h"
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

using dash::BleCharacteristic;
using dash::BleEvent;
using dash::BleHci;
using dash::BleProperty;
using dash::BleService;
using dash::BleUuid;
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

Bytes LeEnhancedConnectionComplete(uint16_t handle, const uint8_t peer[6]) {
  Bytes params = {
      BleHci::kLeSubeventEnhancedConnectionComplete,
      0x00,
      static_cast<uint8_t>(handle & 0xFF),
      static_cast<uint8_t>(handle >> 8),
      0x01,
      0x00,
  };
  params.insert(params.end(), peer, peer + 6);
  const uint8_t zeros[12] = {0};
  params.insert(params.end(), zeros, zeros + sizeof(zeros));
  const uint8_t tail[] = {0x28, 0x00, 0x00, 0x00, 0xC8, 0x00, 0x00};
  params.insert(params.end(), tail, tail + sizeof(tail));
  return Event(BleHci::kEventLeMeta, params);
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

void SendAtt(Bluetooth& ble, FakeNina& sim, const Bytes& att,
             uint16_t handle = 0x0040) {
  const uint16_t len = static_cast<uint16_t>(att.size());
  Bytes l2cap = {static_cast<uint8_t>(len & 0xFF),
                 static_cast<uint8_t>(len >> 8), 0x04, 0x00};
  l2cap.insert(l2cap.end(), att.begin(), att.end());
  sim.QueueBleHci(AclPacket(handle, 0x02, l2cap));
  ble.Poll();
}

Bytes LastAttSince(const FakeNina& sim, size_t start) {
  const auto& writes = sim.BleWrites();
  for (size_t i = writes.size(); i > start; --i) {
    const Bytes& write = writes[i - 1];
    if (write.size() < 9 || write[0] != 0x02) {
      continue;
    }
    const uint16_t l2cap_len =
        static_cast<uint16_t>(write[5] | (write[6] << 8));
    const uint16_t cid = static_cast<uint16_t>(write[7] | (write[8] << 8));
    if (cid != 0x0004 || write.size() < 9 + l2cap_len) {
      continue;
    }
    return Bytes(write.begin() + 9, write.begin() + 9 + l2cap_len);
  }
  return Bytes();
}

void PrintBytes(const char* label, const Bytes& bytes) {
  std::printf("%s (%u):", label, static_cast<unsigned>(bytes.size()));
  for (uint8_t b : bytes) {
    std::printf(" %02X", b);
  }
  std::printf("\n");
}

struct Capture {
  int written = 0;
  int subscribed = 0;
  int unsubscribed = 0;
  uint8_t value = 0;
};

void OnWritten(void* context, BleCharacteristic& characteristic) {
  Capture* capture = static_cast<Capture*>(context);
  capture->written++;
  if (characteristic.ValueLength() != 0) {
    capture->value = characteristic.Value()[0];
  }
}

void OnSubscribed(void* context, BleCharacteristic&) {
  static_cast<Capture*>(context)->subscribed++;
}

void OnUnsubscribed(void* context, BleCharacteristic&) {
  static_cast<Capture*>(context)->unsubscribed++;
}

void TestUuid() {
  BleUuid uuid = BleUuid::FromString("180F");
  CHECK(uuid.IsValid());
  CHECK(uuid.Is16Bit());
  CHECK(uuid.Value16() == 0x180F);
  CHECK(uuid.WireLength() == 2);
  uint8_t wire[16];
  CHECK(uuid.ToWire(wire, sizeof(wire)) == 2);
  CHECK(wire[0] == 0x0F && wire[1] == 0x18);
  CHECK(BleUuid::FromWire(wire, 2) == uuid);

  char text[37];
  CHECK(uuid.ToString(text, sizeof(text)) == 4);
  CHECK(std::strcmp(text, "180f") == 0);

  BleUuid full = BleUuid::FromString("0000180f-0000-1000-8000-00805f9b34fb");
  CHECK(full.IsValid());
  CHECK(full.Is16Bit());
  CHECK(full.Value16() == 0x180F);
  CHECK(full == uuid);

  BleUuid custom = BleUuid::FromString("19b10001-e8f2-537e-4f6c-d104768a1214");
  CHECK(custom.IsValid());
  CHECK(!custom.Is16Bit());
  CHECK(custom.WireLength() == 16);
  CHECK(custom.ToString(text, sizeof(text)) == 36);
  CHECK(BleUuid::FromString(text) == custom);
}

void TestGattServer() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);

  BleService service("FFE0");
  BleCharacteristic led(
      "FFE1", BleProperty::kRead | BleProperty::kWrite | BleProperty::kNotify,
      8);
  CHECK(service.AddCharacteristic(led));
  CHECK(ble.AddService(service));

  Capture capture;
  led.SetEventHandler(BleEvent::kWritten, OnWritten, &capture);
  led.SetEventHandler(BleEvent::kSubscribed, OnSubscribed, &capture);
  led.SetEventHandler(BleEvent::kUnsubscribed, OnUnsubscribed, &capture);

  CHECK(ble.SetLocalName("DashNet"));
  CHECK(ble.Advertise());

  // The advertising payload carries the user service UUID and not 0x1800.
  bool found_service = false;
  for (const Bytes& write : sim.BleWrites()) {
    if (write.size() > 14 && write[0] == 0x01 && write[1] == 0x08 &&
        write[2] == 0x20) {
      CHECK(write[5] == 0x02 && write[6] == 0x01 && write[7] == 0x06);
      CHECK(write[8] == 0x03 && write[9] == 0x03);
      CHECK(write[10] == 0xE0 && write[11] == 0xFF);
      found_service = true;
    }
  }
  CHECK(found_service);

  const uint8_t peer[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  sim.QueueBleHci(LeEnhancedConnectionComplete(0x0040, peer));
  ble.Poll();
  CHECK(ble.Connected());
  CHECK(led.ValueHandle() == 8);

  size_t base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x02, 0xF7, 0x00});
  Bytes response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x03, 0xF7, 0x00}));
  CHECK(ble.Gatt().Mtu() == 247);

  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x10, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28});
  response = LastAttSince(sim, base);
  if (response.empty() || response[0] != 0x11) PrintBytes("group", response);
  CHECK(response.size() > 2);
  CHECK(response[0] == 0x11);
  CHECK(response[1] == 6);
  bool found_user_service = false;
  for (size_t i = 2; i + 5 < response.size(); i = i + 6) {
    if (response[i + 4] == 0xE0 && response[i + 5] == 0xFF) {
      found_user_service = true;
    }
  }
  CHECK(found_user_service);

  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x08, 0x01, 0x00, 0xFF, 0xFF, 0x03, 0x28});
  response = LastAttSince(sim, base);
  if (response.empty() || response[0] != 0x09) PrintBytes("bytype", response);
  CHECK(response.size() > 2);
  CHECK(response[0] == 0x09);
  CHECK(response[1] == 7);
  bool found_led_declaration = false;
  for (size_t i = 2; i + 6 < response.size(); i = i + 7) {
    if (response[i + 5] == 0xE1 && response[i + 6] == 0xFF &&
        response[i + 2] == 0x1A) {
      found_led_declaration = true;
      CHECK(response[i + 3] == 0x08);  // value handle 0x0008
    }
  }
  CHECK(found_led_declaration);

  led.SetValue("\x2A", 1);
  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x0A, 0x08, 0x00});
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x0B, 0x2A}));

  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x12, 0x08, 0x00, 0x01});
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x13}));
  CHECK(led.ValueLength() == 1);
  CHECK(led.Value()[0] == 1);
  CHECK(capture.written == 1);
  CHECK(capture.value == 1);

  // CCCD is the attribute immediately after the characteristic value.
  const uint16_t cccd_handle = static_cast<uint16_t>(led.ValueHandle() + 1);
  base = sim.BleWrites().size();
  SendAtt(ble, sim,
          {0x12, static_cast<uint8_t>(cccd_handle & 0xFF),
           static_cast<uint8_t>(cccd_handle >> 8), 0x01, 0x00});
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x13}));
  CHECK(led.Subscribed());
  CHECK(capture.subscribed == 1);

  led.SetValue("\x05", 1);
  base = sim.BleWrites().size();
  CHECK(led.Notify());
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x1B, 0x08, 0x00, 0x05}));

  base = sim.BleWrites().size();
  CHECK(led.Indicate());
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x1D, 0x08, 0x00, 0x05}));
  CHECK(!led.Indicate());  // one outstanding indication
  SendAtt(ble, sim, {0x1E});
  CHECK(led.Indicate());

  led.SetValue("abcdef", 6);
  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x0C, 0x08, 0x00, 0x02, 0x00});
  response = LastAttSince(sim, base);
  if (response != Bytes({0x0D, 'c', 'd', 'e', 'f'}))
    PrintBytes("blob", response);
  CHECK(response == Bytes({0x0D, 'c', 'd', 'e', 'f'}));

  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x0A, 0xFE, 0x03});
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x01, 0x0A, 0xFE, 0x03, 0x01}));

  base = sim.BleWrites().size();
  SendAtt(
      ble, sim,
      {0x12, 0x08, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09});
  response = LastAttSince(sim, base);
  CHECK(response == Bytes({0x01, 0x12, 0x08, 0x00, 0x0D}));

  // Write without response succeeds but produces no ATT reply.
  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x52, 0x08, 0x00, 0x07});
  CHECK(LastAttSince(sim, base).empty());
  CHECK(led.Value()[0] == 7);

  // Device name is readable through the Generic Access service.
  base = sim.BleWrites().size();
  SendAtt(ble, sim, {0x0A, 0x03, 0x00});
  response = LastAttSince(sim, base);
  CHECK(response.size() == 8);
  CHECK(response[0] == 0x0B);
  CHECK(std::memcmp(&response[1], "DashNet", 7) == 0);

  // Disconnect clears the subscription.
  sim.QueueBleHci(Event(0x05, {0x00, 0x40, 0x00, 0x13}));
  ble.Poll();
  CHECK(!ble.Connected());
  CHECK(!led.Subscribed());
  CHECK(capture.unsubscribed == 1);
}

}  // namespace

int main() {
  TestUuid();
  TestGattServer();

  if (g_failures != 0) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("gatt_test: ok\n");
  return 0;
}
