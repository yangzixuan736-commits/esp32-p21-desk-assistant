#pragma once
#include <Arduino.h>
#include <cJSON.h>
#include <esp_http_client.h>
#include "Trust.h"

// 使用 ESP32 开发板包随附的 HTTPS 客户端、根证书包与 cJSON。
namespace weather {

struct Day {
  char date[11];
  int low, high, rain, code;
};

struct Forecast {
  char localTime[17];
  float temperature;
  int humidity, code;
  Day days[3];
};

inline const char *description(int code) {
  if (code == 0) return "CLEAR";
  if (code == 1) return "FAIR";
  if (code == 2) return "SUN/CLOUD";
  if (code == 3) return "CLOUDY";
  if (code == 45 || code == 48) return "FOG";
  if (code >= 51 && code <= 57) return "DRIZZLE";
  if (code >= 61 && code <= 67) return "RAIN";
  if (code >= 71 && code <= 77) return "SNOW";
  if (code >= 80 && code <= 82) return "SHOWERS";
  if (code == 85 || code == 86) return "SNOW";
  if (code >= 95 && code <= 99) return "STORM";
  return "OTHER";
}

inline bool number(cJSON *value, double lo, double hi) {
  return cJSON_IsNumber(value) && value->valuedouble >= lo && value->valuedouble <= hi;
}

inline cJSON *field(cJSON *object, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(object, key);
}

inline bool parse(cJSON *root, Forecast &out) {
  cJSON *current = field(root, "current");
  cJSON *daily = field(root, "daily");
  if (!cJSON_IsObject(current) || !cJSON_IsObject(daily)) return false;
  cJSON *stamp = field(current, "time");
  cJSON *temp = field(current, "temperature_2m");
  cJSON *rh = field(current, "relative_humidity_2m");
  cJSON *code = field(current, "weather_code");
  if (!cJSON_IsString(stamp) || strlen(stamp->valuestring) != 16 ||
      !number(temp, -120, 80) || !number(rh, 0, 100) || !number(code, 0, 99)) return false;
  memcpy(out.localTime, stamp->valuestring, sizeof(out.localTime));
  out.localTime[10] = ' ';
  out.temperature = temp->valuedouble;
  out.humidity = rh->valueint;
  out.code = code->valueint;
  for (int i = 0; i < 3; ++i) {
    cJSON *date = cJSON_GetArrayItem(field(daily, "time"), i);
    cJSON *low = cJSON_GetArrayItem(field(daily, "temperature_2m_min"), i);
    cJSON *high = cJSON_GetArrayItem(field(daily, "temperature_2m_max"), i);
    cJSON *rain = cJSON_GetArrayItem(field(daily, "precipitation_probability_max"), i);
    cJSON *sky = cJSON_GetArrayItem(field(daily, "weather_code"), i);
    if (!cJSON_IsString(date) || strlen(date->valuestring) != 10 ||
        !number(low, -120, 80) || !number(high, -120, 80) || !number(sky, 0, 99) ||
        low->valuedouble > high->valuedouble) return false;
    Day &d = out.days[i];
    memcpy(d.date, date->valuestring, sizeof(d.date));
    d.low = lround(low->valuedouble);
    d.high = lround(high->valuedouble);
    d.rain = number(rain, 0, 100) ? rain->valueint : -1;
    d.code = sky->valueint;
  }
  return true;
}

static char body[4096];
static size_t length = 0;
static bool overflow = false;
inline esp_err_t receive(esp_http_client_event_t *event) {
  if (event->event_id == HTTP_EVENT_ON_DATA && event->data_len > 0) {
    if (length + event->data_len >= sizeof(body)) overflow = true;
    if (!overflow) {
      memcpy(body + length, event->data, event->data_len);
      length += event->data_len;
    }
  }
  return ESP_OK;
}

// 先验证临时数据，再替换上一次完整预报。只有成功时返回空指针。
inline const char *download(float lat, float lon, Forecast &out) {
  char url[420];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,relative_humidity_2m,weather_code"
           "&daily=temperature_2m_min,temperature_2m_max,weather_code,precipitation_probability_max"
           "&timezone=auto&forecast_days=3", lat, lon);
  esp_http_client_config_t config = {};
  config.url = url;
  config.timeout_ms = 10000;
#ifdef WEATHER_HAS_CA_BUNDLE
  config.crt_bundle_attach = esp_crt_bundle_attach;
#else
  config.cert_pem = weatherRoot;
#endif
  config.event_handler = receive;
  config.disable_auto_redirect = true;
  length = 0;
  overflow = false;
  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (!client) return "HTTP INIT ERROR";
  esp_err_t result = esp_http_client_perform(client);
  int status = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  Serial.printf("Open-Meteo: HTTP %d, %s, %u bytes\n", status, esp_err_to_name(result), unsigned(length));
  if (result != ESP_OK) return "NETWORK/TLS ERROR";
  if (status != 200) return "HTTP ERROR";
  if (overflow) return "BODY TOO LARGE";
  body[length] = 0;
  cJSON *json = cJSON_ParseWithOpts(body, nullptr, true);
  Forecast next = {};
  bool ok = json && parse(json, next);
  cJSON_Delete(json);
  if (!ok) return "BAD WEATHER DATA";
  out = next;
  return nullptr;
}
}  // namespace weather
