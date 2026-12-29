/* Direct Wi-Fi and Open-Meteo weather for Pip. Configuration lives in NVS; no phone relay. */
#include "weather.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static const char *TAG = "weather";
static char city[48], ssid[33], password[65];
static volatile bool configured, connected;
static pip_weather_t current;
static portMUX_TYPE weather_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t config_generation;
static char response[4096];
static int response_len;
static bool net_started, started;

static bool save_config(const char *new_city, const char *new_ssid, const char *new_password) {
    nvs_handle_t h;
    esp_err_t err = nvs_open("keypet", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot open settings storage: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_str(h, "w_city", new_city);
    if (err == ESP_OK) err = nvs_set_str(h, "w_ssid", new_ssid);
    if (err == ESP_OK) err = nvs_set_str(h, "w_pass", new_password);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGE(TAG, "cannot save Wi-Fi/weather settings: %s", esp_err_to_name(err));
    return err == ESP_OK;
}
bool weather_configure(const char *c, const char *s, const char *p) {
    if (!c || !s || !p || !*c || !*s || strlen(c) >= sizeof city || strlen(s) >= sizeof ssid || strlen(p) >= sizeof password) return false;
    for (const unsigned char *q=(const unsigned char *)c; *q; q++)
        if (!(isalnum(*q) || *q==' ' || *q=='-' || *q=='\'' || *q=='.')) return false;
    for (const unsigned char *q=(const unsigned char *)s; *q; q++)
        if (*q < 0x20 || *q > 0x7e || *q == '|') return false;
    for (const unsigned char *q=(const unsigned char *)p; *q; q++)
        if (*q < 0x20 || *q > 0x7e || *q == '|') return false;
    char next_city[sizeof city] = {0}, next_ssid[sizeof ssid] = {0}, next_password[sizeof password] = {0};
    snprintf(next_city, sizeof next_city, "%s", c);
    snprintf(next_ssid, sizeof next_ssid, "%s", s);
    snprintf(next_password, sizeof next_password, "%s", p);
    char old_ssid[sizeof ssid] = {0}, old_password[sizeof password] = {0}, old_city[sizeof city] = {0};
    taskENTER_CRITICAL(&weather_mux);
    memcpy(old_city, city, sizeof old_city);
    memcpy(old_ssid, ssid, sizeof old_ssid);
    memcpy(old_password, password, sizeof old_password);
    taskEXIT_CRITICAL(&weather_mux);

    /* Persist first. If the running Wi-Fi driver rejects the candidate, roll
       storage back and leave the task's published configuration untouched. */
    if (!save_config(next_city, next_ssid, next_password)) return false;
    if (net_started) {
        wifi_config_t cfg = {0};
        memcpy(cfg.sta.ssid, next_ssid, strlen(next_ssid));
        memcpy(cfg.sta.password, next_password, strlen(next_password));
        cfg.sta.threshold.authmode = next_password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "cannot apply updated Wi-Fi settings: %s", esp_err_to_name(err));
            if (!save_config(old_city, old_ssid, old_password))
                ESP_LOGE(TAG, "could not roll back rejected weather settings in NVS");
            return false;
        }
        connected = false;
        /* The disconnect event owns the normal reconnect path. Calling connect
           immediately as well can race that event and produce WIFI_STATE errors. */
        err = esp_wifi_disconnect();
        if (err != ESP_OK) {
            err = esp_wifi_connect(); /* not connected yet: there may be no disconnect event */
            if (err != ESP_OK && err != ESP_ERR_WIFI_CONN && err != ESP_ERR_WIFI_STATE)
                ESP_LOGW(TAG, "Wi-Fi reconnect request failed: %s", esp_err_to_name(err));
        }
    }
    taskENTER_CRITICAL(&weather_mux);
    memcpy(city, next_city, sizeof city);
    memcpy(ssid, next_ssid, sizeof ssid);
    memcpy(password, next_password, sizeof password);
    current.valid = false;
    config_generation++;
    memcpy(current.city, next_city, sizeof current.city);
    taskEXIT_CRITICAL(&weather_mux);
    configured = true;
    if (!net_started) {
        /* First configuration arrives after boot: start the station now. */
        weather_start();
    }
    return true;
}
void weather_get(pip_weather_t *out) {
    if (!out) return;
    taskENTER_CRITICAL(&weather_mux);
    *out = current;
    taskEXIT_CRITICAL(&weather_mux);
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base==WIFI_EVENT && id==WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) { connected=false; ESP_LOGW(TAG,"Wi-Fi disconnected; reconnecting"); esp_wifi_connect(); }
    else if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) { connected=true; ESP_LOGI(TAG,"Wi-Fi connected"); }
}
static esp_err_t http_event(esp_http_client_event_t *e) {
    if (e->event_id==HTTP_EVENT_ON_DATA && e->data && e->data_len>0) {
        int n=e->data_len;
        if (response_len+n >= (int)sizeof response) return ESP_FAIL;
        memcpy(response+response_len,e->data,n); response_len+=n; response[response_len]=0;
    }
    return ESP_OK;
}
static bool get_json(const char *url, cJSON **root) {
    response_len=0; response[0]=0;
    esp_http_client_config_t cfg={.url=url,.event_handler=http_event,.timeout_ms=12000,.buffer_size=1024,.buffer_size_tx=512,.crt_bundle_attach=esp_crt_bundle_attach};
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    if (!h) return false;
    esp_err_t err=esp_http_client_perform(h);
    int status=esp_http_client_get_status_code(h);
    esp_http_client_cleanup(h);
    if (err!=ESP_OK || status!=200) { ESP_LOGW(TAG,"weather HTTP error %d / %d",err,status); return false; }
    *root=cJSON_Parse(response);
    return *root!=NULL;
}
static void url_city(const char *name, char *out,size_t cap) {
    size_t n=0;
    for (const unsigned char *p=(const unsigned char *)name; *p && n+4<cap; p++) {
        if (isalnum(*p)) out[n++]=*p;
        else if (*p==' ') out[n++]='+';
        else { static const char hex[]="0123456789ABCDEF"; out[n++]='%'; out[n++]=hex[*p>>4]; out[n++]=hex[*p&15]; }
    }
    out[n]=0;
}
static bool fetch_weather(void) {
    char name[sizeof city], encoded[160],url[512]; cJSON *geo=NULL,*forecast=NULL;
    uint32_t generation;
    taskENTER_CRITICAL(&weather_mux);
    memcpy(name, city, sizeof name);
    generation = config_generation;
    taskEXIT_CRITICAL(&weather_mux);
    if (!name[0]) return false;
    url_city(name, encoded,sizeof encoded);
    snprintf(url,sizeof url,"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json",encoded);
    if (!get_json(url,&geo)) return false;
    cJSON *results=cJSON_GetObjectItemCaseSensitive(geo,"results");
    cJSON *place=cJSON_IsArray(results)?cJSON_GetArrayItem(results,0):NULL;
    cJSON *lat=place?cJSON_GetObjectItemCaseSensitive(place,"latitude"):NULL;
    cJSON *lon=place?cJSON_GetObjectItemCaseSensitive(place,"longitude"):NULL;
    if (!cJSON_IsNumber(lat)||!cJSON_IsNumber(lon)) { cJSON_Delete(geo); ESP_LOGW(TAG,"city not found: %s",name); return false; }
    snprintf(url,sizeof url,"https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,relative_humidity_2m,weather_code&timezone=auto",lat->valuedouble,lon->valuedouble);
    cJSON_Delete(geo);
    if (!get_json(url,&forecast)) return false;
    cJSON *now=cJSON_GetObjectItemCaseSensitive(forecast,"current");
    cJSON *temp=now?cJSON_GetObjectItemCaseSensitive(now,"temperature_2m"):NULL;
    cJSON *hum=now?cJSON_GetObjectItemCaseSensitive(now,"relative_humidity_2m"):NULL;
    cJSON *code=now?cJSON_GetObjectItemCaseSensitive(now,"weather_code"):NULL;
    bool ok=cJSON_IsNumber(temp)&&cJSON_IsNumber(hum)&&cJSON_IsNumber(code);
    if (ok) {
        taskENTER_CRITICAL(&weather_mux);
        if (generation == config_generation) {
            current.valid=true; current.temperature_c=(float)temp->valuedouble; current.humidity_pct=hum->valueint; current.weather_code=code->valueint; memcpy(current.city, name, sizeof current.city);
        } else ok = false; /* a newer city/Wi-Fi setup superseded this in-flight response */
        taskEXIT_CRITICAL(&weather_mux);
    }
    cJSON_Delete(forecast);
    return ok;
}
static void weather_task(void *arg) {
    (void)arg;
    for (;;) {
        if (configured && connected) {
            bool updated = fetch_weather();
            if (updated) {
                pip_weather_t snapshot;
                weather_get(&snapshot);
                ESP_LOGI(TAG,"weather updated for %s: %.1f C, humidity %d%%",snapshot.city,snapshot.temperature_c,snapshot.humidity_pct);
            } else {
                ESP_LOGW(TAG,"weather update failed; retrying in one minute");
            }
            /* Retry transient API/city failures quickly; successful forecasts
               keep the normal 30-minute cadence. A disconnect always interrupts
               either wait so the next connection can trigger a fresh request. */
            int wait_seconds = updated ? 1800 : 60;
            for (int i = 0; i < wait_seconds && connected; i++)
                vTaskDelay(pdMS_TO_TICKS(1000));
        } else vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
void weather_start(void) {
    if (started) return;
    char loaded_city[sizeof city] = {0}, loaded_ssid[sizeof ssid] = {0}, loaded_password[sizeof password] = {0};
    nvs_handle_t h;
    if (nvs_open("keypet",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof loaded_city; nvs_get_str(h,"w_city",loaded_city,&n);
        n=sizeof loaded_ssid; nvs_get_str(h,"w_ssid",loaded_ssid,&n);
        n=sizeof loaded_password; nvs_get_str(h,"w_pass",loaded_password,&n);
        nvs_close(h);
    }
    taskENTER_CRITICAL(&weather_mux);
    memcpy(city, loaded_city, sizeof city);
    memcpy(ssid, loaded_ssid, sizeof ssid);
    memcpy(password, loaded_password, sizeof password);
    memcpy(current.city, loaded_city, sizeof current.city);
    taskEXIT_CRITICAL(&weather_mux);
    configured=loaded_city[0]&&loaded_ssid[0];
    if (!configured) return;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL));
    wifi_config_t cfg={0};
    snprintf((char *)cfg.sta.ssid,sizeof cfg.sta.ssid,"%s",ssid);
    snprintf((char *)cfg.sta.password,sizeof cfg.sta.password,"%s",password);
    cfg.sta.threshold.authmode=password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    net_started=true; started=true;
    xTaskCreate(weather_task,"weather",6144,NULL,3,NULL);
}
