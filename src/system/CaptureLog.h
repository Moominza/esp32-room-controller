#pragma once

// On-device recording of raw radar bytes, for physical tests without a cable.
//
// append() runs on the sensing core. start(), stop() and reading run on the
// network task; read only while not recording.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "CaptureBuffer.h"

namespace room
{
class CaptureLog
{
public:
  void begin() { mutex_ = xSemaphoreCreateMutex(); }

  // Clears any earlier recording. Returns false if memory is not available.
  bool start();
  void stop();
  void append(uint32_t nowMs, const uint8_t* data, size_t length);

  bool recording() const { return recording_; }
  // True if the last recording stopped because the buffer filled up.
  bool full() const { return full_; }
  const CaptureBuffer& buffer() const { return buffer_; }

private:
  SemaphoreHandle_t mutex_ = nullptr;
  CaptureBuffer buffer_;
  uint8_t* memory_ = nullptr;
  size_t memorySize_ = 0;
  volatile bool recording_ = false;
  volatile bool full_ = false;
};
}  // namespace room
