#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <sys/time.h>
#include "Settings.h"
#include "Board.h"
#include "Forecast.h"
#include "Infrared.h"
#include "Page.h"

WebServer server(80);
QueueHandle_t weatherQueue = nullptr;
float inside = NAN;
int fanMode = 1, fanSpeed = 0, alarmMinute = -1;
long long lastAlarm = -1;
uint32_t countdownDue = 0, soundAt = 0;
bool sound = false, hasWeather = false;
weather::Forecast outside = {};
uint32_t weatherAt = 0;

void weatherLoop(void *) {
  for (;;) {
    uint32_t wait = 10000;
    if (WiFi.isConnected() && time(nullptr) > 1704067200) {
      weather::Forecast fresh = {};
      const char *error = weather::download(LATITUDE,LONGITUDE,fresh);
      if (error) {
        Serial.println(error);
        wait = 120000;
      } else {
        xQueueOverwrite(weatherQueue,&fresh);
        wait = 900000;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(wait));
  }
}

void startCountdown(uint32_t minutes) {
  countdownDue = minutes ? millis() + minutes * 60000U : 0;
  // 零保留给“未启动”，恰在计数回绕时到期则延后 1 ms。
  if (minutes && !countdownDue) countdownDue = 1;
}

void ring(uint32_t now) {
  ledcWrite(board::BUZZER,100);
  sound = true;
  soundAt = now;
}

void updateFan() {
  int desired = fanSpeed;
  if (fanMode == 0) desired = 0;
  else if (fanMode == 2) desired = 85;
  else if (!isfinite(inside) || inside <= 26) desired = 0;
  else if (inside >= 28) desired = inside >= 32 ? 100 : 65;
  if (desired != fanSpeed) {
    board::fan(desired);
    fanSpeed = desired;
  }
}

void tickClock() {
  uint32_t now = millis();
  if (countdownDue && int32_t(now - countdownDue) >= 0) {
    countdownDue = 0;
    ring(now);
  }
  if (sound && now - soundAt >= 1400) {
    ledcWrite(board::BUZZER,0);
    sound = false;
  }
  time_t epoch = time(nullptr);
  if (epoch > 1704067200) {
    struct tm t;
    localtime_r(&epoch,&t);
    if (t.tm_hour*60 + t.tm_min == alarmMinute && lastAlarm != epoch/60) {
      lastAlarm = epoch/60;
      ring(now);
    }
    if ((now/5000)%2 == 0) {
      board::showTime(t.tm_hour,t.tm_min);
      return;
    }
  }
  board::showTemp(inside);
}

void sendState() {
  char timeText[12] = "--:--", roomText[16] = "--", forecastText[80] = "等待联网";
  time_t now = time(nullptr);
  if (now > 1704067200) {
    struct tm local;
    localtime_r(&now,&local);
    strftime(timeText,sizeof(timeText),"%H:%M:%S",&local);
  }
  if (isfinite(inside)) snprintf(roomText,sizeof(roomText),"%.1f",inside);
  if (hasWeather) {
    snprintf(forecastText,sizeof(forecastText),"%.1f °C · %s · %lu 分钟前",outside.temperature,
      weather::description(outside.code),(unsigned long)((millis()-weatherAt)/60000));
  }
  char json[400];
  long remaining = countdownDue ? max(0L,long(int32_t(countdownDue - millis()) + 999)/1000) : 0;
  snprintf(json,sizeof(json),
    "{\"time\":\"%s\",\"room\":\"%s\",\"weather\":\"%s\",\"fan\":%d,\"speed\":%d,"
    "\"light\":%d,\"timer\":%ld,\"alarm\":%d}",timeText,roomText,forecastText,fanMode,fanSpeed,
    lamp::lit ? lamp::lampColor : 0, remaining, alarmMinute);
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json; charset=utf-8",json);
}

void applyCommand() {
  if (server.header("X-Desk") != "local") { server.send(403); return; }
  String arg = server.arg("value");
  char *end = nullptr;
  long long v = strtoll(arg.c_str(),&end,10);
  if (!arg.length() || *end) { server.send(400); return; }
  String op = server.arg("op");
  if (op=="light" && v>=0 && v<=4) {
    if (v || lamp::lit) lamp::useAction(v);
  } else if (op=="fan" && v>=0 && v<=2) {
    fanMode = v;
    updateFan();
  } else if (op=="timer" && v>=0 && v<=180) {
    startCountdown(uint32_t(v));
  } else if (op=="alarm" && v>=-1 && v<1440) {
    alarmMinute = v;
  } else if (op=="clock" && v>1704067200LL && v<4102444800LL) {
    timeval current = {time_t(v),0};
    settimeofday(&current,nullptr);
  } else { server.send(400); return; }
  sendState();
}

void setup() {
  Serial.begin(115200);
  board::beginKeys();
  board::beginTemp();
  board::beginFan();
  board::beginPixels();
  board::beginDisplay();
  ledcAttachChannel(board::BUZZER,1200,8,6);
  lamp::begin();
  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAP(AP_NAME,AP_PASSWORD)) Serial.println("SoftAP failed");
  Serial.println(WiFi.softAPIP());
  configTime(8*3600,0,"ntp.aliyun.com","pool.ntp.org");
  if (HOME_WIFI[0]) {
    WiFi.setAutoReconnect(true);
    WiFi.begin(HOME_WIFI,HOME_PASSWORD);
    weatherQueue = xQueueCreate(1,sizeof(weather::Forecast));
    if (weatherQueue && xTaskCreate(weatherLoop,"weather",14336,nullptr,1,nullptr)!=pdPASS)
      Serial.println("Weather task failed");
  }
  const char *headers[] = {"X-Desk"};
  server.collectHeaders(headers,1);
  server.on("/",[](){ server.send_P(200,"text/html; charset=utf-8",PAGE); });
  server.on("/state",HTTP_GET,sendState);
  server.on("/set",HTTP_POST,applyCommand);
  server.begin();
}

void loop() {
  inside = board::temperature();
  if (weatherQueue && xQueueReceive(weatherQueue,&outside,0)==pdTRUE) {
    hasWeather = true;
    weatherAt = millis();
  }
  lamp::poll();
  if (board::pressed(0)) lamp::useAction(0);
  if (board::pressed(1)) fanMode = (fanMode+1)%3;
  if (board::pressed(2)) startCountdown(25);
  if (board::pressed(3)) {
    countdownDue = 0;
    fanMode = 0;
    sound = false;
    ledcWrite(board::BUZZER,0);
  }
  updateFan();
  tickClock();
  server.handleClient();
  delay(4);
}
