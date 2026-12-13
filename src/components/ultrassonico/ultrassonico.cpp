#include <Arduino.h>
#include "include/ultrassonico.h"

#define ULTRASSONICO_TIMEOUT 30000UL
#define INTERVALO_NIVEL_MS 1000UL

static int ocupacao_reservatorio = -1;

typedef struct {
    int pin_trig;
    int pin_echo;
} ultrassonico_t;

ultrassonico_t ultrassonico;
static void pulse(){
    digitalWrite(ultrassonico.pin_trig, LOW);
    delayMicroseconds(2);
    digitalWrite(ultrassonico.pin_trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(ultrassonico.pin_trig, LOW);
}

void ultrassonico_init(int pin_trig, int pin_echo){
    ultrassonico = (ultrassonico_t) {pin_trig, pin_echo};
    pinMode(ultrassonico.pin_trig, OUTPUT);
    pinMode(ultrassonico.pin_echo, INPUT);
}
void pegar_distancia_cm(int *distancia){
    pulse();
    unsigned long duracao_us = pulseIn(ultrassonico.pin_echo, HIGH, ULTRASSONICO_TIMEOUT);

    if (duracao_us == 0){
        *distancia = -1;
        return;
    }

    *distancia = duracao_us / 58;
}

static int calcular_ocupacao(int distancia_cm, int altura_cm){
    if (distancia_cm < 0 || altura_cm <= 0){
        return -1;
    }

    int porcentagem = (altura_cm - distancia_cm) * 100 / altura_cm;
    return constrain(porcentagem, 0, 100);
}

void atualizar_nivel_reservatorio(unsigned long agora){
    static unsigned long ultima_leitura = -INTERVALO_NIVEL_MS;
    if (ALTURA_RESERVATORIO_CM <= 0 || agora - ultima_leitura < INTERVALO_NIVEL_MS){
        return;
    }

    int distancia;
    pegar_distancia_cm(&distancia);
    ocupacao_reservatorio = calcular_ocupacao(distancia, ALTURA_RESERVATORIO_CM);
    ultima_leitura = agora;
}

int pegar_ocupacao_reservatorio(){
    return ocupacao_reservatorio;
}
