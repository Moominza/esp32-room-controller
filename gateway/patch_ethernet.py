"""Bound Ethernet 2.0.2's otherwise unbounded SEND_OK wait.

setConnectionTimeout() only bounds connect/stop, not socketSend(). This is a
local, reproducible dependency patch, not a change to global Arduino libraries.
"""
from pathlib import Path
Import("env")

path = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV") / "Ethernet/src/socket.cpp"
source = path.read_text()
marker = "// ROOM_GATEWAY_BOUNDED_SEND"
if marker not in source:
    begin = source.index("uint16_t EthernetClass::socketSend(")
    end = source.index("uint16_t EthernetClass::socketSendAvailable", begin)
    section = source[begin:end]
    section = section.replace("uint8_t status=0;", "uint32_t sendStarted = millis(); " + marker + "\n\tuint8_t status=0;", 1)
    section = section.replace("\t\tyield();\n\t} while (freesize < ret);", "\t\tif (millis() - sendStarted >= 40) { socketClose(s); return 0; }\n\t\tyield();\n\t} while (freesize < ret);", 1)
    needle = "\twhile ( (W5100.readSnIR(s) & SnIR::SEND_OK) != SnIR::SEND_OK ) {"
    assert needle in section, "Ethernet socketSend API changed"
    section = section.replace(needle, needle + "\n\t\tif (millis() - sendStarted >= 40) {\n\t\t\tSPI.endTransaction(); socketClose(s); return 0;\n\t\t}", 1)
    assert section.count("sendStarted >= 40") == 2
    path.write_text(source[:begin] + section + source[end:])
