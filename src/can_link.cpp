#include "can_link.h"

#include <Arduino.h>
#include <string.h>

#include "config.h"
#include "freertos/FreeRTOS.h"

static twai_timing_config_t timingFor(uint32_t bitrate) {
  switch (bitrate) {
    case 250000:
      return TWAI_TIMING_CONFIG_250KBITS();
    case 1000000:
      return TWAI_TIMING_CONFIG_1MBITS();
    case 500000:
    default:
      return TWAI_TIMING_CONFIG_500KBITS();
  }
}

bool CanLink::install(twai_mode_t mode, uint32_t bitrate) {
  if (running_) end();

  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(
      (gpio_num_t)PIN_CAN_TX, (gpio_num_t)PIN_CAN_RX, mode);
  g.rx_queue_len = 64;
  g.tx_queue_len = 8;

  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  twai_timing_config_t t = timingFor(bitrate);

  if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
  if (twai_start() != ESP_OK) {
    twai_driver_uninstall();
    return false;
  }

  running_ = true;
  return true;
}

bool CanLink::beginListenOnly(uint32_t bitrate) {
  return install(TWAI_MODE_LISTEN_ONLY, bitrate);
}

bool CanLink::beginNormal(uint32_t bitrate) {
  return install(TWAI_MODE_NORMAL, bitrate);
}

void CanLink::end() {
  if (!running_) return;
  twai_stop();
  twai_driver_uninstall();
  running_ = false;
}

bool CanLink::receive(twai_message_t &msg, uint32_t timeoutMs) {
  if (!running_) return false;
  return twai_receive(&msg, pdMS_TO_TICKS(timeoutMs)) == ESP_OK;
}

bool CanLink::send(uint32_t id, const uint8_t *data, uint8_t len, bool extended) {
  if (!running_ || len > 8) return false;

  twai_message_t m;
  memset(&m, 0, sizeof(m));
  m.identifier = id;
  m.extd = extended ? 1 : 0;
  m.rtr = 0;
  m.ss = 0;
  m.self = 0;
  m.data_length_code = len;
  if (data != nullptr && len > 0) memcpy(m.data, data, len);

  return twai_transmit(&m, pdMS_TO_TICKS(20)) == ESP_OK;
}
