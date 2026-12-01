#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <time.h>

#include "src/components/conectividade/wifi/include/wifi.h"
#include "src/components/http/include/http.h"
#include "src/components/hx711/include/hx711.h"
#include "src/components/oled/include/oled.h"
#include "src/components/pinos/include/pino.h"
#include "src/components/servo/include/servo.h"
#include "src/components/tasks/include/task_http.h"

// Configuração da bancada
static char wifi_ssid[BUFFER_SSID_SIZE] = "";
static char wifi_senha[BUFFER_PASSWORD_SIZE] = "";
static const char FIREBASE_URL[] = "";

// ZERO = leitura bruta sem ração. FATOR = (bruto com carga - ZERO) / gramas.
static const long ZERO_RESERVATORIO = 0;
static const float FATOR_RESERVATORIO = 0.0f;
static const long ZERO_POTE = 0;
static const float FATOR_POTE = 0.0f;
static const float LIMITE_POTE_G = 0.0f;
static const int ANGULO_FECHADO = -1;
static const int ANGULO_ABERTO = -1;

static const int CAPACIDADE_RESERVATORIO_G = 3000;
static const unsigned long LIMITE_DOSAGEM_MS = 15000;
static const unsigned long INTERVALO_TELA_MS = 3000;
static const unsigned long INTERVALO_ENVIO_MS = 30000;
static const int MINUTOS_DIA = 24 * 60;

static Balanca reservatorio;
static Balanca pote;
static bool servo_pronto;
static bool dosando;
static float peso_inicial_pote;
static float peso_inicial_reservatorio;
static int porcao_atual_g;
static unsigned long inicio_dosagem;

static uint16_t porcoes[MINUTOS_DIA];
static QueueHandle_t fila_porcoes;
static bool recebeu_porcoes;
static Preferences memoria;
static bool memoria_pronta;
static uint32_t ultimo_horario;

static int minuto_do_horario(const char *horario){
    if (strlen(horario) != 5 || horario[2] != ':'){
        return -1;
    }

    for (int i = 0; i < 5; i++){
        if (i != 2 && (horario[i] < '0' || horario[i] > '9')){
            return -1;
        }
    }

    int horas = (horario[0] - '0') * 10 + horario[1] - '0';
    int minutos = (horario[3] - '0') * 10 + horario[4] - '0';
    return horas < 24 && minutos < 60 ? horas * 60 + minutos : -1;
}

static void receber_porcoes(const char *json){
    JsonDocument documento;
    if (deserializeJson(documento, json) ||
        (!documento.isNull() && !documento.is<JsonObject>())){
        Serial.println("Agenda invalida no Firebase.");
        return;
    }

    static uint16_t nova_agenda[MINUTOS_DIA];
    for (int i = 0; i < MINUTOS_DIA; i++){
        nova_agenda[i] = 0;
    }

    for (int minuto = 0; minuto < MINUTOS_DIA; minuto++){
        char horario[6];

        snprintf(horario, sizeof(horario), "%02d:%02d",
                 minuto / 60, minuto % 60);

        int gramas = documento[horario];

        if (documento[horario].is<int>() &&
            gramas > 0 && gramas <= CAPACIDADE_RESERVATORIO_G){
            nova_agenda[minuto] = gramas;
        }
    }

    xQueueOverwrite(fila_porcoes, nova_agenda);
}

static bool dosagem_configurada(){
    return servo_pronto && ANGULO_ABERTO >= 0 && ANGULO_ABERTO <= 180 &&
           ANGULO_ABERTO != ANGULO_FECHADO && LIMITE_POTE_G > 0 &&
           FATOR_RESERVATORIO != 0.0f && FATOR_POTE != 0.0f && memoria_pronta;
}

static bool balancas_com_leitura(unsigned long agora){
    return balanca_tem_leitura(&pote, agora) && balanca_tem_leitura(&reservatorio, agora);
}

static void fechar_dosagem(const char *motivo){
    if (servo_posicionar(ANGULO_FECHADO)){
        dosando = false;
        Serial.println(motivo);
    }
}

static void acompanhar_dosagem(unsigned long agora){
    if (!balancas_com_leitura(agora)){
        fechar_dosagem("Dosagem interrompida: falha na balanca.");
    } else if (pote.gramas - peso_inicial_pote >= porcao_atual_g ||
               peso_inicial_reservatorio - reservatorio.gramas >= porcao_atual_g){
        fechar_dosagem("Portilhola fechada: porcao atingida.");
    } else if (pote.gramas >= LIMITE_POTE_G || agora - inicio_dosagem >= LIMITE_DOSAGEM_MS){
        fechar_dosagem("Dosagem interrompida: limite de peso ou tempo.");
    }
}

