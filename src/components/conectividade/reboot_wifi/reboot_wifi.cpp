#include <Arduino.h>
#include <OneButton.h>
#include "include/reboot_wifi.h"
#include "../../pinos/include/pino.h"

static OneButton botao;

int reboot_wifi(bool dosando){
    static bool iniciado = false;
    static bool anterior = false;
    static bool ignorar = false;
    const unsigned int tempo_ms = TEMPO_BOOT_S * 1000;

    bool pressionado = digitalRead(BOTAO_BOOT) == LOW;
    if (!iniciado){
        botao.setDebounceMs(-25);
        botao.setPressMs(tempo_ms);
        Serial.printf("[BOOT] GPIO %d inicializado.\n", BOTAO_BOOT);
        iniciado = true;
    }

    botao.tick(pressionado);
    if (botao.debouncedValue() != anterior){
        anterior = botao.debouncedValue();
        Serial.println(anterior ? "[BOOT] Pressionado." : "[BOOT] Solto.");
    }

    if (!anterior) ignorar = false;
    if (dosando){
        ignorar = anterior;
        return 0;
    }
    if (ignorar || !pressionado) return 0;
    if (botao.isLongPressed()){
        ignorar = true;
        Serial.println("[BOOT] Abrindo portal do comedouro.");
        return 100;
    }

    int progresso = botao.getPressedMs() * 100 / tempo_ms;
    return constrain(progresso, 1, 99);
}
