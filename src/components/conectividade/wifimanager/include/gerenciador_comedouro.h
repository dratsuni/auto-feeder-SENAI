#pragma once

#define CAPACIDADE_MAX_G 3000

bool iniciar_gerenciador_comedouro(int capacidade_g);
bool receber_pedido_tigela(int *capacidade_g);
void responder_pedido_tigela(const char *erro);
void solicitar_configuracao_wifi();
bool wifi_configurado();
const char *senha_portal_wifi();