static void verificar_horario(time_t horario, int minuto, unsigned long agora){
    if (minuto < 0 || !dosagem_configurada() || !balancas_com_leitura(agora)){
        return;
    }

    int gramas = porcoes[minuto];
    uint32_t horario_atual = horario / 60;
    if (gramas == 0 || horario_atual <= ultimo_horario){
        return;
    }

    ultimo_horario = horario_atual;
    if (memoria.putUInt("ultimo_horario", ultimo_horario) != sizeof(ultimo_horario)){
        Serial.println("Porcao cancelada: erro ao salvar horario.");
        return;
    }

    if (pote.gramas + gramas > LIMITE_POTE_G){
        Serial.println("Porcao pulada: sem espaco no pote.");
    } else if (reservatorio.gramas < gramas){
        Serial.println("Porcao pulada: reservatorio sem racao suficiente.");
    } else if (servo_posicionar(ANGULO_ABERTO)){
        peso_inicial_pote = pote.gramas;
        peso_inicial_reservatorio = reservatorio.gramas;
        porcao_atual_g = gramas;
        inicio_dosagem = millis();
        dosando = true;
    }
}

static void mostrar_proxima_porcao(int minuto){
    escrever_texto_centralizado("PROXIMA PORCAO", 5, 1);

    if (minuto < 0 || !recebeu_porcoes){
        escrever_texto_centralizado("--:--", 24, 2);
        escrever_texto("-- g", 8, 46, 2);
        return;
    }

    char texto[16];
    for (int i = 1; i <= MINUTOS_DIA; i++){
        int proxima = (minuto + i) % MINUTOS_DIA;
        if (porcoes[proxima] > 0){
            const char *dia = minuto + i < MINUTOS_DIA ? "Hoje" : "Amanha";
            snprintf(texto, sizeof(texto), "%02d:%02d", proxima / 60, proxima % 60);
            escrever_texto_centralizado(texto, 24, 2);

            snprintf(texto, sizeof(texto), "%u g", (unsigned)porcoes[proxima]);
            escrever_texto(texto, 8, 46, 2);
            escrever_texto(dia, 88, 51, 1);
            return;
        }
    }

    escrever_texto_centralizado("Sem", 24, 2);
    escrever_texto_centralizado("programacao", 47, 2);
}

static void mostrar_reservatorio(unsigned long agora){
    escrever_texto_centralizado("RACAO DISPONIVEL", 5, 1);

    if (!balanca_tem_leitura(&reservatorio, agora)){
        escrever_texto_centralizado("Peso indisponivel", 30, 1);
        return;
    }

    char texto[24];
    int preenchimento = 0;
    if (FATOR_RESERVATORIO == 0.0f){
        snprintf(texto, sizeof(texto), "--/%d kg", CAPACIDADE_RESERVATORIO_G / 1000);
        escrever_texto_centralizado(texto, 23, 2);
        escrever_texto_centralizado("-- g", 42, 1);
    } else {
        snprintf(texto, sizeof(texto), "%.2f/%d kg",
                 reservatorio.gramas / 1000.0f, CAPACIDADE_RESERVATORIO_G / 1000);
        escrever_texto_centralizado(texto, 23, 2);

        snprintf(texto, sizeof(texto), "%.0f g", reservatorio.gramas);
        escrever_texto_centralizado(texto, 42, 1);
        float peso_barra = min(reservatorio.gramas, (float)CAPACIDADE_RESERVATORIO_G);
        preenchimento = peso_barra * 110 / CAPACIDADE_RESERVATORIO_G;
    }

    desenhar_retangulo(8, 53, 112, 8, false);
    if (preenchimento > 0){
        desenhar_retangulo(9, 54, preenchimento, 6, true);
    }
}

static void atualizar_oled(int minuto, unsigned long agora){
    static unsigned long ultima_tela = -INTERVALO_TELA_MS;
    static bool tela_reservatorio = true;
    if (agora - ultima_tela < INTERVALO_TELA_MS){
        return;
    }

    clear();
    desenhar_retangulo(0, 0, 128, 64, false);
    desenhar_linha(1, 17, 126, 17);

    if (tela_reservatorio){
        mostrar_reservatorio(agora);
    } else {
        mostrar_proxima_porcao(minuto);
    }

    atualizar_display();
    tela_reservatorio = !tela_reservatorio;
    ultima_tela = agora;
}

