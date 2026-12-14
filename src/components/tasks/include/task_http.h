#ifndef TASK_HTTP_H
#define TASK_HTTP_H

#include <stdint.h>

typedef void (*receber_liberacao_t)(const char *json, int64_t inicio);

bool iniciar_task_http(const char *caminho, bool (*receber_json)(const char *json),
                      const char *caminho_peso, const char *caminho_liberacao,
                      receber_liberacao_t receber_liberacao);
bool enviar_peso_tigela(float peso_g);
bool enviar_nivel_reservatorio(int porcentagem);

#endif
