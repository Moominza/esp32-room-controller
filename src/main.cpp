#include <Arduino.h>

#include "app/AppController.h"

namespace
{
room::AppController app;
}

void setup()
{
  app.begin();
}

void loop()
{
  app.update();
  delay(1);  // yield to the idle task
}