static void mostrar_logs(int minuto, unsigned long agora){
    static unsigned long ultimo_log = 0;
    static bool aguardando_relogio = false;
    static bool aguardando_firebase = false;

    if (!recebeu_porcoes && !aguardando_firebase){
        Serial.println("Aguardando Firebase.");
    }
    aguardando_firebase = !recebeu_porcoes;

    if (minuto < 0 && !aguardando_relogio){
        Serial.println("Aguardando relogio.");
    }
    aguardando_relogio = minuto < 0;

    if (agora - ultimo_log < 3000){
        return;
    }
    ultimo_log = agora;

    if (balanca_tem_leitura(&reservatorio, agora)){
        Serial.printf("Reservatorio (bruto): %ld\n", reservatorio.bruto);
    } else {
        Serial.println("Reservatorio: sem leitura do HX711.");
    }

    if (balanca_tem_leitura(&pote, agora)){
        Serial.printf("Pote (bruto): %ld\n", pote.bruto);
    } else {
        Serial.println("Pote: sem leitura do HX711.");
    }
}

static int minuto_local(time_t horario){
    struct tm hora_local;
    if (horario < 1704067200 || localtime_r(&horario, &hora_local) == nullptr){
        return -1;
    }
    return hora_local.tm_hour * 60 + hora_local.tm_min;
}

static void publicar_estoque(unsigned long agora){
    static unsigned long ultimo_envio = -INTERVALO_ENVIO_MS;
    if (FATOR_RESERVATORIO != 0.0f && balanca_tem_leitura(&reservatorio, agora) &&
        agora - ultimo_envio >= INTERVALO_ENVIO_MS){
        enviar_peso_reservatorio(reservatorio.gramas / 1000.0f);
        ultimo_envio = agora;
    }
}

static void iniciar_firebase(){
    if (wifi_ssid[0] == '\0'){
        Serial.println("Configure o WiFi no inicio do sketch.");
        return;
    }

    conectar_wifi(wifi_ssid, wifi_senha);
    configTzTime("BRT3", "pool.ntp.org", "time.google.com");

    fila_porcoes = xQueueCreate(1, sizeof(porcoes));
    const char *caminho_porcoes = "/comedouro/porcoes_diarias_g.json";
    const char *caminho_peso = "/comedouro/racao_reservatorio_kg.json";

    if (fila_porcoes == nullptr || !http_init(FIREBASE_URL) ||
        !iniciar_task_http(caminho_porcoes, receber_porcoes, caminho_peso)){
        Serial.println("Falha ao iniciar o Firebase.");
    }
}

void setup(){
    Serial.begin(115200);
    init_pinos();

    if (ANGULO_FECHADO >= 0 && ANGULO_FECHADO <= 180){
        servo_pronto = servo_init(PINO_SERVO) && servo_posicionar(ANGULO_FECHADO);
    }

    init_oled();
    iniciar_balanca(&reservatorio, RESERVATORIO_DT, RESERVATORIO_SCK, ZERO_RESERVATORIO, FATOR_RESERVATORIO);
    iniciar_balanca(&pote, POTE_DT, POTE_SCK, ZERO_POTE, FATOR_POTE);

    memoria_pronta = memoria.begin("comedouro", false);
    if (memoria_pronta){
        ultimo_horario = memoria.getUInt("ultimo_horario", 0);
    }

    if (!dosagem_configurada()){
        Serial.println("Configure as balancas, o limite do pote e os angulos do servo.");
    }
    iniciar_firebase();
}

void loop(){
    atualizar_balanca(&pote);
    atualizar_balanca(&reservatorio);
    unsigned long agora = millis();

    if (dosando){
        acompanhar_dosagem(agora);
        delay(5);
        return;
    }

    if (fila_porcoes != nullptr && xQueueReceive(fila_porcoes, porcoes, 0) == pdTRUE){
        recebeu_porcoes = true;
    }

    time_t horario = time(nullptr);
    int minuto = minuto_local(horario);

    verificar_horario(horario, minuto, agora);
    if (!dosando){
        atualizar_oled(minuto, agora);
        mostrar_logs(minuto, agora);
        publicar_estoque(agora);
    }

    delay(5);
}
