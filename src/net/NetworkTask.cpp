#include "NetworkTask.h"

#include <Arduino.h>

#include "net/WifiManager.h"
#include "web/WebInterface.h"

namespace room
{
namespace
{
constexpr uint32_t kStackBytes = 12288;
constexpr UBaseType_t kPriority = 1;
constexpr BaseType_t kCore = 0;

void run(void* parameter)
{
  SharedState& shared = *static_cast<SharedState*>(parameter);
  static WifiManager wifi(shared);
  static WebInterface web(shared, wifi);
  wifi.begin();
  web.begin();
  for (;;)
  {
    wifi.update(millis());
    web.update();
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}
}  // namespace

bool startNetworkTask(SharedState& shared)
{
  return xTaskCreatePinnedToCore(run, "room-net", kStackBytes, &shared, kPriority, nullptr,
                                 kCore) == pdPASS;
}
}  // namespace room
