#ifndef ULTRASSONICO_H
#define ULTRASSONICO_H

#define ALTURA_RESERVATORIO_CM 50

void ultrassonico_init(int pin_trig, int pin_echo);
void pegar_distancia_cm(int *distancia);
void atualizar_nivel_reservatorio(unsigned long agora);
int pegar_ocupacao_reservatorio();

#endif
