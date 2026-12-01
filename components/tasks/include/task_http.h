#ifndef TASK_HTTP_H
#define TASK_HTTP_H

bool iniciar_task_http(const char *caminho, void (*receber_json)(const char *json),
                      const char *caminho_peso = "/comedouro/racao_reservatorio_kg.json");

bool enviar_peso_reservatorio(float peso_kg);

#endif
