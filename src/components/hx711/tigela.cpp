#include <Arduino.h>
#include "include/tigela.h"
#include "include/hx711.h"
#include "../pinos/include/pino.h"
#include "../conectividade/wifimanager/include/gerenciador_comedouro.h"

#define LIMITE_TARA_MS 2500UL

typedef struct {
    long zero;
    int capacidade_g;
} configuracao_tigela_t;

static configuracao_tigela_t tigela;
static Balanca pote;
static Preferences *memoria_tigela;

static void carregar_tigela(){
    if (memoria_tigela->getBytesLength("tigela") != sizeof(tigela)) return;
    configuracao_tigela_t salva;
    if (memoria_tigela->getBytes("tigela", &salva, sizeof(salva)) == sizeof(salva) &&
        salva.capacidade_g > 0 && salva.capacidade_g <= CAPACIDADE_MAX_G &&
        salva.zero > -8388608L && salva.zero < 8388607L){
        tigela = salva;
    }
}

void configurar_tigela(bool nova_leitura, unsigned long agora){
    static long leituras[HX711_AMOSTRAS];
    static int quantidade = 0;
    static int capacidade = 0;
    static unsigned long inicio;

    if (!capacidade){
        if (!receber_pedido_tigela(&capacidade)) return;
        quantidade = 0;
        inicio = agora;
        return;
    }

    const char *erro = nullptr;
    if (agora - inicio >= LIMITE_TARA_MS){
        erro = "Sem sinal da balança. Verifique a conexão do sensor.";
    } else {
        if (!nova_leitura) return;
        leituras[quantidade++] = pote.bruto;
        if (quantidade < HX711_AMOSTRAS) return;

        configuracao_tigela_t nova = {0, capacidade};
        if (!tarar_balanca(leituras, pote.fator, &nova.zero)){
            erro = "Leitura instável ou inválida. Deixe a tigela vazia e parada.";
        } else if (!memoria_tigela){
            erro = "Memória indisponível.";
        } else if (nova.zero != tigela.zero || nova.capacidade_g != tigela.capacidade_g){
            if (memoria_tigela->putBytes("tigela", &nova, sizeof(nova)) == sizeof(nova)){
                tigela = nova;
                pote.zero = nova.zero;
                pote.leu = false;
            } else {
                erro = "Não foi possível salvar a configuração.";
            }
        }
    }
    capacidade = 0;
    responder_pedido_tigela(erro);
}

void iniciar_tigela(Preferences *memoria){
    memoria_tigela = memoria;
    if (memoria_tigela){
        carregar_tigela();
    }
    iniciar_balanca(&pote, POTE_DT, POTE_SCK, tigela.zero, FATOR_POTE);
}

bool atualizar_tigela(){
    return atualizar_balanca(&pote);
}

int capacidade_tigela(){
    return tigela.capacidade_g;
}

float peso_tigela(){
    return pote.gramas;
}

long leitura_bruta_tigela(){
    return pote.bruto;
}

bool tigela_tem_leitura(unsigned long agora){
    return balanca_tem_leitura(&pote, agora);
}
