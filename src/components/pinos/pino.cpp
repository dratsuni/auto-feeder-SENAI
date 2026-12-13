#include <Arduino.h>
#include <Wire.h>
#include "include/pino.h"

void init_pinos(){
    pinMode(BOTAO_BOOT, INPUT_PULLUP);
    pinMode(POTE_DT, INPUT_PULLUP);
    pinMode(POTE_SCK, OUTPUT);
    digitalWrite(POTE_SCK, LOW);

    pinMode(PINO_SERVO, OUTPUT);
    digitalWrite(PINO_SERVO, LOW);

    pinMode(ULTRASSONICO_TRIG, OUTPUT);
    digitalWrite(ULTRASSONICO_TRIG, LOW);
    pinMode(ULTRASSONICO_ECHO, INPUT);

    Wire.setPins(OLED_SDA, OLED_SCL);
}
