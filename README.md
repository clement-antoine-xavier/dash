# DashNet

A from-scratch WiFi and BLE driver for the **Arduino MKR WiFi 1010**, written
without `WiFiNINA`, `Arduino_SpiNINA` or `ArduinoBLE`.

The board does not have a SPI WiFi radio attached to the SAMD21. It carries a
**NINA-W102** module: an ESP32 running Arduino's NINA firmware, which owns the
802.11 stack, WPA2, DHCP, DNS, TCP/IP, TLS and the Bluetooth controller. The
SAMD21 talks to it over **SERCOM4 / SPI1** using a byte-oriented command
protocol. This library implements that transport and protocol and exposes a
small C++ API.

```
┌─────────────────┐   SPI1 + ACK/RESET   ┌──────────────────────────┐
│ SAMD21 (host)   │ ───────────────────> │ NINA-W102 (ESP32)        │
│ DashNet         │                      │ NINA firmware: 802.11,   │
│ - SPI transport │                      │ WPA2, DHCP, DNS, TCP/IP, │
│ - command codec │                      │ TLS, BLE controller      │
└─────────────────┘                      └──────────────────────────┘
```

## Features

- Reset/bring-up and firmware/MAC identification
- Station mode: WPA2, WEP, open networks, disconnect, reason codes
- Network scan (SSID, BSSID, RSSI, channel, encryption)
- DHCP and static IPv4, DNS servers, hostname
- DNS resolution with a local IPv4 literal fast path
- TCP client with chunked reads and writes
- TLS client (`TLS_MODE`): SNI and certificate validation inside the module
- UDP sockets and SNTP
- TCP server with explicit client socket ownership
- BLE foundation: controller bring-up, command/event/ACL transport
  (`kBleBegin`..`kBleWrite`), identity, controller information
- BLE peripheral advertising: bounded AD builder, connectable advertising,
  connection state and automatic re-advertising after disconnect
- BLE GATT server: services, characteristics, read/write/notify/indicate,
  CCCD subscriptions, 16/128-bit UUIDs and a bounded attribute table
- BLE central: active scanning, advertising-report parsing, connect/disconnect,
  GATT discovery, read, write and subscribe
- WiFi and BLE coexist on the shared NINA link, including WiFi scan while BLE
  advertising is enabled
- No dynamic allocation, no global singletons, no Arduino `Client`/`Server`
  inheritance

## Status

| Phase | Scope | State |
|---|---|---|
| P0 | Scaffold, SPI frame codec, simulator, native tests | done |
| P1 | `NinaSpiLink` hardware bring-up | done (firmware 3.0.2 on hardware) |
| P2 | Station mode: connect, scan, IP config | done |
| P3 | DNS resolution | done |
| P4 | TCP client | done |
| P5 | TLS (`TLS_MODE`) | done |
| P6 | UDP + SNTP, TCP server | done |
| P7 | Hardening, Google style, docs, CI | done |
| P8 | Optional: `TLS_BEARSSL_MODE` with ATECC608A | not implemented |

BLE milestone:

| Phase | Scope | State |
|---|---|---|
| B0 | NINA 3.0 prerequisite, BLE vHCI transport, probe | done (firmware 3.0.2 on hardware) |
| B1 | HCI core: commands, events, ACL framing | done (firmware 3.0.2 on hardware) |
| B2 | GAP peripheral: advertising and connection events | done (firmware 3.0.2 on hardware) |
| B3 | L2CAP + ATT/GATT server: attributes, read/write/notify | done (firmware 3.0.2 on hardware) |
| B4 | Peripheral facade and `BleLed` example | done (firmware 3.0.2 on hardware) |
| B5 | GAP central: scanning, advertising report parsing | done (firmware 3.0.2 on hardware) |
| B6 | GATT client: discovery, read/write/subscribe | done (native; discovery + read on hardware) |
| B7 | WiFi/BLE coexistence, hardening, docs | done (firmware 3.0.2 on hardware) |

