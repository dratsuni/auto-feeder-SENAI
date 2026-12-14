#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "include/firebase.h"
#include "../wifi/include/wifi.h"
#include "../wifimanager/include/gerenciador_comedouro.h"
#include "../agendamento/include/agendamento.h"
#include "../../http/include/http.h"
#include "../../tasks/include/task_http.h"
#include "../../hx711/include/tigela.h"
#include "../../ultrassonico/include/ultrassonico.h"

#define INTERVALO_ENVIO_MS 10000UL
#define INTERVALO_REINICIO_FIREBASE_MS 5000UL

static const char FIREBASE_URL[] = "https://comedouro-2174a-default-rtdb.firebaseio.com/";

typedef struct {
    int64_t inicio;
    bool liberar;
} comando_manual_t;

static int64_t fim_portal;
static QueueHandle_t fila_liberacao;
static bool firebase_iniciado;

static void receber_liberacao(const char *json, int64_t inicio){
    JsonDocument documento;
    if (deserializeJson(documento, json) || !documento.is<bool>()){
        Serial.println("Comando de liberacao invalido no Firebase.");
        return;
    }

    comando_manual_t comando = {inicio, documento.as<bool>()};
    xQueueOverwrite(fila_liberacao, &comando);
}

void iniciar_firebase(){
    static unsigned long ultima_tentativa = -INTERVALO_REINICIO_FIREBASE_MS;
    if (firebase_iniciado || !wifi_configurado()) return;

    unsigned long agora = millis();
    if (agora - ultima_tentativa < INTERVALO_REINICIO_FIREBASE_MS) return;
    ultima_tentativa = agora;

    if (fila_liberacao == nullptr){
        fila_liberacao = xQueueCreate(1, sizeof(comando_manual_t));
    }

    if (fila_liberacao == nullptr || !iniciar_agendamento() || !http_init(FIREBASE_URL) ||
        !iniciar_task_http(CAMINHO_PORCOES, receber_porcoes, CAMINHO_PESO,
                           CAMINHO_LIBERACAO, receber_liberacao)){
        Serial.println("Falha ao iniciar o Firebase.");
        return;
    }

    firebase_iniciado = true;
}

void descartar_liberacao_anterior(){
    fim_portal = esp_timer_get_time();
}

bool ler_liberacao(bool *liberar){
    comando_manual_t comando;
    if (!fila_liberacao || xQueueReceive(fila_liberacao, &comando, 0) != pdTRUE) return false;
    if (comando.inicio <= fim_portal) return false;

    *liberar = comando.liberar;
    return true;
}

void publicar_medidas(unsigned long agora){
    static unsigned long ultimo_peso = -INTERVALO_ENVIO_MS;
    static unsigned long ultimo_nivel = -INTERVALO_ENVIO_MS;
    static unsigned int conexao = 0;

    if (!firebase_iniciado || WiFi.status() != WL_CONNECTED) return;

    unsigned int atual = numero_conexao_wifi();
    if (atual != conexao){
        conexao = atual;
        ultimo_peso = ultimo_nivel = agora - INTERVALO_ENVIO_MS;
    }

    if (capacidade_tigela() && wifi_configurado() && FATOR_POTE != 0.0f && tigela_tem_leitura(agora) &&
        agora - ultimo_peso >= INTERVALO_ENVIO_MS && enviar_peso_tigela(peso_tigela_filtrado())){
        ultimo_peso = agora;
    }

    int ocupacao_reservatorio = pegar_ocupacao_reservatorio();
    if (ocupacao_reservatorio >= 0 && agora - ultimo_nivel >= INTERVALO_ENVIO_MS &&
        enviar_nivel_reservatorio(ocupacao_reservatorio)){
        ultimo_nivel = agora;
    }
}
