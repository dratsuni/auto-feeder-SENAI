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
#include "src/components/ultrassonico/include/ultrassonico.h"

// Configuração da bancada
static char wifi_ssid[BUFFER_SSID_SIZE] = "brisa-2786215";
static char wifi_senha[BUFFER_PASSWORD_SIZE] = "nm6n5tz7";
static const char FIREBASE_URL[] = "https://comedouro-2174a-default-rtdb.firebaseio.com/";

// ZERO = leitura bruta sem ração. FATOR = (bruto com carga - ZERO) / gramas.
static const long ZERO_POTE = -239427;
static const float FATOR_POTE = -388.0f;
static const float LIMITE_POTE_KG = 1.0f;
static const int SERVO_PARADO_US = 1500;
static const int SERVO_GIRO_US = 2000;
static const int ALTURA_RESERVATORIO_CM = 50;

static const float LIMITE_POTE_G = LIMITE_POTE_KG * 1000.0f;
static const int LIMITE_PORCAO_G = 3000;
static const unsigned long LIMITE_DOSAGEM_MS = 15000;
static const unsigned long INTERVALO_TELA_MS = 3000;
static const unsigned long INTERVALO_ENVIO_MS = 30000;
static const unsigned long INTERVALO_NIVEL_MS = 1000;
static const int MINUTOS_DIA = 24 * 60;

static Balanca pote;
static bool servo_pronto;
static bool dosando;
static bool dosagem_manual;
static bool liberar_racao;
static bool liberacao_atendida;
static float peso_inicial_pote;
static int porcao_atual_g;
static unsigned long inicio_dosagem;
static int ocupacao_reservatorio = -1;

static uint16_t porcoes[MINUTOS_DIA];
static QueueHandle_t fila_porcoes;
static QueueHandle_t fila_liberacao;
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
            gramas > 0 && gramas <= LIMITE_PORCAO_G){
            nova_agenda[minuto] = gramas;
        }
    }

    xQueueOverwrite(fila_porcoes, nova_agenda);
}

static void receber_liberacao(const char *json){
    JsonDocument documento;
    if (deserializeJson(documento, json) || !documento.is<bool>()){
        Serial.println("Comando de liberacao invalido no Firebase.");
        return;
    }

    bool liberar = documento.as<bool>();
    xQueueOverwrite(fila_liberacao, &liberar);
}

static bool dosagem_configurada(){
    return servo_pronto && LIMITE_POTE_G > 0 &&
           FATOR_POTE != 0.0f;
}

static void parar_dosagem(const char *motivo){
    if (servo_parar()){
        dosando = false;
        dosagem_manual = false;
        Serial.println(motivo);
    }
}

static void acompanhar_dosagem(unsigned long agora){
    if (!balanca_tem_leitura(&pote, agora)){
        parar_dosagem("Dosagem interrompida: falha na balanca.");
    } else if (pote.gramas >= LIMITE_POTE_G){
        parar_dosagem("Servo parado: limite da tigela atingido.");
    } else if (dosagem_manual && !liberar_racao){
        parar_dosagem("Liberacao cancelada pelo Firebase.");
    } else if (!dosagem_manual && pote.gramas - peso_inicial_pote >= porcao_atual_g){
        parar_dosagem("Servo parado: porcao atingida.");
    } else if (agora - inicio_dosagem >= LIMITE_DOSAGEM_MS){
        parar_dosagem("Dosagem interrompida: limite de tempo.");
    }
}

static void verificar_liberacao(unsigned long agora){
    if (!liberar_racao || liberacao_atendida || !dosagem_configurada() ||
        !balanca_tem_leitura(&pote, agora)){
        return;
    }

    liberacao_atendida = true;
    if (pote.gramas >= LIMITE_POTE_G){
        Serial.println("Liberacao ignorada: tigela cheia.");
    } else if (servo_girar()){
        inicio_dosagem = agora;
        dosagem_manual = true;
        dosando = true;
        Serial.println("Liberando racao ate o limite da tigela.");
    }
}

static void verificar_horario(time_t horario, int minuto, unsigned long agora){
    if (minuto < 0 || !memoria_pronta || !dosagem_configurada() || !balanca_tem_leitura(&pote, agora)){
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
    } else if (servo_girar()){
        peso_inicial_pote = pote.gramas;
        porcao_atual_g = gramas;
        inicio_dosagem = millis();
        dosagem_manual = false;
        dosando = true;
    }
}

static int calcular_ocupacao(int distancia_cm, int altura_cm){
    if (distancia_cm < 0 || altura_cm <= 0){
        return -1;
    }

    int porcentagem = (altura_cm - distancia_cm) * 100 / altura_cm;
    return constrain(porcentagem, 0, 100);
}