Native tests and host-side protocol checks pass. On-board verification on a MKR
WiFi 1010 running NINA firmware 3.0.2 covered reset/bring-up (firmware and MAC
read), a network scan, BLE controller bring-up (`kBleBegin`, HCI reset, local
version, BD_ADDR and ACL buffer information) and BLE advertising as `DashNet`.
A macOS CoreBluetooth central discovered `DashNet` at about -50 dBm, connected,
disconnected, and the board automatically resumed advertising for a second
connection. The `BleLed` GATT example was then discovered as service `FFE0`
with characteristic `FFE1`; the central read `0`, wrote `1`, read `1` back and
the board printed `led: 1`. The `BleNotify` example subscribed to `FFE2` and
received the 1 Hz counter notifications (`02`, `03`, `04`). Central scanning
found a macOS peripheral with its address, RSSI and service UUID. The
`BlePeripheralExplorer` connected, negotiated MTU 247, discovered six services
(including a 128-bit custom service) and read Device Name, Manufacturer and
Model Number values. Remote write/subscribe are covered by native tests; a
stable hardware peer with a writable characteristic was not available for that
last step. WiFi joins, DNS, TLS, UDP/SNTP and the TCP server were verified on
1.4.8 but have not been re-run on 3.0.2; the join path needs credentials that
are not stored in the repository.

BLE needs NINA firmware **3.0.0 or newer**. The board was upgraded to 3.0.2
with `arduino-fwuploader`; `BleInfo` reports the firmware, address, HCI version
and ACL buffer, and `BleAdvertise` makes the board discoverable as `DashNet`.

`BleWifiCoexist` verifies the shared link: it advertises over BLE, runs a WiFi
scan while advertising remains enabled, runs a BLE scan, and re-advertises.

## Hardware matrix

| Check | Firmware | Result |
|---|---|---|
| NINA reset, firmware/MAC read | 3.0.2 | pass |
| WiFi scan | 3.0.2 | pass |
| BLE bring-up, HCI identity, ACL buffer | 3.0.2 | pass |
| BLE advertising, connect, disconnect, re-advertise | 3.0.2 | pass |
| GATT server: discovery, read, write, notify | 3.0.2 | pass |
| Central scan and advertising-report parsing | 3.0.2 | pass |
| Central connect, GATT discovery, MTU 247, read | 3.0.2 | pass |
| Central write/subscribe | native tests | pass; external writable peer not available |
| WiFi scan + BLE advertising/scan coexistence | 3.0.2 | pass |
| WiFi join, DHCP, DNS, TCP/HTTP | 1.4.8 | pass; not re-run on 3.0.2 |
| TLS, UDP/SNTP, TCP server | - | not exercised on hardware |

Memory: the BLE GATT peripheral examples use about 12.6 KB of globals (38% of
SAMD21 RAM); the central examples use about 12.5 KB. Flash use is roughly 27-30
KB for the BLE examples.

## Layout

