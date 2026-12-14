#pragma once

#define CAMINHO_PORCOES "/comedouro/porcoes_diarias.json"
#define CAMINHO_PESO "/comedouro/vasilha/gramas.json"
#define CAMINHO_LIBERACAO "/comedouro/liberar_racao.json"
#define CAMINHO_NIVEL "/comedouro/reservatorio/percentual.json"
#define CAMINHO_STATUS "/comedouro/status_conexao.json"

void iniciar_firebase();
void descartar_liberacao_anterior();
bool ler_liberacao(bool *liberar);
void publicar_medidas(unsigned long agora);
