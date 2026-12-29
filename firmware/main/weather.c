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
static char response[4096];
static int response_len;
static bool net_started, started;

static bool save_config(void) {
    nvs_handle_t h;
    esp_err_t err = nvs_open("keypet", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot open settings storage: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_str(h, "w_city", city);
    if (err == ESP_OK) err = nvs_set_str(h, "w_ssid", ssid);
    if (err == ESP_OK) err = nvs_set_str(h, "w_pass", password);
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
    char old_city[sizeof city], old_ssid[sizeof ssid], old_password[sizeof password];
    memcpy(old_city,city,sizeof city); memcpy(old_ssid,ssid,sizeof ssid); memcpy(old_password,password,sizeof password);
    snprintf(city,sizeof city,"%s",c); snprintf(ssid,sizeof ssid,"%s",s); snprintf(password,sizeof password,"%s",p);
    if (!save_config()) {
        memcpy(city,old_city,sizeof city); memcpy(ssid,old_ssid,sizeof ssid); memcpy(password,old_password,sizeof password);
        return false;
    }
    taskENTER_CRITICAL(&weather_mux);
    current.valid = false;
    snprintf(current.city, sizeof current.city, "%s", city);
    taskEXIT_CRITICAL(&weather_mux);
    configured=true;
    if (net_started) {
        esp_wifi_disconnect();
        wifi_config_t cfg={0};
        snprintf((char *)cfg.sta.ssid,sizeof cfg.sta.ssid,"%s",ssid);
        snprintf((char *)cfg.sta.password,sizeof cfg.sta.password,"%s",password);
        cfg.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA,&cfg);
        if (err == ESP_OK) esp_wifi_connect();
        else ESP_LOGE(TAG,"cannot apply updated Wi-Fi settings: %s",esp_err_to_name(err));
    } else {
        /* The first configuration often arrives from the companion after boot.
           Start the station now; otherwise settings would be saved but Wi-Fi
           would remain off until the next reboot. */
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
static void url_city(char *out,size_t cap) {
    size_t n=0;
    for (const unsigned char *p=(const unsigned char *)city; *p && n+4<cap; p++) {
        if (isalnum(*p)) out[n++]=*p;
        else if (*p==' ') out[n++]='+';
        else { static const char hex[]="0123456789ABCDEF"; out[n++]='%'; out[n++]=hex[*p>>4]; out[n++]=hex[*p&15]; }
    }
    out[n]=0;
}
static bool fetch_weather(void) {
    char encoded[160],url[512]; cJSON *geo=NULL,*forecast=NULL;
    url_city(encoded,sizeof encoded);
    snprintf(url,sizeof url,"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json",encoded);
    if (!get_json(url,&geo)) return false;
    cJSON *results=cJSON_GetObjectItemCaseSensitive(geo,"results");
    cJSON *place=cJSON_IsArray(results)?cJSON_GetArrayItem(results,0):NULL;
    cJSON *lat=place?cJSON_GetObjectItemCaseSensitive(place,"latitude"):NULL;
    cJSON *lon=place?cJSON_GetObjectItemCaseSensitive(place,"longitude"):NULL;
    if (!cJSON_IsNumber(lat)||!cJSON_IsNumber(lon)) { cJSON_Delete(geo); ESP_LOGW(TAG,"city not found: %s",city); return false; }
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
        current.valid=true; current.temperature_c=(float)temp->valuedouble; current.humidity_pct=hum->valueint; current.weather_code=code->valueint; snprintf(current.city,sizeof current.city,"%s",city);
        taskEXIT_CRITICAL(&weather_mux);
    }
    cJSON_Delete(forecast);
    return ok;
}
static void weather_task(void *arg) {
    (void)arg;
    for (;;) {
        if (configured && connected) {
            if (fetch_weather()) ESP_LOGI(TAG,"weather updated for %s: %.1f C, humidity %d%%",current.city,current.temperature_c,current.humidity_pct);
            else ESP_LOGW(TAG,"weather update failed; keeping last successful reading");
            /* Wake promptly after a lost/re-established connection instead of
               sleeping through the entire 30-minute refresh interval. */
            for (int i=0; i<1800 && connected; i++)
                vTaskDelay(pdMS_TO_TICKS(1000));
        } else vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
void weather_start(void) {
    if (started) return;
    nvs_handle_t h;
    if (nvs_open("keypet",NVS_READONLY,&h)==ESP_OK) {
        size_t n=sizeof city; nvs_get_str(h,"w_city",city,&n);
        n=sizeof ssid; nvs_get_str(h,"w_ssid",ssid,&n);
        n=sizeof password; nvs_get_str(h,"w_pass",password,&n);
        nvs_close(h);
    }
    configured=city[0]&&ssid[0];
    if (!configured) return;
    taskENTER_CRITICAL(&weather_mux);
    snprintf(current.city, sizeof current.city, "%s", city);
    taskEXIT_CRITICAL(&weather_mux);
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
