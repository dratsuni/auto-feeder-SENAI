#include <Arduino.h>
#include "include/logs.h"
#include "../conectividade/agendamento/include/agendamento.h"
#include "../hx711/include/tigela.h"

#define LIMITE_CICLO_MS 1000UL
#define INTERVALO_LOG_MS 3000UL

static unsigned long ultimo_ciclo;

void reiniciar_tempo_ciclo(){
    ultimo_ciclo = millis();
}

void verificar_tempo_ciclo(unsigned long inicio){
    if (ultimo_ciclo && inicio - ultimo_ciclo > LIMITE_CICLO_MS){
        Serial.printf("[Loop] Ciclo demorou %lu ms.\n", inicio - ultimo_ciclo);
    }
    ultimo_ciclo = inicio;
}

void mostrar_logs(const char *hora_atual, unsigned long agora){
    static unsigned long ultimo_log = 0;
    static bool aguardando_relogio = false;
    static bool aguardando_firebase = false;

    bool sem_agenda = !agenda_recebida();
    if (sem_agenda && !aguardando_firebase){
        Serial.println("Aguardando Firebase.");
    }
    aguardando_firebase = sem_agenda;

    if (!hora_atual && !aguardando_relogio){
        Serial.println("Aguardando relogio.");
    }
    aguardando_relogio = !hora_atual;

    if (agora - ultimo_log < INTERVALO_LOG_MS){
        return;
    }
    ultimo_log = agora;

    if (tigela_tem_leitura(agora)){
        Serial.printf("Pote (bruto): %ld\n", leitura_bruta_tigela());
        if (capacidade_tigela()){
            Serial.printf("Pote (zero): %ld | Sem filtro: %+.3f g\n", zero_tigela(), peso_tigela_com_sinal());
            Serial.printf("Pote: %.3f kg\n", peso_tigela_filtrado() / 1000.0f);
        }
    } else {
        Serial.println("Pote: sem leitura do HX711.");
    }
}
