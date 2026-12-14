#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <math.h>
#include "./include/task_http.h"
#include "../http/include/http.h"
#include "../conectividade/wifi/include/wifi.h"
#include "../conectividade/firebase/include/firebase.h"

#define TASK_HTTP_INTERVALO_MS 10000
#define TASK_LIBERACAO_INTERVALO_MS 5000
#define TASK_HTTP_PILHA 8192
#define VARIACAO_PESO_G 2.0f
#define VARIACAO_NIVEL 2

static TaskHandle_t tarefa_http = nullptr;
static QueueHandle_t fila_peso = nullptr;
static QueueHandle_t fila_nivel = nullptr;
static float peso_enviado = -1;
static int nivel_enviado = -1;
static String caminho_http;
static String caminho_tigela;
static String caminho_liberar_racao;
static bool (*processar_json)(const char *json);
static receber_liberacao_t processar_liberacao;

static void consultar_porcoes(unsigned int conexao){
    static String ultima_versao;
    String resposta;
    String etag;
    int status = http_get(caminho_http.c_str(), &resposta, &etag);
    if (status != 200 || resposta.isEmpty() || numero_conexao_wifi() != conexao) return;

    const String &versao = etag.isEmpty() ? resposta : etag;
    if (versao == ultima_versao) return;

    if (processar_json(resposta.c_str())){
        ultima_versao = versao;
    }
}

static void consultar_liberacao(unsigned int conexao){
    String resposta;
    int64_t inicio = esp_timer_get_time();
    int status = http_get(caminho_liberar_racao.c_str(), &resposta);

    if (status == 200 && numero_conexao_wifi() == conexao){
        processar_liberacao(resposta.c_str(), inicio);
    }
}

static void publicar_peso(float peso_g){
    bool mudou_zero = (peso_enviado == 0) != (peso_g == 0);
    if (peso_enviado >= 0 && !mudou_zero && fabsf(peso_g - peso_enviado) < VARIACAO_PESO_G){
        return;
    }

    char json[48];
    snprintf(json, sizeof(json), "%.3f", peso_g);

    int status = http_put(caminho_tigela.c_str(), json);
    if (status >= 200 && status < 300){
        peso_enviado = peso_g;
    }
}

static void publicar_nivel(int porcentagem){
    if (nivel_enviado >= 0 && abs(porcentagem - nivel_enviado) < VARIACAO_NIVEL){
        return;
    }

    char json[4];
    snprintf(json, sizeof(json), "%d", porcentagem);

    int status = http_put(CAMINHO_NIVEL, json);
    if (status >= 200 && status < 300){
        nivel_enviado = porcentagem;
    }
}

static bool publicar_status_conexao(){
    int status = http_put(CAMINHO_STATUS, "true");
    return status >= 200 && status < 300;
}

static void task_http(void *){
    const TickType_t intervalo = pdMS_TO_TICKS(TASK_HTTP_INTERVALO_MS);
    const TickType_t intervalo_liberacao = pdMS_TO_TICKS(TASK_LIBERACAO_INTERVALO_MS);
    const TickType_t espera = pdMS_TO_TICKS(100);

    TickType_t ultima_consulta = 0;
    TickType_t ultima_liberacao = 0;
    TickType_t ultimo_status = 0;
    unsigned int conexao = 0;
    bool consultar_ao_conectar = true;
    bool status_enviado = false;

    while (true){
        bool conectado = WiFi.status() == WL_CONNECTED;
        unsigned int atual = numero_conexao_wifi();
        if (!conectado || atual != conexao){
            if (!consultar_ao_conectar) http_desconectar();
            conexao = atual;
            consultar_ao_conectar = true;
            status_enviado = false;
            peso_enviado = -1;
            nivel_enviado = -1;
        }
        if (!conectado){
            vTaskDelay(espera);
            continue;
        }

        if (!status_enviado && (consultar_ao_conectar ||
            xTaskGetTickCount() - ultimo_status >= intervalo_liberacao)){
            status_enviado = publicar_status_conexao();
            ultimo_status = xTaskGetTickCount();
        }

        if (consultar_ao_conectar ||
            xTaskGetTickCount() - ultima_liberacao >= intervalo_liberacao){
            ultima_liberacao = xTaskGetTickCount();
            consultar_liberacao(conexao);
        }

        TickType_t decorrido = xTaskGetTickCount() - ultima_consulta;

        if (consultar_ao_conectar || decorrido >= intervalo){
            ultima_consulta = xTaskGetTickCount();
            consultar_porcoes(conexao);
            consultar_ao_conectar = false;
        }

        if (numero_conexao_wifi() != conexao) continue;

        float peso_g;
        if (xQueueReceive(fila_peso, &peso_g, 0) == pdTRUE){
            publicar_peso(peso_g);
        }

        int porcentagem;
        if (numero_conexao_wifi() == conexao && xQueueReceive(fila_nivel, &porcentagem, 0) == pdTRUE){
            publicar_nivel(porcentagem);
        }
        vTaskDelay(espera);
    }
}

bool iniciar_task_http(const char *caminho, bool (*receber_json)(const char *json),
                      const char *caminho_peso, const char *caminho_liberacao,
                      receber_liberacao_t receber_liberacao){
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
