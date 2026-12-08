#include <Arduino.h>
#include "include/ultrassonico.h"

#define ULTRASSONICO_TIMEOUT 30000UL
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