```
dash/
├── dash.ino                     # bring-up sketch (firmware + MAC + status)
├── library.properties
├── .clang-format                # Google style
├── include/
│   └── dash/
│       ├── dash_net.h           # public API
│       ├── types.h              # Status, Ipv4, ScanEntry, NetworkAddresses
│       ├── nina_commands.h      # opcodes, framing constants, limits
│       ├── nina_link.h          # transport interface
│       ├── nina_frame.h         # frame codec (host-testable)
│       ├── nina_spi_link.h      # SPI1 + CS/ACK/RESET/GPIO0
│       ├── nina_wifi.h          # station, scan, DNS, IP configuration
│       ├── nina_socket.h        # TCP/UDP sockets, server, TLS
│       ├── tcp_socket.h
│       ├── tcp_server.h
│       ├── udp_socket.h
│       ├── ble.h                # public BLE entry point
│       ├── ble_advertising.h    # bounded advertising payload builder
│       ├── ble_gatt.h           # services, characteristics, ATT server
│       ├── ble_gatt_client.h    # central discovery, read/write/subscribe
│       ├── ble_uuid.h           # 16/128-bit UUIDs
│       ├── ble_transport.h      # NINA BLE vHCI pipe (0x4A..0x4F)
│       └── ble_hci.h            # HCI commands, events, ACL framing
├── src/
│   ├── dash_net.h               # Arduino library forwarder
│   ├── dash_ble.h               # Arduino library forwarder
│   ├── dash_net.cc
│   ├── tcp_socket.cc
│   ├── tcp_server.cc
│   ├── udp_socket.cc
│   └── dash/
│       ├── nina_frame.cc
│       ├── nina_socket.cc
│       ├── nina_spi_link.cc
│       ├── nina_wifi.cc
│       ├── ble_transport.cc
│       ├── ble_hci.cc
│       ├── ble_advertising.cc
│       ├── ble_uuid.cc
│       ├── ble_gatt.cc
│       ├── ble_gatt_client.cc
│       └── ble.cc
├── examples/
│   ├── Scan/                    # list visible networks
│   ├── Connect/                 # join a network, print IP/DNS/RSSI
│   ├── HttpGet/                 # plain HTTP GET
│   ├── TlsGet/                  # HTTPS GET with module-side TLS
│   ├── TcpServer/               # TCP echo server
│   ├── UdpNtp/                  # SNTP over UDP
│   ├── BleInfo/                 # BLE controller probe
│   ├── BleAdvertise/            # BLE peripheral advertising
│   ├── BleLed/                  # GATT server controlling the built-in LED
│   ├── BleNotify/               # GATT counter with notifications
│   ├── BleScan/                 # central scan
│   ├── BleLedControl/           # central connect/write/read
│   ├── BlePeripheralExplorer/   # central service/characteristic discovery
│   └── BleWifiCoexist/          # WiFi scan + BLE advertising/scan
├── test/
│   ├── frame_codec_test.cc      # native frame tests
│   ├── station_test.cc          # native station/scan/DNS tests
│   ├── socket_test.cc           # native TCP/UDP/server tests
│   ├── ble_transport_test.cc    # native BLE vHCI pipe tests
│   ├── hci_test.cc              # native HCI tests
│   ├── ble_test.cc              # native BLE entry-point tests
│   ├── gatt_test.cc             # native ATT/GATT server tests
│   ├── central_test.cc          # native scan + GATT client tests
│   ├── sim/fake_nina.{h,cc}     # NINA module simulator
│   └── Makefile
├── Makefile                     # tests, format check, board builds
└── .gitignore
```

## Using it

The repository doubles as an Arduino sketch and as an Arduino library.

Builds that add `-Iinclude` (the bundled `Makefile` and
`build.sh --include-dir include` do this) include the public header directly:

```cpp
#include <dash/dash_net.h>
```

Arduino-style library builds and the bundled examples go through the
forwarders at the root of `src/`:

```cpp
#include <dash_net.h>
#include <dash_ble.h>   // BLE foundation; requires NINA firmware 3.0.0+
```

`dash.ino` includes the forwarders relative to the sketch root:

```cpp
#include "src/dash_net.h"
#include "src/dash_ble.h"
```

```cpp
#include <dash/dash_net.h>

dash::Net net;

void setup() {
  Serial.begin(115200);
  if (!net.Begin()) {
    Serial.println("NINA bring-up failed");
    return;
  }
  if (!net.Connect("ssid", "passphrase", 30000)) {
    Serial.println(net.ReasonCode());
    return;
  }

  dash::TcpSocket client(net);
  if (client.Connect("example.com", 80)) {
    const char request[] = "GET / HTTP/1.1\r\nHost: example.com\r\n"
                           "Connection: close\r\n\r\n";
    client.Write(request, sizeof(request) - 1);
    client.Flush();

    char buffer[128];
    int n;
    while ((n = client.Read(buffer, sizeof(buffer))) > 0) {
      Serial.write(buffer, n);
    }
    client.Close();
  }
}
```

BLE shares the same module link and does not reset it:

