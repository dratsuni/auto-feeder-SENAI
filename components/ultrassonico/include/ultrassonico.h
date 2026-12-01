#ifndef ULTRASSONICO_H
#define ULTRASSONICO_H


void ultrassonico_init(int pin_trig, int pin_echo);
void pegar_distancia_cm(int *distancia);

#endif