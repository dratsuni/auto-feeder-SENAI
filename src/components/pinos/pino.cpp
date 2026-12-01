#include <Arduino.h>
#include <Wire.h>
#include "include/pino.h"

void init_pinos(){
    pinMode(RESERVATORIO_DT, INPUT_PULLUP);
    pinMode(RESERVATORIO_SCK, OUTPUT);
    digitalWrite(RESERVATORIO_SCK, LOW);

    pinMode(POTE_DT, INPUT_PULLUP);
    pinMode(POTE_SCK, OUTPUT);
    digitalWrite(POTE_SCK, LOW);

    pinMode(PINO_SERVO, OUTPUT);
    digitalWrite(PINO_SERVO, LOW);

    Wire.setPins(OLED_SDA, OLED_SCL);
}