```cpp
#include <dash_ble.h>
#include <dash_net.h>

dash::Net net;
dash::Bluetooth ble(net);

void setup() {
  Serial.begin(115200);
  if (!net.Begin()) {          // resets and identifies the NINA
    return;
  }
  if (!ble.Begin()) {          // starts the BT controller, no NINA reset
    Serial.println(ble.LastError());
    return;
  }
  ble.SetLocalName("Dash");
  ble.Advertise();
}

void loop() {
  ble.Poll();                  // pumps HCI events
  delay(100);
}
```

A GATT service uses the same peripheral setup:

```cpp
uint8_t led_value = 0;
dash::BleService led_service("FFE0");
dash::BleCharacteristic led_characteristic(
    "FFE1", dash::BleProperty::kRead | dash::BleProperty::kWrite, 1);

void setup() {
  // ... net.Begin() and ble.Begin() as above ...
  led_characteristic.SetValue(&led_value, 1);
  led_characteristic.SetEventHandler(dash::BleEvent::kWritten, OnLedWritten);
  led_service.AddCharacteristic(led_characteristic);
  ble.AddService(led_service);
  ble.SetLocalName("DashLed");
  ble.Advertise();
}
```

## API overview

```cpp
const char* Version();
const char* ReasonName(uint8_t reason);  // ESP32/NINA disconnect reason as text

class Net {
  bool Begin(uint32_t timeout_ms = 5000);

  bool Connect(const char* ssid, const char* pass, uint32_t timeout_ms = 30000);
  bool ConnectOpen(const char* ssid, uint32_t timeout_ms = 30000);
  bool ConnectWep(const char* ssid, const char* key, uint8_t key_index = 0,
                  uint32_t timeout_ms = 30000);
  bool Disconnect();
  Status ConnectionStatus();
  uint8_t ReasonCode();

  bool SetStaticIp(const Ipv4& ip, const Ipv4& gateway, const Ipv4& subnet);
  bool SetDns(const Ipv4& dns1, const Ipv4& dns2 = Ipv4());
  bool SetHostname(const char* hostname);
  bool NetworkInfo(NetworkAddresses& out);
  bool DnsServers(DnsAddresses& out);

  bool CurrentSsid(char* out, size_t cap);
  bool CurrentBssid(uint8_t out[6]);
  int32_t Rssi();
  uint8_t Encryption();

  int Scan(ScanEntry* out, int max_entries);
  bool Resolve(const char* hostname, Ipv4& out);
  const char* FirmwareVersion();
  uint32_t FirmwareVersionU32();
  bool Mac(uint8_t out[6]);
};

// BLE foundation. Begin() must run after Net::Begin(), because Net owns the
// module reset and both stacks share the same SPI link.
class Bluetooth {
  Bluetooth(Net& net);

  bool Begin(uint32_t timeout_ms = 5000);
  void End();
  bool IsBegun() const;
  void Poll(uint32_t timeout_ms = 0);

  bool Address(uint8_t out[6]) const;
  bool AddressString(char* out, size_t cap) const;
  uint8_t HciVersion() const;
  uint16_t Manufacturer() const;
  uint16_t AclPacketLength() const;
  uint8_t AclPacketCount() const;
  const char* LastError() const;

  bool SetLocalName(const char* name);
  const char* LocalName() const;
  bool SetAppearance(uint16_t appearance);
  bool SetAdvertisingInterval(uint16_t interval_ms);
  bool Advertise();
  bool StopAdvertising();
  bool Advertising() const;
  bool Connected() const;
  uint16_t ConnectionHandle() const;
  bool PeerAddress(uint8_t out[6]) const;
  uint8_t DisconnectReason() const;

  bool AddService(BleService& service);

  bool StartScan(uint16_t interval_ms = 100, uint16_t window_ms = 30,
                 bool active = true);
  bool StopScan();
  int Scan(uint32_t duration_ms = 5000);
  uint8_t ScanResultCount() const;
  const BleScanResult& ScanResultAt(uint8_t index) const;
  bool Scanning() const;

  bool Connect(const BleScanResult& result, uint32_t timeout_ms = 10000);
  bool Connect(const BleAddress& address, uint8_t address_type,
               uint32_t timeout_ms = 10000);
  bool Disconnect(uint32_t timeout_ms = 2000);
  BleGattClient& GattClient();
};

// Builds the 31-byte advertising payload. AddFlags(), AddLocalName(),
// AddAppearance(), AddServiceUuid16() and AddManufacturerData() return false
// when the structure does not fit.
class BleAdvertisingData {
  BleAdvertisingData();
  void Clear();
  bool IsEmpty() const;
  bool AddFlags(uint8_t flags = 0x06);
  bool AddLocalName(const char* name, bool complete = true);
  bool AddAppearance(uint16_t appearance);
  bool AddServiceUuid16(uint16_t uuid);
  bool AddManufacturerData(const void* data, uint8_t len);
  const uint8_t* Data() const;
  uint8_t Length() const;
};

class BleService {
  explicit BleService(const char* uuid);
  bool AddCharacteristic(BleCharacteristic& characteristic);
};

class BleCharacteristic {
  BleCharacteristic(const char* uuid, BleProperty properties,
                    uint16_t max_len = 20);
  bool SetValue(const void* data, uint16_t len);
  const uint8_t* Value() const;
  uint16_t ValueLength() const;
  bool Notify();
  bool Indicate();
  bool Subscribed() const;
  void SetEventHandler(BleEvent event, BleEventHandler handler,
                       void* context = nullptr);
};

class BleGattClient {
  bool Discover(uint32_t timeout_ms = 5000);
  uint8_t ServiceCount() const;
  const BleRemoteService& ServiceAt(uint8_t index) const;
  uint8_t CharacteristicCount() const;
  BleRemoteCharacteristic* CharacteristicAt(uint8_t index);
  BleRemoteCharacteristic* FindCharacteristic(const char* service_uuid,
                                              const char* characteristic_uuid);
  bool Read(BleRemoteCharacteristic& characteristic);
  bool Write(BleRemoteCharacteristic& characteristic, const void* data,
             uint16_t len, bool with_response = true);
  bool Subscribe(BleRemoteCharacteristic& characteristic, bool enable = true);
};

class TcpSocket {
  TcpSocket(Net& net);
  bool Connect(const Ipv4& ip, uint16_t port, uint32_t timeout_ms = 10000);
  bool Connect(const char* host, uint16_t port, uint32_t timeout_ms = 10000);
  bool ConnectTls(const char* host, uint16_t port, uint32_t timeout_ms = 20000);
  int Write(const void* data, size_t len);
  int Read(void* buffer, size_t len);
  bool Flush(uint32_t timeout_ms = 2500);
  int Available();
  int Peek();
  bool Connected();
  nina::SocketState State();
  bool Remote(Ipv4& ip, uint16_t& port);
  void Close();
};

class TcpServer {
  TcpServer(Net& net);
  bool Begin(uint16_t port);
  bool Accept(TcpSocket& client);
  bool End();
  nina::SocketState State();
};

class UdpSocket {
  UdpSocket(Net& net);
  bool Begin(uint16_t port);
  bool BeginPacket(const Ipv4& ip, uint16_t port);
  bool BeginPacket(const char* host, uint16_t port);
  int Write(const void* data, size_t len);
  bool EndPacket();
  int ParsePacket();
  int Read(void* buffer, size_t len);
  int Available();
};
```

