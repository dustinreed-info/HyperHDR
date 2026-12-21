#pragma once
// Local overrides go in edge_local.h, never in this file. Blank defaults leave Wi-Fi and RX off.
constexpr char networkName[] = "";
constexpr char networkPassword[] = "";
constexpr uint8_t destination[] = {0, 0, 0, 0};
constexpr gpio_num_t signalPin = GPIO_NUM_4;
constexpr edge::Layout sourceLayout{31, 17, 0, false};
