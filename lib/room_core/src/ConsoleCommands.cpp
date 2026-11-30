#include "ConsoleCommands.h"

#include <ctype.h>
#include <string.h>

namespace room
{
Command parseCommand(const char* line)
{
  if (line == nullptr)
  {
    return Command::Empty;
  }

  char text[LineBuffer::kCapacity];
  size_t n = 0;
  bool pendingSpace = false;
  for (const char* p = line; *p != '\0'; p++)
  {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (isspace(c))
    {
      pendingSpace = n > 0;
      continue;
    }
    if (n + 2 >= sizeof(text))
    {
      return Command::Unknown;
    }
    if (pendingSpace)
    {
      text[n++] = ' ';
      pendingSpace = false;
    }
    text[n++] = static_cast<char>(toupper(c));
  }
  text[n] = '\0';

  if (n == 0)
  {
    return Command::Empty;
  }

  static const struct
  {
    const char* name;
    Command command;
  } kCommands[] = {
      {"HELP", Command::Help},
      {"STATUS", Command::Status},
      {"RADAR", Command::Radar},
      {"CONFIG", Command::Config},
      {"ENGINEERING ON", Command::EngineeringOn},
      {"ENGINEERING OFF", Command::EngineeringOff},
      {"GATES", Command::Gates},
      {"RAW", Command::Raw},
      {"SENSOR", Command::Sensor},
      {"SENSOR LD2450", Command::SensorLd2450},
      {"SENSOR LD2410C", Command::SensorLd2410c},
      {"ZONES", Command::Zones},
      {"TRACK SINGLE", Command::TrackSingle},
      {"TRACK MULTI", Command::TrackMulti},
      {"TRACK STATUS", Command::TrackStatus},
      {"KEY", Command::Key},
      {"WIFI", Command::Wifi},
      {"MQTT", Command::Mqtt},
      {"RESTART", Command::Restart},
  };

  for (const auto& entry : kCommands)
  {
    if (strcmp(text, entry.name) == 0)
    {
      return entry.command;
    }
  }
  return Command::Unknown;
}

bool LineBuffer::push(char c)
{
  if (c == '\r' || c == '\n')
  {
    const bool complete = length_ > 0 && !overflow_;
    if (complete)
    {
      line_[length_] = '\0';  // left intact by the second half of CR/LF
    }
    length_ = 0;
    overflow_ = false;
    return complete;
  }
  if (c == '\b' || c == 0x7F)
  {
    if (length_ > 0)
    {
      length_--;
    }
    return false;
  }
  if (length_ + 1 >= kCapacity)
  {
    overflow_ = true;
    return false;
  }
  line_[length_++] = c;
  return false;
}
}  // namespace room
