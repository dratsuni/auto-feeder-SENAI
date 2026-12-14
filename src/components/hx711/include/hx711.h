#ifndef HX711_H
#define HX711_H

#include <HX711.h>

#define HX711_AMOSTRAS 10

struct Balanca {
    HX711 sensor;
    long zero;
    float fator;
    long bruto;
    float gramas;
    unsigned long ultima_leitura;
    bool possui_leitura;
};

void iniciar_balanca(Balanca *balanca, int pin_dt, int pin_sck, long zero, float fator);
bool atualizar_balanca(Balanca *balanca);
bool balanca_tem_leitura(const Balanca *balanca, unsigned long agora);
bool tarar_balanca(const long leituras[], float fator, long *zero);

void hx711_init(int pin_dt, int pin_sck);
void tarar_balanca();

void calibrar_balanca(float peso_conhecido);
void definir_fator_calibracao(float fator);
float pegar_fator_calibracao();

void pegar_leitura_bruta(long *leitura);
void pegar_peso(float *peso);

#endif
