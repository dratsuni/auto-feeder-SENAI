#include <Arduino.h>
#include <ESP32Servo.h>
#include "./include/servo.h"

#define SERVO_PULSO_MIN_US 1000
#define SERVO_PULSO_MAX_US 2000

static Servo motor;
static int pulso_parado;
static int pulso_giro;

bool servo_init(int pino, int pulso_parado_us, int pulso_giro_us){
    if (!digitalPinCanOutput(pino) ||
        pulso_parado_us < SERVO_PULSO_MIN_US || pulso_parado_us > SERVO_PULSO_MAX_US ||
        pulso_giro_us < SERVO_PULSO_MIN_US || pulso_giro_us > SERVO_PULSO_MAX_US ||
        pulso_parado_us == pulso_giro_us){
        return false;
    }

    pulso_parado = pulso_parado_us;
    pulso_giro = pulso_giro_us;
    motor.setPeriodHertz(50);
    motor.attach(pino, SERVO_PULSO_MIN_US, SERVO_PULSO_MAX_US);
    return servo_parar();
}

bool servo_girar(){
    if (!motor.attached()){
        return false;
    }

    motor.writeMicroseconds(pulso_giro);
    return true;
}

bool servo_parar(){
    if (!motor.attached()){
        return false;
    }

    motor.writeMicroseconds(pulso_parado);
    return true;
}
