#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <math.h>
#include "./include/task_http.h"
#include "../http/include/http.h"

#define TASK_HTTP_INTERVALO_MS 30000
#define TASK_LIBERACAO_INTERVALO_MS 5000
#define TASK_HTTP_PILHA 8192

static TaskHandle_t tarefa_http = nullptr;
static QueueHandle_t fila_peso = nullptr;
static QueueHandle_t fila_nivel = nullptr;
static String caminho_http;
static String caminho_tigela;
static String caminho_liberar_racao;
static void (*processar_json)(const char *json);
static void (*processar_liberacao)(const char *json);

static void consultar_porcoes(){
    String resposta;
    int status = http_get(caminho_http.c_str(), &resposta);

    if (status == 200){
        processar_json(resposta.c_str());
    } else {
        Serial.printf("Falha na leitura HTTP: %d\n", status);
    }
}

static void consultar_liberacao(){
    String resposta;
    int status = http_get(caminho_liberar_racao.c_str(), &resposta);

    if (status == 200){
        processar_liberacao(resposta.c_str());
    } else {
        Serial.printf("Falha na leitura da liberacao: %d\n", status);
    }
}

static void publicar_peso(float peso_g){
    char json[48];
    snprintf(json, sizeof(json), "%.3f", peso_g);

    int status = http_put(caminho_tigela.c_str(), json);
    if (status < 200 || status >= 300){
        Serial.printf("Falha no envio do peso da tigela: %d\n", status);
    }
}

static void publicar_nivel(int porcentagem){
    char json[4];
    snprintf(json, sizeof(json), "%d", porcentagem);

    int status = http_put("/comedouro/reservatorio/percentual.json", json);
    if (status < 200 || status >= 300){
        Serial.printf("Falha no envio do nivel: %d\n", status);
    }
}

static void task_http(void *){
    const TickType_t intervalo = pdMS_TO_TICKS(TASK_HTTP_INTERVALO_MS);
    const TickType_t intervalo_liberacao = pdMS_TO_TICKS(TASK_LIBERACAO_INTERVALO_MS);
    const TickType_t espera = pdMS_TO_TICKS(500);

    TickType_t ultima_consulta = 0;
    TickType_t ultima_liberacao = 0;
    bool consultar_ao_conectar = true;

    while (true){
        if (WiFi.status() != WL_CONNECTED){
            consultar_ao_conectar = true;
            vTaskDelay(espera);
            continue;
        }

        if (consultar_ao_conectar ||
            xTaskGetTickCount() - ultima_liberacao >= intervalo_liberacao){
            consultar_liberacao();
            ultima_liberacao = xTaskGetTickCount();
        }

        TickType_t decorrido = xTaskGetTickCount() - ultima_consulta;

        if (consultar_ao_conectar || decorrido >= intervalo){
            consultar_porcoes();
            ultima_consulta = xTaskGetTickCount();
            consultar_ao_conectar = false;
        }

        float peso_g;
        if (xQueueReceive(fila_peso, &peso_g, espera) == pdTRUE){
            publicar_peso(peso_g);
        }

        int porcentagem;
        if (xQueueReceive(fila_nivel, &porcentagem, 0) == pdTRUE){
            publicar_nivel(porcentagem);
        }
    }
}

bool iniciar_task_http(const char *caminho, void (*receber_json)(const char *json),
                      const char *caminho_peso, const char *caminho_liberacao,
                      void (*receber_liberacao)(const char *json)){
    if (tarefa_http != nullptr || receber_json == nullptr ||
        caminho == nullptr || caminho[0] != '/' ||
        caminho_peso == nullptr || caminho_peso[0] != '/' ||
        caminho_liberacao == nullptr || caminho_liberacao[0] != '/' ||
        receber_liberacao == nullptr){
        return false;
    }

    caminho_http = caminho;
    caminho_tigela = caminho_peso;
    caminho_liberar_racao = caminho_liberacao;
    processar_json = receber_json;
    processar_liberacao = receber_liberacao;
    fila_peso = xQueueCreate(1, sizeof(float));
    if (fila_peso == nullptr){
        return false;
    }

    fila_nivel = xQueueCreate(1, sizeof(int));
    if (fila_nivel == nullptr){
        vQueueDelete(fila_peso);
        fila_peso = nullptr;
        return false;
    }

    if (xTaskCreate(task_http, "HTTP", TASK_HTTP_PILHA, nullptr, 1, &tarefa_http) != pdPASS){
        vQueueDelete(fila_peso);
        vQueueDelete(fila_nivel);
        fila_peso = nullptr;
        fila_nivel = nullptr;
        return false;
    }

    return true;
}

bool enviar_peso_tigela(float peso_g){
    if (fila_peso == nullptr || !isfinite(peso_g) || peso_g < 0){
        return false;
    }

    return xQueueOverwrite(fila_peso, &peso_g) == pdPASS;
}

bool enviar_nivel_reservatorio(int porcentagem){
    if (fila_nivel == nullptr || porcentagem < 0 || porcentagem > 100){
        return false;
    }

    return xQueueOverwrite(fila_nivel, &porcentagem) == pdPASS;
}
