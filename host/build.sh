#!/bin/bash
# คอมไพล์ตู้เสมือน (ต้องเคยรัน .venv-pio/bin/pio test -e native หนึ่งครั้งเพื่อโหลด ArduinoJson)
set -e
cd "$(dirname "$0")/.."
JSON=.pio/libdeps/native/ArduinoJson/src
[ -d "$JSON" ] || { echo "ไม่พบ ArduinoJson: รัน .venv-pio/bin/pio test -e native ก่อน"; exit 1; }
mkdir -p host/build
c++ -std=gnu++17 -O1 -Wall -Wextra -Ilib/gl_core/src -I"$JSON" \
  host/vcab.cpp lib/gl_core/src/cabinet.cpp lib/gl_core/src/control.cpp lib/gl_core/src/config_model.cpp \
  -o host/build/vcab
echo "built host/build/vcab"