Notes:

- `Read()` returns the number of bytes copied, `0` when nothing is buffered,
  and a negative value on a socket error.
- `Available()` is zero until the module's data-ready line goes high, then
  reports the number of bytes the module holds.
- `Write()` hands bytes to the module in chunks of at most 1 KiB.
  `Flush()` waits for the module to confirm that the peer acknowledged them.
- Sockets are explicit objects. The module provides five socket slots; the
  driver asks the module for a free one on every connect/listen, so multiple
  sockets can coexist.
- `Bluetooth` shares the `NinaSpiLink` with `Net`. Call `net.Begin()` first;
  `ble.Begin()` starts the BT controller without resetting the module, which is
  what allows WiFi and BLE to coexist. `ble.Poll()` must be called regularly
  because HCI events are not delivered from an interrupt.

## Building and testing

Native tests (no board, no Arduino toolchain):

```sh
make test
```

Compile the sketch and every example for the board through `build.sh`:

```sh
make compile            # just the sketch
make compile-examples   # all examples
make                    # tests + sketch + all examples
make strict             # same, but --clean (cold cache) for every build
```

`build.sh` compiles with `-Wall -Wextra -Wpedantic -Wshadow -Wcast-align
-Wconversion -Wsign-conversion -Wdouble-promotion -Wundef -Wformat=2
-Wformat-security` and `--werror`. A few diagnostics are produced by the
Arduino SAMD core, CMSIS and the bundled SPI library; those specific warning
classes stay warnings (they are listed in `build.sh`) so that a clean
`--werror` build fails only on project code.

