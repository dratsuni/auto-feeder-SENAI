#include <Arduino.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "include/agendamento.h"
#include "../wifimanager/include/gerenciador_comedouro.h"

#define LIMITE_PORCAO_G CAPACIDADE_MAX_G

static agenda_t agenda;
static QueueHandle_t fila_porcoes;
static bool recebeu_porcoes;

bool iniciar_agendamento(){
    if (fila_porcoes == nullptr){
        fila_porcoes = xQueueCreate(1, sizeof(agenda));
    }
    return fila_porcoes != nullptr;
}

static bool horario_valido(const char *horario){
    if (strlen(horario) != 5 || horario[2] != ':'){
        return false;
    }

    for (int i = 0; i < 5; i++){
        if (i != 2 && (horario[i] < '0' || horario[i] > '9')){
            return false;
        }
    }

    int horas = (horario[0] - '0') * 10 + horario[1] - '0';
    int minutos = (horario[3] - '0') * 10 + horario[4] - '0';
    return horas < 24 && minutos < 60;
}

static void inserir_porcao(agenda_t *destino, const char *hora, uint16_t gramas){
    int i = destino->quantidade;
    while (i > 0 && strcmp(destino->porcoes[i - 1].hora, hora) > 0){
        destino->porcoes[i] = destino->porcoes[i - 1];
        i--;
    }

    strcpy(destino->porcoes[i].hora, hora);
    destino->porcoes[i].gramas = gramas;
    destino->quantidade++;
}

bool receber_porcoes(const char *json){
    JsonDocument documento;
    if (deserializeJson(documento, json) ||
        (!documento.isNull() && !documento.is<JsonObject>())){
        Serial.println("Agenda invalida no Firebase.");
        return false;
    }

    if (documento.size() > MAX_AGENDAMENTOS){
        Serial.printf("Agenda excede o limite de %d horarios.\n", MAX_AGENDAMENTOS);
        return false;
    }

    agenda_t nova_agenda = {};
    for (JsonPair item : documento.as<JsonObject>()){
        const char *hora = item.key().c_str();
        int gramas = item.value();
        if (!horario_valido(hora) || !item.value().is<int>() ||
            gramas <= 0 || gramas > LIMITE_PORCAO_G){
            Serial.println("Horario ou porcao invalida no Firebase.");
            return false;
        }
        inserir_porcao(&nova_agenda, hora, gramas);
    }

    return xQueueOverwrite(fila_porcoes, &nova_agenda) == pdPASS;
}

void atualizar_agenda(){
    if (fila_porcoes != nullptr && xQueueReceive(fila_porcoes, &agenda, 0) == pdTRUE){
        recebeu_porcoes = true;
    }
}

bool agenda_recebida(){
    return recebeu_porcoes;
}

int buscar_porcao(const char *hora_atual){
    if (!hora_atual) return 0;

    for (int i = 0; i < agenda.quantidade; i++){
        if (strcmp(agenda.porcoes[i].hora, hora_atual) == 0){
            return agenda.porcoes[i].gramas;
        }
    }
    return 0;
}

const horario_porcao_t *buscar_proxima_porcao(const char *hora_atual, bool *amanha){
    if (!hora_atual || !amanha || agenda.quantidade == 0){
        return nullptr;
    }

    for (int i = 0; i < agenda.quantidade; i++){
        if (strcmp(agenda.porcoes[i].hora, hora_atual) > 0){
            *amanha = false;
            return &agenda.porcoes[i];
        }
    }

    *amanha = true;
    return &agenda.porcoes[0];
}

const char *hora_local(time_t horario){
    static char hora[6];
    static time_t ultima_leitura;
    if (horario < 1704067200) return nullptr;
    if (horario == ultima_leitura) return hora;

    struct tm local;
    if (!localtime_r(&horario, &local)) return nullptr;
    snprintf(hora, sizeof(hora), "%02d:%02d", local.tm_hour, local.tm_min);
    ultima_leitura = horario;
    return hora;
}
