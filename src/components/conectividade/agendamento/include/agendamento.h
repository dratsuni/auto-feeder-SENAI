#pragma once

#include <stdint.h>
#include <time.h>

#define MAX_AGENDAMENTOS 15

typedef struct {
    char hora[6];
    uint16_t gramas;
} horario_porcao_t;

typedef struct {
    horario_porcao_t porcoes[MAX_AGENDAMENTOS];
    uint8_t quantidade;
} agenda_t;

bool iniciar_agendamento();
bool receber_porcoes(const char *json);
void atualizar_agenda();
bool agenda_recebida();
int buscar_porcao(const char *hora_atual);
const horario_porcao_t *buscar_proxima_porcao(const char *hora_atual, bool *amanha);
const char *hora_local(time_t horario);
