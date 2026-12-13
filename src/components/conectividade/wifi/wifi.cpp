#include <Arduino.h>
#include <WiFi.h>
#include "./include/wifi.h"

static portMUX_TYPE trava = portMUX_INITIALIZER_UNLOCKED;
static unsigned int conexao;

unsigned int numero_conexao_wifi(){
    portENTER_CRITICAL(&trava);
    unsigned int atual = conexao;
    portEXIT_CRITICAL(&trava);
    return atual;
}

void conectado(WiFiEvent_t event, WiFiEventInfo_t info){
    Serial.println("[WiFi] Conectado ao roteador.");
}

void pegar_ip(WiFiEvent_t event, WiFiEventInfo_t info){
    portENTER_CRITICAL(&trava);
    conexao++;
    portEXIT_CRITICAL(&trava);
    Serial.print("[WiFi] IP: ");
    Serial.println(WiFi.localIP());
    Serial.printf("[WiFi] Sinal: %d dBm\n", (int)WiFi.RSSI());
}

void desconectado(WiFiEvent_t event, WiFiEventInfo_t info){
    Serial.print("[WiFi] Desconectado. Motivo: ");
    Serial.println(info.wifi_sta_disconnected.reason);
}

void registrar_eventos_wifi(){
    static bool registrado = false;
    if (registrado) return;

    WiFi.onEvent(conectado, ARDUINO_EVENT_WIFI_STA_CONNECTED);
    WiFi.onEvent(pegar_ip, ARDUINO_EVENT_WIFI_STA_GOT_IP);
    WiFi.onEvent(desconectado, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    registrado = true;
}

void conectar_wifi(char *ssid, char *password){
    registrar_eventos_wifi();
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);
}
