#pragma once
#include <stdbool.h>
typedef struct {
    bool valid;
    float temperature_c;
    int humidity_pct;
    int weather_code;
    char city[48];
} pip_weather_t;
void weather_start(void);
bool weather_configure(const char *city, const char *ssid, const char *password);
void weather_get(pip_weather_t *out);
