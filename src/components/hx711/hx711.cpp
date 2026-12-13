#include <Arduino.h>
#include "./include/hx711.h"

#define HX711_LIMITE_LEITURA_MS 1200UL
#define HX711_VARIACAO_TARA_G 5.0f

void iniciar_balanca(Balanca *balanca, int pin_dt, int pin_sck, long zero, float fator){
    balanca->zero = zero;
    balanca->fator = fator;
    balanca->bruto = 0;
    balanca->gramas = 0;
    balanca->leu = false;

    balanca->sensor.begin(pin_dt, pin_sck);
    pinMode(pin_dt, INPUT_PULLUP);
}

bool atualizar_balanca(Balanca *balanca){
    if (!balanca->sensor.is_ready()){
        return false;
    }

    balanca->bruto = balanca->sensor.read();
    if (balanca->fator != 0.0f){
        float peso = (balanca->bruto - (float)balanca->zero) / balanca->fator;
        balanca->gramas = max(0.0f, peso);
    }
    balanca->ultima_leitura = millis();
    balanca->leu = true;
    return true;
}

bool balanca_tem_leitura(const Balanca *balanca, unsigned long agora){
    return balanca->leu && agora - balanca->ultima_leitura <= HX711_LIMITE_LEITURA_MS;
}

HX711 balanca;

void hx711_init(int pin_dt, int pin_sck){
    balanca.begin(pin_dt, pin_sck);
    balanca.set_scale(1.0f);
    tarar_balanca();
}

void pegar_leitura_bruta(long *leitura){
    *leitura = balanca.read_average(HX711_AMOSTRAS);
}

void tarar_balanca(){
    balanca.tare(HX711_AMOSTRAS);
}

bool tarar_balanca(const long leituras[], float fator, long *zero){
    long menor = leituras[0];
    long maior = menor;
    long soma = 0;
    for (int i = 0; i < HX711_AMOSTRAS; i++){
        menor = min(menor, leituras[i]);
        maior = max(maior, leituras[i]);
        soma += leituras[i];
    }
    if (menor <= -8388608L || maior >= 8388607L || (menor == 0 && maior == 0) || fator == 0 ||
        maior - menor > fabsf(fator) * HX711_VARIACAO_TARA_G){
        return false;
    }
    *zero = soma / HX711_AMOSTRAS;
    return true;
}

void calibrar_balanca(float peso_conhecido){
    if (peso_conhecido <= 0){
        return;
    }

    float fator = balanca.get_value(HX711_AMOSTRAS) / peso_conhecido;
    definir_fator_calibracao(fator);
}

void definir_fator_calibracao(float fator){
    if (fator == 0){
        return;
    }

    balanca.set_scale(fator);
}

float pegar_fator_calibracao(){
    return balanca.get_scale();
}

void pegar_peso(float *peso){
    *peso = balanca.get_units(HX711_AMOSTRAS);
}
