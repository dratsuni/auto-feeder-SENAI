#include <Arduino.h>
#include <ESP32Servo.h>
#include "./include/servo.h"

#define SERVO_PULSO_MIN_US 1000
#define SERVO_PULSO_MAX_US 2000
#define SERVO_LENTO_US 1600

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
    if (!motor.attached()){
        Serial.println("Falha ao iniciar o servo.");
        return false;
    }

    motor.setTimerWidth(16);
    if (!motor.attached()){
        Serial.println("Falha ao configurar o PWM do servo.");
        return false;
    }

    Serial.printf("Servo iniciado: GPIO %d, 50 Hz, %d bits.\n", pino, motor.readTimerWidth());
    return servo_parar();
}

bool servo_girar(bool lento){
    if (!motor.attached()){
        return false;
    }

    int pulso = lento ? SERVO_LENTO_US : pulso_giro;
    motor.writeMicroseconds(pulso);
    Serial.printf("Servo girando: %d us.\n", pulso);
    return true;
}

bool servo_parar(){
    if (!motor.attached()){
        return false;
    }

    motor.writeMicroseconds(pulso_parado);
    Serial.printf("Servo parado: %d us.\n", pulso_parado);
    return true;
}
