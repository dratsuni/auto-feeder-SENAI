#include <Arduino.h>
#include "include/tigela.h"
#include "include/hx711.h"
#include "../pinos/include/pino.h"

#define LIMITE_TARA_MS 2500UL

typedef struct {
    long zero;
    int capacidade_g;
} configuracao_tigela_t;

static configuracao_tigela_t tigela;
static Balanca pote;
static float mediana;
static int amostras_mediana;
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

void reiniciar_leitura_tigela(){
    if (pote.sensor.is_ready()) pote.sensor.read();
    pote.possui_leitura = false;
}

const char *configurar_tigela(int capacidade){
    if (capacidade <= 0 || capacidade > CAPACIDADE_MAX_G){
        return "Informe uma capacidade válida em gramas.";
    }
    if (!memoria_tigela) return "Memória indisponível.";

    long leituras[HX711_AMOSTRAS];
    configuracao_tigela_t nova = {0, capacidade};
    reiniciar_leitura_tigela();
    unsigned long inicio = millis();
    for (int i = 0; i < HX711_AMOSTRAS; i++){
        unsigned long decorrido = millis() - inicio;
        if (decorrido >= LIMITE_TARA_MS ||
            !pote.sensor.wait_ready_timeout(LIMITE_TARA_MS - decorrido, 5)){
            return "Sem sinal da balança. Verifique a conexão do sensor.";
        }
        leituras[i] = pote.sensor.read();
    }

    if (!tarar_balanca(leituras, pote.fator, &nova.zero)){
        return "Leitura instável ou inválida. Deixe a tigela vazia e parada.";
    }
    if (nova.zero == tigela.zero && nova.capacidade_g == tigela.capacidade_g) return nullptr;
    if (memoria_tigela->putBytes("tigela", &nova, sizeof(nova)) != sizeof(nova)){
        return "Não foi possível salvar a configuração.";
    }

    tigela = nova;
    pote.zero = nova.zero;
    return nullptr;
}

void iniciar_tigela(Preferences *memoria){
    memoria_tigela = memoria;
    if (memoria_tigela){
        carregar_tigela();
    }
    iniciar_balanca(&pote, POTE_DT, POTE_SCK, tigela.zero, FATOR_POTE);
}

bool atualizar_tigela(){
    static float penultima;
    static float anterior;
    bool tem_historico = tigela_tem_leitura(millis());
    if (!atualizar_balanca(&pote)) return false;

    if (!tem_historico){
        penultima = anterior = pote.gramas;
        amostras_mediana = 0;
    }
    if (amostras_mediana < 3) amostras_mediana++;
    mediana = constrain(pote.gramas, min(penultima, anterior), max(penultima, anterior));
    penultima = anterior;
    anterior = pote.gramas;
    return true;
}

int capacidade_tigela(){
    return tigela.capacidade_g;
}

bool tigela_cheia_confirmada(){
    return amostras_mediana == 3 && mediana >= capacidade_tigela();
}

float peso_tigela(){
    return max(0.0f, pote.gramas);
}

float peso_tigela_filtrado(){
    return mediana <= TOLERANCIA_ZERO_G ? 0.0f : mediana;
}

float peso_tigela_com_sinal(){
    return pote.gramas;
}

long zero_tigela(){
    return pote.zero;
}

long leitura_bruta_tigela(){
    return pote.bruto;
}

bool tigela_tem_leitura(unsigned long agora){
    return balanca_tem_leitura(&pote, agora);
}
