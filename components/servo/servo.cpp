#include <Arduino.h>
#include <ESP32Servo.h>
#include "./include/servo.h"

#define SERVO_PULSO_MIN_US 1000
#define SERVO_PULSO_MAX_US 2000

static Servo motor;

bool servo_init(int pino){
    if (!digitalPinCanOutput(pino)){
        return false;
    }

    motor.attach(pino, SERVO_PULSO_MIN_US, SERVO_PULSO_MAX_US);
    return motor.attached();
}

bool servo_posicionar(int angulo){
    if (!motor.attached() || angulo < 0 || angulo > 180){
        return false;
    }

    motor.write(angulo);
    return true;
}