Direct use:

```sh
./build.sh --werror --clean --include-dir include \
  -b arduino:samd:mkrwifi1010 .
./build.sh --werror --clean --include-dir include \
  -b arduino:samd:mkrwifi1010 --library . examples/TlsGet
```

`build.sh --help` lists all options (`-b`, `-o`, `-w`, `--library`,
`--include-dir`, `--clean`, `--werror`).

## Code style

The project follows the
[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)
and is formatted with `clang-format` using `BasedOnStyle: Google`
(see `.clang-format`). In practice this means:

- snake_case file names and `.cc` sources
- `PascalCase` functions and `kConstantName` enumerators
- `snake_case` variables and parameters, trailing underscore for class members
- `enum class` for every enumeration
- `#ifndef DASHNET_<PATH>_<FILE>_H_` header guards
- includes grouped and sorted (related header, C, C++, libraries, project)

Useful targets:

```sh
make format         # apply clang-format
make format-check   # fail if anything is not formatted
make headers-check  # compile every header on its own
make check          # format-check + cold strict build + tests
```

Arduino-mandated exceptions, documented here because they differ from the
guide:

- The sketch is `dash.ino` (Arduino requires a directory-matching `.ino`).
- The language level is C++11 (`gnu++11`), because that is what the Arduino
  SAMD core provides; the guide targets C++20.
- Public headers live in `include/dash/` and are included as `"dash/..."`;
  builds must add `-Iinclude` (`make` and `build.sh --include-dir include`
  do this).
- `src/dash_net.h` is a one-line forwarder to `include/dash/dash_net.h`.
  The Arduino library resolver only offers headers at the root of `src/` as
  candidates, so this shim is required for `--library` builds. The stock
  Arduino IDE additionally needs
  `compiler.cpp.extra_flags=-I<repo>/include`; the supported build entry
  points are `make` and `build.sh`.

## Protocol notes

Frames use `0xE0` as start marker, `0xEE` as end marker and `0xEF` as error
marker. A reply sets bit 7 of the opcode.

```
host -> module:  0xE0 | cmd      | nParam | [len + data]*        | 0xEE
module -> host:  0xE0 | cmd|0x80 | nParam | [len8/len16 + data]* | 0xEE
```

Non-obvious details that the driver reproduces:

- Command frames are padded with `0xFF` bytes to a multiple of four.
- Commands with the `0x40` flag set (`kSendDataTcp`, `kGetDatabufTcp`,
  `kInsertDatabuf`, ...) use 16-bit parameter lengths.
- The `ACK` line is low when the module is ready and high while a transaction
  is selected. The reply is read in a second chip-select window after the
  module lowers `ACK` again.
- Reset sequence: `GPIO0` high, `RESETN` low for 10 ms, release, wait 750 ms,
  then release `GPIO0` and switch it to input.
- IPv4 addresses travel as a native-endian `uint32_t` when written to the
  module, which on the little-endian SAMD21 means the address bytes are
  reversed on the wire. Addresses read back (IP configuration, DNS) are in
  natural order.
