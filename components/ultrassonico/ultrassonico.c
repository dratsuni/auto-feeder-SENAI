#include <Arduino.h>

#define ULTRASSONICO_TIMEOUT 30000UL
typedef struct {
    int pin_trig;
    int pin_echo;
} ultrassonico_t;

ultrassonico_t ultrassonico;
void pulse(){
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
    unsigned long ms_pulse = pulseIn(ultrassonico.pin_echo, HIGH, ULTRASSONICO_TIMEOUT);

    *distancia =  ms_pulse / 58;
}

