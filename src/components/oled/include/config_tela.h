#pragma once

typedef struct {
    const char *hora_atual;
    int ocupacao_reservatorio;
    int capacidade_tigela;
    float peso_tigela;
    bool peso_disponivel;
} dados_tela_t;

void mostrar_configuracao_wifi(const char *senha, int progresso_wifi);
void atualizar_oled(const dados_tela_t *dados, unsigned long agora, int progresso_wifi);
