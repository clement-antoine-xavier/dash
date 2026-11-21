// DashNet - native unit tests for central scanning and the GATT client.
// SPDX-License-Identifier: MIT

#include <cstdio>
#include <cstring>
#include <vector>

#include "dash/ble.h"
#include "dash/ble_gatt_client.h"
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
using dash::BleHci;
using dash::BleRemoteCharacteristic;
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

Bytes LeConnectionComplete(uint16_t handle, uint8_t role,
                           const uint8_t peer[6]) {
  Bytes params = {
      BleHci::kLeSubeventEnhancedConnectionComplete,
      0x00,
      static_cast<uint8_t>(handle & 0xFF),
      static_cast<uint8_t>(handle >> 8),
      role,
      0x00,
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

Bytes AdvertisingReport(uint8_t event_type, uint8_t address_type,
                        const uint8_t address[6], const Bytes& data,
                        int8_t rssi) {
  Bytes params = {
      BleHci::kLeSubeventAdvertisingReport,
      0x01,  // one report
      event_type,
      address_type,
  };
  params.insert(params.end(), address, address + 6);
  params.push_back(static_cast<uint8_t>(data.size()));
  params.insert(params.end(), data.begin(), data.end());
  params.push_back(static_cast<uint8_t>(rssi));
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

Bytes AttPacket(const Bytes& att, uint16_t handle = 0x0040) {
  const uint16_t len = static_cast<uint16_t>(att.size());
  Bytes l2cap = {static_cast<uint8_t>(len & 0xFF),
                 static_cast<uint8_t>(len >> 8), 0x04, 0x00};
  l2cap.insert(l2cap.end(), att.begin(), att.end());
  return AclPacket(handle, 0x02, l2cap);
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

Bytes MakeAdvertisingData() {
  return Bytes({
      0x02,
      0x01,
      0x06,  // flags
      0x07,
      0x09,
      'P',
      'e',
      'r',
      'i',
      'p',
      'h',  // complete name "Periph"
      0x03,
      0x03,
      0xE0,
      0xFF,  // complete 16-bit service FFE0
  });
}

struct ValueCapture {
  int count = 0;
  uint8_t value = 0;
};

void OnRemoteValue(void* context, BleRemoteCharacteristic& characteristic) {
  ValueCapture* capture = static_cast<ValueCapture*>(context);
  capture->count++;
  if (characteristic.value_len != 0) {
    capture->value = characteristic.value[0];
  }
}

void TestScan() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);

  CHECK(ble.StartScan());
  const uint8_t address[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  const Bytes data = MakeAdvertisingData();
  sim.QueueBleHci(AdvertisingReport(0x01, 0x00, address, data, -42));
  ble.Poll();

  CHECK(ble.ScanResultCount() == 1);
  const dash::BleScanResult& result = ble.ScanResultAt(0);
  CHECK(result.address.bytes[0] == 0x06);
  CHECK(result.address.bytes[5] == 0x01);
  CHECK(result.address_type == 0x00);
  CHECK(result.connectable);
  CHECK(result.rssi == -42);
  CHECK(std::strcmp(result.name, "Periph") == 0);
  CHECK(result.service_uuid_count == 1);
  CHECK(result.service_uuids[0] == 0xFFE0);
  CHECK(result.data_len == static_cast<uint8_t>(data.size()));

  // A scan response merges into the existing result.
  const Bytes scan_response = {0x05, 0x09, 'L', 'o', 'n', 'g'};
  sim.QueueBleHci(AdvertisingReport(0x04, 0x00, address, scan_response, -40));
  ble.Poll();
  CHECK(ble.ScanResultCount() == 1);
  CHECK(result.rssi == -40);
  CHECK(std::strcmp(result.name, "Long") == 0);
  CHECK(result.connectable);  // preserved from the connectable report

  CHECK(ble.StopScan());
  CHECK(!ble.Scanning());
}

void TestGattClient() {
  FakeNina sim;
  CHECK(sim.Begin());
  Bluetooth ble(sim);
  QueueBeginReplies(sim);
  CHECK(ble.Begin());
  sim.SetHciAutoComplete(true);

  const uint8_t peer[6] = {0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
  sim.QueueBleHci(LeConnectionComplete(0x0040, 0x00, peer));

  BleAddress address = BleAddress::FromHci(peer);
  CHECK(ble.Connect(address, 0x00));
  CHECK(ble.Connected());
  CHECK(ble.GattClient().Connected());

  // Discovery response order: MTU, service, end-of-services, characteristic,
  // end-of-characteristics, CCCD.
  sim.QueueBleHci(AttPacket({0x03, 0xF7, 0x00}));
  sim.QueueBleHci(AttPacket({0x11, 0x06, 0x06, 0x00, 0x09, 0x00, 0xE0, 0xFF}));
  sim.QueueBleHci(AttPacket({0x01, 0x10, 0x0A, 0x00, 0x0A}));
  sim.QueueBleHci(
      AttPacket({0x09, 0x07, 0x07, 0x00, 0x1A, 0x08, 0x00, 0xE1, 0xFF}));
  sim.QueueBleHci(AttPacket({0x01, 0x08, 0x08, 0x00, 0x0A}));
  sim.QueueBleHci(AttPacket({0x05, 0x01, 0x09, 0x00, 0x02, 0x29}));

  CHECK(ble.GattClient().Discover());
  CHECK(ble.GattClient().Mtu() == 247);
  CHECK(ble.GattClient().ServiceCount() == 1);
  CHECK(ble.GattClient().ServiceAt(0).uuid ==
        dash::BleUuid::FromString("FFE0"));
  CHECK(ble.GattClient().CharacteristicCount() == 1);

  BleRemoteCharacteristic* led = ble.GattClient().CharacteristicAt(0);
  CHECK(led != nullptr);
  CHECK(led->uuid == dash::BleUuid::FromString("FFE1"));
  CHECK(led->properties == 0x1A);
  CHECK(led->value_handle == 0x0008);
  CHECK(led->cccd_handle == 0x0009);
  CHECK(ble.GattClient().FindCharacteristic("FFE0", "FFE1") == led);

  sim.QueueBleHci(AttPacket({0x0B, 0x2A}));
  CHECK(ble.GattClient().Read(*led));
  CHECK(led->value_len == 1 && led->value[0] == 0x2A);

  const uint8_t value = 0x01;
  sim.QueueBleHci(AttPacket({0x13}));
  CHECK(ble.GattClient().Write(*led, &value, 1, true));

  sim.QueueBleHci(AttPacket({0x13}));
  CHECK(ble.GattClient().Subscribe(*led, true));

  ValueCapture capture;
  ble.GattClient().SetValueHandler(OnRemoteValue, &capture);
  sim.QueueBleHci(AttPacket({0x1B, 0x08, 0x00, 0x05}));
  ble.Poll();
  CHECK(capture.count == 1);
  CHECK(capture.value == 0x05);
  CHECK(led->value_len == 1 && led->value[0] == 0x05);

  sim.QueueBleHci(AttPacket({0x01, 0x0A, 0x08, 0x00, 0x01}));
  CHECK(!ble.GattClient().Read(*led));

  sim.QueueBleHci(DisconnectionComplete(0x0040, 0x13));
  CHECK(ble.Disconnect());
  CHECK(!ble.Connected());
}

}  // namespace

int main() {
  TestScan();
  TestGattClient();

  if (g_failures != 0) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("central_test: ok\n");
  return 0;
}
