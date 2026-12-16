#pragma once
#include "Board.h"
#include <Preferences.h>
namespace lamp {
constexpr int IR_PIN = 34;  // GPIO34 只支持输入，没有内部上拉
const char *const actions[] = {"power", "red", "green", "blue", "white"};
const uint8_t palette[][3] = {{0, 0, 0}, {32, 0, 0}, {0, 32, 0}, {0, 0, 32}, {16, 16, 16}};
Preferences lampPrefs;
bool storageOK = false, lit = false;
int lampColor = 4, learning = -1;
uint32_t savedCodes[5] = {};
uint32_t learningAt = 0;
portMUX_TYPE irMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t pendingCode = 0;

// 解调接收头空闲时为高电平。相邻下降沿的间隔包括载波脉冲及其后的空隙。
// NEC 引导约 13.5 ms，数据 0 约 1.125 ms，数据 1 约 2.25 ms。
void ARDUINO_ISR_ATTR onIrEdge() {
  static uint32_t previous = 0, value = 0;
  static int bitIndex = -1;
  uint32_t now = micros();
  uint32_t gap = now - previous;
  previous = now;
  if (gap >= 12500 && gap <= 14500) {
    value = 0;
    bitIndex = 0;
    return;
  }
  if (bitIndex < 0) return;
  if (gap >= 1750 && gap <= 2750) value |= 1UL << bitIndex;
  else if (gap < 800 || gap > 1450) {
    bitIndex = -1;
    return;
  }
  if (++bitIndex == 32) {
    bitIndex = -1;
    portENTER_CRITICAL_ISR(&irMux);
    pendingCode = value;
    portEXIT_CRITICAL_ISR(&irMux);
  }
}

void useAction(int action) {
  if (action == 0) lit = !lit;
  else {
    lampColor = action;
    lit = true;
  }
  const uint8_t *rgb = palette[lit ? lampColor : 0];
  board::color(rgb[0], rgb[1], rgb[2]);
  Serial.printf("Lamp: %s\n", lit ? actions[lampColor] : "off");
}

void listMappings() {
  Serial.println("1..5 learn | p/r/g/b/w test | x cancel | ? list");
  for (int i = 0; i < 5; ++i) {
    Serial.printf("%d %s  0x%08lX\n", i + 1, actions[i], (unsigned long)savedCodes[i]);
  }
}

void serialCommand(char c) {
  if (c >= '1' && c <= '5') {
    learning = c - '1';
    learningAt = millis();
    Serial.printf("Learning %s: press a remote key within 15 s\n", actions[learning]);
  } else if (c == 'x') {
    learning = -1;
    Serial.println("Cancelled");
  } else if (c == '?') {
    listMappings();
  } else {
    for (int i = 0; i < 5; ++i) {
      if (c == "prgbw"[i]) {
        learning = -1;
        useAction(i);
        break;
      }
    }
  }
}

void receiveCode(uint32_t code) {
  // 保留完整地址，核对命令字节与反码。忽略 NEC 长按时的短重复帧。
  if ((uint8_t(code >> 16) ^ uint8_t(code >> 24)) != 0xff) return;
  Serial.printf("NEC 0x%08lX\n", (unsigned long)code);
  int found = -1;
  for (int i = 0; i < 5; ++i) {
    if (savedCodes[i] == code) found = i;
  }
  if (learning < 0) {
    if (found >= 0) useAction(found);
    else Serial.println("Unassigned. Send 1..5 to learn.");
    return;
  }
  if (found >= 0 && found != learning) {
    Serial.printf("Already used for %s. Try a different key.\n", actions[found]);
    return;
  }
  int action = learning;
  learning = -1;
  savedCodes[action] = code;
  if (storageOK && lampPrefs.putUInt(actions[action], code) == sizeof(code)) {
    Serial.println("Saved");
  } else {
    Serial.println("NVS write failed. Mapping only available until reset.");
  }
  useAction(action);
}

inline void begin() {
  storageOK = lampPrefs.begin("p21nec", false);
  if (storageOK) {
    for (int i = 0; i < 5; ++i) savedCodes[i] = lampPrefs.getUInt(actions[i], 0);
  } else Serial.println("NVS unavailable. New mappings are temporary.");
  pinMode(IR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(IR_PIN), onIrEdge, FALLING);
  listMappings();
}

inline void poll() {
  while (Serial.available()) serialCommand(char(Serial.read()));
  if (learning >= 0 && millis() - learningAt >= 15000) {
    learning = -1;
    Serial.println("Learning timed out");
  }
  portENTER_CRITICAL(&irMux);
  uint32_t code = pendingCode;
  pendingCode = 0;
  portEXIT_CRITICAL(&irMux);
  if (code) receiveCode(code);
}
}
