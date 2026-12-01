#include <Arduino.h>
#include <WiFi.h>
#include "./include/wifi.h"

void conectado(WiFiEvent_t event, WiFiEventInfo_t info){
    Serial.println("Conectado no WiFi!");
}

void pegar_ip(WiFiEvent_t event, WiFiEventInfo_t info){
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
}

void desconectado(WiFiEvent_t event, WiFiEventInfo_t info){
    Serial.print("Desconectado! ");
    Serial.println(info.wifi_sta_disconnected.reason);
}

void conectar_wifi(char *ssid, char *password){
    WiFi.mode(WIFI_STA);
    WiFi.onEvent(conectado, ARDUINO_EVENT_WIFI_STA_CONNECTED);
    WiFi.onEvent(pegar_ip, ARDUINO_EVENT_WIFI_STA_GOT_IP);
    WiFi.onEvent(desconectado, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

    WiFi.begin(ssid, password);
}