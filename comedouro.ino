#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <time.h>

#include "src/components/conectividade/reboot_wifi/include/reboot_wifi.h"
#include "src/components/conectividade/wifi/include/wifi.h"
#include "src/components/conectividade/wifimanager/include/gerenciador_comedouro.h"
#include "src/components/http/include/http.h"
#include "src/components/hx711/include/hx711.h"
#include "src/components/oled/include/oled.h"
#include "src/components/pinos/include/pino.h"
#include "src/components/servo/include/servo.h"
#include "src/components/tasks/include/task_http.h"
#include "src/components/ultrassonico/include/ultrassonico.h"

// Configuração da bancada
static const char FIREBASE_URL[] = "https://comedouro-2174a-default-rtdb.firebaseio.com/";

// Fator da célula de carga em contagens por grama.
static const float FATOR_POTE = -388.0f;
static const int SERVO_PARADO_US = 1500;
static const int SERVO_GIRO_US = 2000;
static const int ALTURA_RESERVATORIO_CM = 50;

static const int LIMITE_PORCAO_G = CAPACIDADE_MAX_G;
static const unsigned long LIMITE_DOSAGEM_MS = 15000;
static const unsigned long INTERVALO_TELA_MS = 3000;
static const unsigned long LIMITE_CONEXAO_MS = 15000;
static const unsigned long INTERVALO_ENVIO_MS = 10000;
static const unsigned long INTERVALO_NIVEL_MS = 1000;
static const int MAX_AGENDAMENTOS = 15;

typedef struct {
    char hora[6];
    uint16_t gramas;
} horario_porcao_t;

typedef struct {
    horario_porcao_t porcoes[MAX_AGENDAMENTOS];
    uint8_t quantidade;
} agenda_t;

struct ConfiguracaoTigela {
    long zero;
    int capacidade_g;
};
static ConfiguracaoTigela tigela;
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

static agenda_t agenda;
static QueueHandle_t fila_porcoes;
static QueueHandle_t fila_liberacao;
static bool recebeu_porcoes;
static bool firebase_iniciado;
static Preferences memoria;
static bool memoria_pronta;
static uint32_t ultimo_horario;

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

