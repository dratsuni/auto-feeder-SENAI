#pragma once

#include <Preferences.h>

#define FATOR_POTE (-388.0f)

void iniciar_tigela(Preferences *memoria);
bool atualizar_tigela();
void configurar_tigela(bool nova_leitura, unsigned long agora);
int capacidade_tigela();
float peso_tigela();
long leitura_bruta_tigela();
bool tigela_tem_leitura(unsigned long agora);
