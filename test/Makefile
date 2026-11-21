CXX ?= c++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Wpedantic -Wshadow -Wcast-align \
	-Wconversion -Wsign-conversion -Wdouble-promotion -Wundef \
	-Wformat=2 -Wformat-security -Werror -O2 -g

ROOT := ..
CPPFLAGS ?= -I$(ROOT)/include -I$(ROOT)/test

BUILD := build
COMMON := $(ROOT)/src/dash/nina_frame.cc $(ROOT)/test/sim/fake_nina.cc
BLE_COMMON := $(COMMON) $(ROOT)/src/dash/ble_transport.cc
BLE_GATT := $(ROOT)/src/dash/ble_uuid.cc $(ROOT)/src/dash/ble_gatt.cc \
	$(ROOT)/src/dash/ble_gatt_client.cc
BINS := $(BUILD)/frame_codec_test $(BUILD)/station_test $(BUILD)/socket_test \
	$(BUILD)/ble_transport_test $(BUILD)/hci_test $(BUILD)/ble_test \
	$(BUILD)/gatt_test $(BUILD)/central_test

HEADERS := $(wildcard $(ROOT)/include/dash/*.h) $(wildcard $(ROOT)/test/sim/*.h)

all: test

$(BUILD)/frame_codec_test: $(COMMON) $(ROOT)/test/frame_codec_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(COMMON) $(ROOT)/test/frame_codec_test.cc -o $@

$(BUILD)/station_test: $(COMMON) $(ROOT)/src/dash/nina_wifi.cc $(ROOT)/test/station_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(COMMON) $(ROOT)/src/dash/nina_wifi.cc $(ROOT)/test/station_test.cc -o $@

$(BUILD)/socket_test: $(COMMON) $(ROOT)/src/dash/nina_socket.cc $(ROOT)/test/socket_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(COMMON) $(ROOT)/src/dash/nina_socket.cc $(ROOT)/test/socket_test.cc -o $@

$(BUILD)/ble_transport_test: $(BLE_COMMON) $(ROOT)/test/ble_transport_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(BLE_COMMON) $(ROOT)/test/ble_transport_test.cc -o $@

$(BUILD)/hci_test: $(BLE_COMMON) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/test/hci_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(BLE_COMMON) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/test/hci_test.cc -o $@

$(BUILD)/ble_test: $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/ble_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/ble_test.cc -o $@

$(BUILD)/gatt_test: $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/gatt_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/gatt_test.cc -o $@

$(BUILD)/central_test: $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/central_test.cc $(HEADERS)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(BLE_COMMON) $(BLE_GATT) $(ROOT)/src/dash/ble_hci.cc $(ROOT)/src/dash/ble_advertising.cc $(ROOT)/src/dash/ble.cc $(ROOT)/test/central_test.cc -o $@

test: $(BINS)
	./$(BUILD)/frame_codec_test
	./$(BUILD)/station_test
	./$(BUILD)/socket_test
	./$(BUILD)/ble_transport_test
	./$(BUILD)/hci_test
	./$(BUILD)/ble_test
	./$(BUILD)/gatt_test
	./$(BUILD)/central_test

clean:
	rm -rf $(BUILD)

.PHONY: all test clean