static bool receber_porcoes(const char *json){
    JsonDocument documento;
    if (deserializeJson(documento, json) ||
        (!documento.isNull() && !documento.is<JsonObject>())){
        Serial.println("Agenda invalida no Firebase.");
        return false;
    }

    if (documento.size() > MAX_AGENDAMENTOS){
        Serial.println("Agenda excede o limite de 15 horarios.");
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

static void receber_liberacao(const char *json){
    JsonDocument documento;
    if (deserializeJson(documento, json) || !documento.is<bool>()){
        Serial.println("Comando de liberacao invalido no Firebase.");
        return;
    }

    bool liberar = documento.as<bool>();
    xQueueOverwrite(fila_liberacao, &liberar);
}

static void carregar_tigela(){
    if (memoria.getBytesLength("tigela") != sizeof(tigela)) return;
    ConfiguracaoTigela salva;
    if (memoria.getBytes("tigela", &salva, sizeof(salva)) == sizeof(salva) &&
        salva.capacidade_g > 0 && salva.capacidade_g <= CAPACIDADE_MAX_G &&
        salva.zero > -8388608L && salva.zero < 8388607L){
        tigela = salva;
    }
}

static void configurar_tigela(bool nova_leitura, unsigned long agora){
    static long leituras[HX711_AMOSTRAS];
    static int quantidade = 0;
    static int capacidade = 0;
    static unsigned long inicio;

    if (!capacidade){
        if (!receber_pedido_tigela(&capacidade)) return;
        quantidade = 0;
        inicio = agora;
        return;
    }

    const char *erro = nullptr;
    if (agora - inicio >= 2500){
        erro = "Sem sinal da balança. Verifique a conexão do sensor.";
    } else {
        if (!nova_leitura) return;
        leituras[quantidade++] = pote.bruto;
        if (quantidade < HX711_AMOSTRAS) return;

        ConfiguracaoTigela nova = {0, capacidade};
        if (!tarar_balanca(leituras, pote.fator, &nova.zero)){
            erro = "Leitura instável ou inválida. Deixe a tigela vazia e parada.";
        } else if (!memoria_pronta){
            erro = "Memória indisponível.";
        } else if (nova.zero != tigela.zero || nova.capacidade_g != tigela.capacidade_g){
            if (memoria.putBytes("tigela", &nova, sizeof(nova)) == sizeof(nova)){
                tigela = nova;
                pote.zero = nova.zero;
                pote.leu = false;
            } else {
                erro = "Não foi possível salvar a configuração.";
            }
        }
    }
    capacidade = 0;
    responder_pedido_tigela(erro);
}

static bool dosagem_configurada(){
    return servo_pronto && tigela.capacidade_g > 0 && FATOR_POTE != 0.0f && wifi_configurado();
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
    } else if (pote.gramas >= tigela.capacidade_g){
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
    if (pote.gramas >= tigela.capacidade_g){
        Serial.println("Liberacao ignorada: tigela cheia.");
    } else if (servo_girar()){
        inicio_dosagem = agora;
        dosagem_manual = true;
        dosando = true;
        Serial.println("Liberando racao ate o limite da tigela.");
    }
}

static int buscar_porcao(const char *hora_atual){
    for (int i = 0; i < agenda.quantidade; i++){
        if (strcmp(agenda.porcoes[i].hora, hora_atual) == 0){
            return agenda.porcoes[i].gramas;
        }
    }
    return 0;
}

static void verificar_horario(time_t horario, const char *hora_atual, unsigned long agora){
    if (!hora_atual || !memoria_pronta || !dosagem_configurada() || !balanca_tem_leitura(&pote, agora)){
        return;
    }

    int gramas = buscar_porcao(hora_atual);
    uint32_t horario_atual = horario / 60;
    if (gramas == 0 || horario_atual <= ultimo_horario){
        return;
    }

    ultimo_horario = horario_atual;
    if (memoria.putUInt("ultimo_horario", ultimo_horario) != sizeof(ultimo_horario)){
        Serial.println("Porcao cancelada: erro ao salvar horario.");
        return;
    }

    if (pote.gramas + gramas > tigela.capacidade_g){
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

static void mostrar_proxima_porcao(const char *hora_atual){
    escrever_texto_centralizado("PROXIMA PORCAO", 5, 1);

    if (agenda.quantidade == 0){
        escrever_texto_centralizado("Sem", 24, 2);
        escrever_texto_centralizado("horarios", 45, 2);
        return;
    }

    int proxima = 0;
    const char *dia = "Amanha";
    for (int i = 0; i < agenda.quantidade; i++){
        if (strcmp(agenda.porcoes[i].hora, hora_atual) > 0){
            proxima = i;
            dia = "Hoje";
            break;
        }
    }

    char texto[16];
    escrever_texto_centralizado(agenda.porcoes[proxima].hora, 24, 2);
    snprintf(texto, sizeof(texto), "%u g", (unsigned)agenda.porcoes[proxima].gramas);
    escrever_texto(texto, 8, 46, 2);
    escrever_texto(dia, 88, 51, 1);
}

static void desenhar_barra(float valor, float limite){
    int preenchimento = valor * 110 / limite;
    preenchimento = constrain(preenchimento, 0, 110);
    desenhar_retangulo(8, 53, 112, 8, false);
    if (preenchimento > 0){
        desenhar_retangulo(9, 54, preenchimento, 6, true);
    }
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

    desenhar_barra(ocupacao_reservatorio, 100);
}

static void mostrar_tigela(unsigned long agora){
    escrever_texto_centralizado("PESO DA TIGELA", 5, 1);

    if (!tigela.capacidade_g){
        escrever_texto_centralizado("Configure a tigela", 25, 1);
        escrever_texto_centralizado("Segure BOOT por 5s", 44, 1);
        return;
    }

    if (!balanca_tem_leitura(&pote, agora) || FATOR_POTE == 0.0f){
        escrever_texto_centralizado("-- g", 24, 3);
        escrever_texto_centralizado("Peso indisponivel", 51, 1);
        return;
    }

    char texto[12];
    snprintf(texto, sizeof(texto), "%.0f g", pote.gramas);
    escrever_texto_centralizado(texto, 24, 3);

    desenhar_barra(pote.gramas, tigela.capacidade_g);
}

static void mostrar_status(const char *hora_atual){
    escrever_texto_centralizado("STATUS DO COMEDOURO", 2, 1);
    escrever_texto_centralizado("Hora atual", 13, 1);
    escrever_texto_centralizado(hora_atual ? hora_atual : "--:--", 21, 2);
    escrever_texto_centralizado("Status da conexao", 37, 1);
    const char *status = "Online";
    if (WiFi.status() != WL_CONNECTED){
        status = "Sem Wi-Fi";
    } else if (!http_online(LIMITE_CONEXAO_MS)){
        status = "Sem dados";
    }
    escrever_texto_centralizado(status, 46, 2);
}

static void atualizar_oled(const char *hora_atual, unsigned long agora, int progresso_wifi){
    static unsigned long ultima_tela = -INTERVALO_TELA_MS;
    static int tela = 0;
    static bool mostrando_wifi = false;
    static int ultimo_progresso = 0;
    const char *senha = senha_portal_wifi();
    if (senha || progresso_wifi > 0){
        if (mostrando_wifi && ultimo_progresso == progresso_wifi) return;
        clear();
        desenhar_retangulo(0, 0, 128, 64, false);
        escrever_texto_centralizado("CONFIGURAR COMEDOURO", 4, 1);
        desenhar_linha(1, 15, 126, 15);
        if (senha){
            escrever_texto_centralizado("Rede: Comedouro", 20, 1);
            escrever_texto_centralizado("Senha", 31, 1);
            escrever_texto_centralizado(senha, 41, 1);
            escrever_texto_centralizado("Acesse 192.168.4.1", 53, 1);
        } else {
            char texto[12];
            snprintf(texto, sizeof(texto), "%d/%d s", progresso_wifi * TEMPO_BOOT_S / 100, TEMPO_BOOT_S);
            escrever_texto_centralizado("Segure o BOOT", 20, 1);
            escrever_texto_centralizado(texto, 32, 2);
            desenhar_barra(progresso_wifi, 100);
        }
        atualizar_display();
        mostrando_wifi = true;
        ultimo_progresso = progresso_wifi;
        return;
    }
    if (mostrando_wifi){
        if (ultimo_progresso == 100 && !wifi_configurado()) return;
        mostrando_wifi = false;
        ultimo_progresso = 0;
        ultima_tela = agora - INTERVALO_TELA_MS;
    }
    if (agora - ultima_tela < INTERVALO_TELA_MS){
        return;
    }

    if (tela == 1 && (!hora_atual || !recebeu_porcoes)){
        tela = 2;
    }
    clear();
    desenhar_retangulo(0, 0, 128, 64, false);
    int divisor = tela == 2 ? 11 : 17;
    desenhar_linha(1, divisor, 126, divisor);

    if (tela == 0){
        mostrar_reservatorio();
    } else if (tela == 1){
        mostrar_proxima_porcao(hora_atual);
    } else if (tela == 2){
        mostrar_status(hora_atual);
    } else {
        mostrar_tigela(agora);
    }

    atualizar_display();
    tela = (tela + 1) % 4;
    ultima_tela = agora;
}

static void mostrar_logs(const char *hora_atual, unsigned long agora){
    static unsigned long ultimo_log = 0;
    static bool aguardando_relogio = false;
    static bool aguardando_firebase = false;

    if (!recebeu_porcoes && !aguardando_firebase){
        Serial.println("Aguardando Firebase.");
    }
    aguardando_firebase = !recebeu_porcoes;

    if (!hora_atual && !aguardando_relogio){
        Serial.println("Aguardando relogio.");
    }
    aguardando_relogio = !hora_atual;

    if (agora - ultimo_log < 3000){
        return;
    }
    ultimo_log = agora;

    if (balanca_tem_leitura(&pote, agora)){
        Serial.printf("Pote (bruto): %ld\n", pote.bruto);
        if (tigela.capacidade_g) Serial.printf("Pote: %.3f kg\n", pote.gramas / 1000.0f);
    } else {
        Serial.println("Pote: sem leitura do HX711.");
    }
}

static const char *hora_local(time_t horario){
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

static void publicar_medidas(unsigned long agora){
    static unsigned long ultimo_peso = -INTERVALO_ENVIO_MS;
    static unsigned long ultimo_nivel = -INTERVALO_ENVIO_MS;
    static unsigned int conexao = 0;

    if (!firebase_iniciado || WiFi.status() != WL_CONNECTED) return;

    unsigned int atual = numero_conexao_wifi();
    if (atual != conexao){
        conexao = atual;
        ultimo_peso = ultimo_nivel = agora - INTERVALO_ENVIO_MS;
    }

    if (tigela.capacidade_g && wifi_configurado() && FATOR_POTE != 0.0f && balanca_tem_leitura(&pote, agora) &&
        agora - ultimo_peso >= INTERVALO_ENVIO_MS && enviar_peso_tigela(pote.gramas)){
        ultimo_peso = agora;
    }

    if (ocupacao_reservatorio >= 0 && agora - ultimo_nivel >= INTERVALO_ENVIO_MS &&
        enviar_nivel_reservatorio(ocupacao_reservatorio)){
        ultimo_nivel = agora;
    }
}

static void iniciar_firebase(){
    fila_porcoes = xQueueCreate(1, sizeof(agenda));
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
    ultrassonico_init(ULTRASSONICO_TRIG, ULTRASSONICO_ECHO);

    memoria_pronta = memoria.begin("comedouro", false);
    if (memoria_pronta){
        ultimo_horario = memoria.getUInt("ultimo_horario", 0);
        carregar_tigela();
    }
    iniciar_balanca(&pote, POTE_DT, POTE_SCK, tigela.zero, FATOR_POTE);

    if (!tigela.capacidade_g){
        Serial.println("Configure a tigela no portal do comedouro.");
    }
    if (ALTURA_RESERVATORIO_CM <= 0){
        Serial.println("Configure a altura do reservatorio em centimetros.");
    }
    if (!iniciar_gerenciador_comedouro(tigela.capacidade_g)){
        Serial.println("Falha ao iniciar o gerenciador do comedouro.");
    }
}

void loop(){
    static unsigned long ultimo_ciclo = 0;
    unsigned long inicio = millis();
    if (ultimo_ciclo && inicio - ultimo_ciclo > 1000){
        Serial.printf("[Loop] Ciclo demorou %lu ms.\n", inicio - ultimo_ciclo);
    }
    ultimo_ciclo = inicio;

    int progresso_wifi = reboot_wifi(dosando);
    if (!dosando && progresso_wifi > 0){
        atualizar_oled(nullptr, inicio, progresso_wifi);
    }

    if (!firebase_iniciado && wifi_configurado()){
        iniciar_firebase();
        firebase_iniciado = true;
    }
    bool nova_leitura = atualizar_balanca(&pote);
    unsigned long agora = millis();
    if (!dosando && senha_portal_wifi()){
        configurar_tigela(nova_leitura, agora);
    }

    if (fila_liberacao != nullptr && xQueueReceive(fila_liberacao, &liberar_racao, 0) == pdTRUE){
        if (liberar_racao && !dosagem_configurada()){
            liberacao_atendida = true;
        } else if (liberar_racao && !liberacao_atendida){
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

    if (fila_porcoes != nullptr && xQueueReceive(fila_porcoes, &agenda, 0) == pdTRUE){
        recebeu_porcoes = true;
    }

    time_t horario = time(nullptr);
    const char *hora_atual = hora_local(horario);

    verificar_liberacao(agora);
    if (!dosando){
        verificar_horario(horario, hora_atual, agora);
    }
    if (!dosando){
        atualizar_nivel_reservatorio(agora);
        if (progresso_wifi == 0){
            atualizar_oled(hora_atual, agora, 0);
        }
        mostrar_logs(hora_atual, agora);
        publicar_medidas(agora);
    }

    delay(5);
}
