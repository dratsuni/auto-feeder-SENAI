#ifndef COMEDOURO_SERVO_H
#define COMEDOURO_SERVO_H

bool servo_init(int pino, int pulso_parado_us, int pulso_giro_us);
bool servo_girar(bool lento);
bool servo_parar();

#endif
