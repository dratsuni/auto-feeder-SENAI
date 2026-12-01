#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <math.h>
#include "./include/task_http.h"
#include "../http/include/http.h"

#define TASK_HTTP_INTERVALO_MS 30000
#define TASK_HTTP_PILHA 8192

static TaskHandle_t tarefa_http = nullptr;
static QueueHandle_t fila_peso = nullptr;
static String caminho_http;
static String caminho_reservatorio;
static void (*processar_json)(const char *json);

static void consultar_porcoes(){
    String resposta;
    int status = http_get(caminho_http.c_str(), &resposta);

    if (status == 200){
        processar_json(resposta.c_str());
    } else {
        Serial.printf("Falha na leitura HTTP: %d\n", status);
    }
}

static void publicar_peso(float peso_kg){
    char json[48];
    snprintf(json, sizeof(json), "%.3f", peso_kg);

    int status = http_put(caminho_reservatorio.c_str(), json);
    if (status < 200 || status >= 300){
        Serial.printf("Falha no envio HTTP: %d\n", status);
    }
}

static void task_http(void *){
    const TickType_t intervalo = pdMS_TO_TICKS(TASK_HTTP_INTERVALO_MS);
    const TickType_t espera = pdMS_TO_TICKS(500);

    TickType_t ultima_consulta = 0;
    bool consultar_ao_conectar = true;

    while (true){
        if (WiFi.status() != WL_CONNECTED){
            consultar_ao_conectar = true;
            vTaskDelay(espera);
            continue;
        }

        TickType_t decorrido = xTaskGetTickCount() - ultima_consulta;

        if (consultar_ao_conectar || decorrido >= intervalo){
            consultar_porcoes();
            ultima_consulta = xTaskGetTickCount();
            consultar_ao_conectar = false;
        }

        float peso_kg;
        if (xQueueReceive(fila_peso, &peso_kg, espera) == pdTRUE){
            publicar_peso(peso_kg);
        }
    }
}

bool iniciar_task_http(const char *caminho, void (*receber_json)(const char *json),
                      const char *caminho_peso){
    if (tarefa_http != nullptr || receber_json == nullptr ||
        caminho == nullptr || caminho[0] != '/' ||
        caminho_peso == nullptr || caminho_peso[0] != '/'){
        return false;
    }

    caminho_http = caminho;
    caminho_reservatorio = caminho_peso;
    processar_json = receber_json;
    fila_peso = xQueueCreate(1, sizeof(float));
    if (fila_peso == nullptr){
        return false;
    }

    if (xTaskCreate(task_http, "HTTP", TASK_HTTP_PILHA, nullptr, 1, &tarefa_http) != pdPASS){
        vQueueDelete(fila_peso);
        fila_peso = nullptr;
        return false;
    }

    return true;
}

bool enviar_peso_reservatorio(float peso_kg){
    if (fila_peso == nullptr || !isfinite(peso_kg) || peso_kg < 0){
        return false;
    }

    return xQueueOverwrite(fila_peso, &peso_kg) == pdPASS;
}
