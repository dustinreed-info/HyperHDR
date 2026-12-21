#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <driver/rmt_rx.h>
#include "EdgeDecoder.h"
#if __has_include("edge_local.h")
#include "edge_local.h"
#else
#include "edge_example.h"
#endif

namespace {
constexpr auto pixels = 2 * (sourceLayout.across + sourceLayout.down);
static_assert(sourceLayout.across && sourceLayout.down && pixels <= 320 && sourceLayout.bottomLeft < pixels);
constexpr uint16_t port = 21324;
constexpr uint32_t minSendMs = 16;
alignas(16) rmt_symbol_word_t data[24 * pixels + 4];
uint8_t packet[edge::packetBytes];
rmt_channel_handle_t channel = nullptr;
QueueHandle_t complete = nullptr;
WiFiUDP udp;
bool armed = false;
uint32_t lastSend = 0, lastReport = 0, valid = 0, sent = 0, invalid = 0, missed = 0;

// Only pass a length from ISR context. The single DMA buffer remains idle until the consumer rearms it.
bool IRAM_ATTR finished(rmt_channel_handle_t, const rmt_rx_done_event_data_t* event, void*) {
  BaseType_t higher = pdFALSE;
  const size_t length = event->num_symbols;
  xQueueSendFromISR(complete, &length, &higher);
  return higher == pdTRUE;
}

// Disallow a DNS lookup, broadcast destination or public host.
bool configured() {
  const auto* ip = destination;
  return networkName[0] && networkPassword[0] && ip[3] != 0 && ip[3] != 255 &&
      (ip[0] == 10 || (ip[0] == 192 && ip[1] == 168) || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32));
}

// The RMT receiver treats a long idle as a frame boundary, including partial frames.
bool arm() {
  rmt_receive_config_t rx{};
  rx.signal_range_min_ns = 100;
  rx.signal_range_max_ns = 10000;
  return rmt_receive(channel, data, sizeof(data), &rx) == ESP_OK;
}

// A failed hardware setup leaves the relay idle without starting the network.
bool startInput() {
  complete = xQueueCreate(1, sizeof(size_t));
  if (!complete) return false;
  rmt_rx_channel_config_t rx{};
  rx.gpio_num = signalPin;
  rx.clk_src = RMT_CLK_SRC_DEFAULT;
  rx.resolution_hz = 10000000;
  rx.mem_block_symbols = sizeof(data) / sizeof(data[0]);
  rx.flags.with_dma = 1;
  if (rmt_new_rx_channel(&rx, &channel) != ESP_OK) return false;
  rmt_rx_event_callbacks_t events{};
  events.on_recv_done = finished;
  return rmt_rx_register_event_callbacks(channel, &events, nullptr) == ESP_OK && rmt_enable(channel) == ESP_OK;
}
} // namespace

// This build belongs only on a separate test board with a compatible logic-level lighting source.
void setup() {
  Serial.begin(115200);
  if (!configured() || !startInput()) {
    Serial.println("Idle. Check local relay settings and RMT setup.");
    return;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(networkName, networkPassword);
  armed = true;
}

// Rearm before Wi-Fi work. A missing, short or malformed input never refreshes the previous colors.
void loop() {
  if (!armed) { delay(1000); return; }
  static bool waiting = false;
  if (!waiting && !arm()) { ++missed; delay(100); return; }
  waiting = true;
  size_t n = 0;
  if (xQueueReceive(complete, &n, pdMS_TO_TICKS(200)) == pdTRUE) {
    const bool good = edge::decode(data, n, sourceLayout, packet);
    waiting = arm();
    if (!waiting) ++missed;
    if (good) ++valid;
    else ++invalid;
    const uint32_t now = millis();
    if (good && now - lastSend >= minSendMs && WiFi.status() == WL_CONNECTED) {
      lastSend = now;
      if (udp.beginPacket(IPAddress(destination[0], destination[1], destination[2], destination[3]), port) &&
          udp.write(packet, sizeof(packet)) == sizeof(packet) && udp.endPacket()) ++sent;
      else ++missed;
    }
  }
  if (millis() - lastReport >= 5000) {
    lastReport = millis();
    Serial.printf("Valid %lu  Sent %lu  Rejected %lu  Errors %lu\n",
                  (unsigned long)valid, (unsigned long)sent, (unsigned long)invalid, (unsigned long)missed);
  }
}
