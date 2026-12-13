#include <Arduino.h>
#include <Preferences.h>
#include <time.h>

#include "src/components/conectividade/agendamento/include/agendamento.h"
#include "src/components/conectividade/firebase/include/firebase.h"
#include "src/components/conectividade/reboot_wifi/include/reboot_wifi.h"
#include "src/components/conectividade/wifimanager/include/gerenciador_comedouro.h"
#include "src/components/dosagem/include/dosagem.h"
#include "src/components/hx711/include/tigela.h"
#include "src/components/logs/include/logs.h"
#include "src/components/oled/include/config_tela.h"
#include "src/components/oled/include/oled.h"
#include "src/components/pinos/include/pino.h"
#include "src/components/ultrassonico/include/ultrassonico.h"

static Preferences memoria;

void setup(){
    Serial.begin(115200);
    init_pinos();
    iniciar_servo_dosagem();
    init_oled();
    ultrassonico_init(ULTRASSONICO_TRIG, ULTRASSONICO_ECHO);

    Preferences *armazenamento = memoria.begin("comedouro", false) ? &memoria : nullptr;
    iniciar_dosagem(armazenamento);
    iniciar_tigela(armazenamento);

    if (!capacidade_tigela()){
        Serial.println("Configure a tigela no portal do comedouro.");
    }
    if (ALTURA_RESERVATORIO_CM <= 0){
        Serial.println("Configure a altura do reservatorio em centimetros.");
    }
    if (!iniciar_gerenciador_comedouro(capacidade_tigela())){
        Serial.println("Falha ao iniciar o gerenciador do comedouro.");
    }
}

void loop(){
    unsigned long inicio = millis();
    verificar_tempo_ciclo(inicio);

    int progresso_wifi = reboot_wifi(esta_dosando());
    if (!esta_dosando() && progresso_wifi > 0){
        atualizar_oled(nullptr, inicio, progresso_wifi);
    }

    iniciar_firebase();

    bool nova_leitura = atualizar_tigela();
    unsigned long agora = millis();
    if (!esta_dosando() && senha_portal_wifi()){
        configurar_tigela(nova_leitura, agora);
    }

    atualizar_comando_manual();
    if (esta_dosando()){
        acompanhar_dosagem(agora);
        delay(5);
        return;
    }

    atualizar_agenda();
    time_t horario = time(nullptr);
    const char *hora_atual = hora_local(horario);

    verificar_dosagem(horario, hora_atual, agora);

    if (!esta_dosando()){
        atualizar_nivel_reservatorio(agora);
        if (progresso_wifi == 0){
            dados_tela_t dados;
            dados.hora_atual = hora_atual;
            dados.ocupacao_reservatorio = pegar_ocupacao_reservatorio();
            dados.capacidade_tigela = capacidade_tigela();
            dados.peso_tigela = peso_tigela();
            dados.peso_disponivel = tigela_tem_leitura(agora) && FATOR_POTE != 0.0f;
            atualizar_oled(&dados, agora, 0);
        }
        mostrar_logs(hora_atual, agora);
        publicar_medidas(agora);
    }

    delay(5);
}