- `kAvailDataTcp` and `kSendDataTcp` replies carry 16-bit little-endian
  values; the frame layer reads them as short parameters.
- A join is started by the configuration command itself: `kSetPassphrase` for
  WPA2, `kSetKey` for WEP and `kSetNet` for open networks. The module replies
  only after that blocking join (and DHCP), so the frame timeout must cover the
  whole connect budget.
- NINA firmware 1.4.x ignores the `startClientTcp` timeout parameter and can
  block a connect for about 20 s. The driver waits for and drains that reply
  before reusing the socket pool, so a failed connect cannot desynchronise the
  next transaction.

### BLE vHCI pipe

BLE is a raw HCI byte stream over NINA commands `0x4A`..`0x4F`. The firmware
facts are not uniform with the WiFi commands:

- `kBleBegin` answers with an `esp_err_t`; **0** means success. This is not the
  WiFi `kAck` (`0x01`) convention.
- `kBleAvailable` returns a 2-byte **big-endian** count.
- `kBleRead` takes a 2-byte **little-endian** maximum size in an ordinary
  8-bit-length parameter, but its reply uses the 16-bit **big-endian** length
  convention. Reading more than the ring currently holds returns zero bytes.
- `kBleWrite` uses a 16-bit big-endian length parameter. Its reply is a 2-byte
  little-endian echo of the number of bytes accepted. That echo is not proof
  that the controller accepted the HCI command: `Hci` still waits for the HCI
  Command Complete/Status event.
- The controller-to-host ring is only 256 bytes, so reads are chunked and HCI
  packets may span several transactions.
- The firmware's `kBlePeek` handler does not return the ring item. The driver
  avoids it and implements peek by reading one byte into a pushback buffer when
  the GATT layers need it.
- `GPIO0` only reflects WiFi socket data on the NINA firmware, so BLE must poll
  `kBleAvailable` instead of using the data-ready line.
- The ESP32 controller reports a connection with the **LE Enhanced Connection
  Complete** subevent (`0x0A`), even though the driver uses legacy
  advertising. The driver accepts both `0x0A` and the legacy `0x01` event.

## Limitations

- IPv4 only (the module protocol has no IPv6).
- Module-side TLS validates against the firmware's built-in CA bundle; custom
  CA injection is not implemented. `TLS_BEARSSL_MODE` (SAMD21-side TLS with
  the ATECC608A trust anchor) is a separate optional phase.
- A scan returns at most 10 networks, the limit of the module's reply.
- The driver requires NINA firmware 1.4.0 or newer for the extended
  `kStartClientTcp` command used by the TLS and hostname paths.
- `DnsServers()` requires NINA firmware 3.0 or newer. Firmware 1.4.x has no
  handler for `kGetDnsConfig` and answers with the error marker; `DnsServers()`
  returns false there. Name resolution still works because it runs inside the
  module.
- BLE requires NINA firmware 3.0.0 or newer. Firmware 1.4.x has no handler for
  the BLE vHCI commands, so `Bluetooth::Begin()` fails with a firmware error.
- BLE currently covers controller bring-up, HCI, peripheral advertising and a
  GATT server (services, characteristics, read/write/notify/indicate).
  Scanning/central mode, pairing, bonding and encryption are not available yet.
- HCI ACL flow control (Number Of Completed Packets) is not tracked yet; keep
  notification bursts modest. The central notification path is verified at
  1 Hz in `BleNotify`.
- The GATT client reads values up to 32 bytes and does not implement Read Blob
  or long writes yet.
- HCI ACL flow-control credits are not tracked; notification bursts should stay
  modest. `BleWifiCoexist` verifies shared-link operation, but does not hold a
  simultaneous WiFi connection and BLE connection because repository tests do
  not contain WiFi credentials.

## Safety

The library never writes the module firmware. The worst case for a bug is a
module reset, not a bricked board.

## License

MIT. The NINA protocol opcodes and framing rules are interoperability facts.
No code from `WiFiNINA` (LGPL-2.1) or `Arduino_SpiNINA` (MPL-2.0) is linked
or copied.
