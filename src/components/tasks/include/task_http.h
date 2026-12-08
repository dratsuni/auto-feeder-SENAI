#ifndef TASK_HTTP_H
#define TASK_HTTP_H

bool iniciar_task_http(const char *caminho, void (*receber_json)(const char *json),
                      const char *caminho_peso, const char *caminho_liberacao,
                      void (*receber_liberacao)(const char *json));
bool enviar_peso_tigela(float peso_kg);
bool enviar_nivel_reservatorio(int porcentagem);

#endif
