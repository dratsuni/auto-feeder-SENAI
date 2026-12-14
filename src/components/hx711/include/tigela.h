#pragma once

#include <Preferences.h>

#define CAPACIDADE_MAX_G 3000
#define FATOR_POTE (-388.0f)
#define TOLERANCIA_ZERO_G 1.0f

void iniciar_tigela(Preferences *memoria);
bool atualizar_tigela();
void reiniciar_leitura_tigela();
const char *configurar_tigela(int capacidade);
int capacidade_tigela();
bool tigela_cheia_confirmada();
float peso_tigela();
float peso_tigela_filtrado();
float peso_tigela_com_sinal();
long zero_tigela();
long leitura_bruta_tigela();
bool tigela_tem_leitura(unsigned long agora);
