#pragma once

#include <Preferences.h>
#include <time.h>

void iniciar_servo_dosagem();
void iniciar_dosagem(Preferences *memoria);
bool esta_dosando();
void reiniciar_liberacao_manual();
void atualizar_comando_manual();
void acompanhar_dosagem(unsigned long agora);
void verificar_dosagem(time_t horario, const char *hora_atual, unsigned long agora);