static void atualizar_nivel_reservatorio(unsigned long agora){
    static unsigned long ultima_leitura = -INTERVALO_NIVEL_MS;
    if (ALTURA_RESERVATORIO_CM <= 0 || agora - ultima_leitura < INTERVALO_NIVEL_MS){
        return;
    }

    int distancia;
    pegar_distancia_cm(&distancia);
    ocupacao_reservatorio = calcular_ocupacao(distancia, ALTURA_RESERVATORIO_CM);
    ultima_leitura = agora;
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

static void mostrar_reservatorio(){
    escrever_texto_centralizado("NIVEL DE RACAO", 5, 1);

    if (ocupacao_reservatorio < 0){
        escrever_texto_centralizado("--%", 24, 3);
        escrever_texto_centralizado("Nivel indisponivel", 51, 1);
        return;
    }

    char texto[8];
    snprintf(texto, sizeof(texto), "%d%%", ocupacao_reservatorio);
    escrever_texto_centralizado(texto, 24, 3);

    desenhar_retangulo(8, 53, 112, 8, false);
    int preenchimento = ocupacao_reservatorio * 110 / 100;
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
        mostrar_reservatorio();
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

    if (balanca_tem_leitura(&pote, agora)){
        Serial.printf("Pote (bruto): %ld\n", pote.bruto);
        Serial.printf("Pote: %.3f kg\n", pote.gramas / 1000.0f);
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

static void publicar_peso_tigela(unsigned long agora){
    static unsigned long ultimo_envio = -INTERVALO_ENVIO_MS;
    if (FATOR_POTE != 0.0f && balanca_tem_leitura(&pote, agora) &&
        agora - ultimo_envio >= INTERVALO_ENVIO_MS){
        if (enviar_peso_tigela(pote.gramas)){
            ultimo_envio = agora;
        }
    }
}

static void publicar_nivel_reservatorio(unsigned long agora){
    static unsigned long ultimo_envio = -INTERVALO_ENVIO_MS;

    if (ocupacao_reservatorio < 0 ||
        agora - ultimo_envio < INTERVALO_ENVIO_MS){
        return;
    }

    if (enviar_nivel_reservatorio(ocupacao_reservatorio)){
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
    fila_liberacao = xQueueCreate(1, sizeof(bool));
    const char *caminho_porcoes = "/comedouro/porcoes_diarias.json";
    const char *caminho_peso = "/comedouro/vasilha/gramas.json";
    const char *caminho_liberacao = "/comedouro/liberar_racao.json";

    if (fila_porcoes == nullptr || fila_liberacao == nullptr || !http_init(FIREBASE_URL) ||
        !iniciar_task_http(caminho_porcoes, receber_porcoes, caminho_peso,
                           caminho_liberacao, receber_liberacao)){
        Serial.println("Falha ao iniciar o Firebase.");
    }
}

void setup(){
    Serial.begin(115200);
    init_pinos();

    servo_pronto = servo_init(PINO_SERVO, SERVO_PARADO_US, SERVO_GIRO_US);

    init_oled();
    iniciar_balanca(&pote, POTE_DT, POTE_SCK, ZERO_POTE, FATOR_POTE);
    ultrassonico_init(ULTRASSONICO_TRIG, ULTRASSONICO_ECHO);

    memoria_pronta = memoria.begin("comedouro", false);
    if (memoria_pronta){
        ultimo_horario = memoria.getUInt("ultimo_horario", 0);
    }

    if (!dosagem_configurada()){
        Serial.println("Configure a balanca do pote, o limite do pote e os pulsos do servo.");
    }
    if (ALTURA_RESERVATORIO_CM <= 0){
        Serial.println("Configure a altura do reservatorio em centimetros.");
    }
    iniciar_firebase();
}

void loop(){
    atualizar_balanca(&pote);
    unsigned long agora = millis();

    if (fila_liberacao != nullptr && xQueueReceive(fila_liberacao, &liberar_racao, 0) == pdTRUE){
        if (liberar_racao && !liberacao_atendida){
            Serial.println("Comando recebido: liberar racao.");
        }
        if (!liberar_racao){
            liberacao_atendida = false;
        }
    }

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

    verificar_liberacao(agora);
    if (!dosando){
        verificar_horario(horario, minuto, agora);
    }
    if (!dosando){
        atualizar_nivel_reservatorio(agora);
        atualizar_oled(minuto, agora);
        mostrar_logs(minuto, agora);
        publicar_peso_tigela(agora);
        publicar_nivel_reservatorio(agora);
    }

    delay(5);
}
