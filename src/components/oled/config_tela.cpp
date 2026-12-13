#include <Arduino.h>
#include <WiFi.h>
#include "include/config_tela.h"
#include "include/oled.h"
#include "../conectividade/agendamento/include/agendamento.h"
#include "../conectividade/reboot_wifi/include/reboot_wifi.h"
#include "../conectividade/wifimanager/include/gerenciador_comedouro.h"
#include "../http/include/http.h"

#define INTERVALO_TELA_MS 3000UL
#define LIMITE_CONEXAO_MS 15000UL
#define QUANTIDADE_TELAS 4

static void mostrar_proxima_porcao(const char *hora_atual){
    escrever_texto_centralizado("PROXIMA PORCAO", 5, 1);

    bool amanha;
    const horario_porcao_t *porcao = buscar_proxima_porcao(hora_atual, &amanha);
    if (!porcao){
        escrever_texto_centralizado("Sem", 24, 2);
        escrever_texto_centralizado("horarios", 45, 2);
        return;
    }

    char texto[16];
    escrever_texto_centralizado(porcao->hora, 24, 2);
    snprintf(texto, sizeof(texto), "%u g", (unsigned)porcao->gramas);
    escrever_texto(texto, 8, 46, 2);
    escrever_texto(amanha ? "Amanha" : "Hoje", 88, 51, 1);
}

static void desenhar_barra(float valor, float limite){
    int preenchimento = valor * 110 / limite;
    preenchimento = constrain(preenchimento, 0, 110);
    desenhar_retangulo(8, 53, 112, 8, false);
    if (preenchimento > 0){
        desenhar_retangulo(9, 54, preenchimento, 6, true);
    }
}

static void mostrar_reservatorio(int ocupacao_reservatorio){
    escrever_texto_centralizado("NIVEL DE RACAO", 5, 1);

    if (ocupacao_reservatorio < 0){
        escrever_texto_centralizado("--%", 24, 3);
        escrever_texto_centralizado("Nivel indisponivel", 51, 1);
        return;
    }

    char texto[8];
    snprintf(texto, sizeof(texto), "%d%%", ocupacao_reservatorio);
    escrever_texto_centralizado(texto, 24, 3);

    desenhar_barra(ocupacao_reservatorio, 100);
}

static void mostrar_tigela(const dados_tela_t *dados){
    escrever_texto_centralizado("PESO DA TIGELA", 5, 1);

    if (!dados->capacidade_tigela){
        escrever_texto_centralizado("Configure a tigela", 25, 1);
        escrever_texto_centralizado("Segure BOOT por 5s", 44, 1);
        return;
    }

    if (!dados->peso_disponivel){
        escrever_texto_centralizado("-- g", 24, 3);
        escrever_texto_centralizado("Peso indisponivel", 51, 1);
        return;
    }

    char texto[12];
    snprintf(texto, sizeof(texto), "%.0f g", dados->peso_tigela);
    escrever_texto_centralizado(texto, 24, 3);

    desenhar_barra(dados->peso_tigela, dados->capacidade_tigela);
}

static void mostrar_status(const char *hora_atual){
    escrever_texto_centralizado("STATUS DO COMEDOURO", 2, 1);
    escrever_texto_centralizado("Hora atual", 13, 1);
    escrever_texto_centralizado(hora_atual ? hora_atual : "--:--", 21, 2);
    escrever_texto_centralizado("Status da conexao", 37, 1);
    const char *status = "Online";
    if (WiFi.status() != WL_CONNECTED){
        status = "Sem Wi-Fi";
    } else if (!http_online(LIMITE_CONEXAO_MS)){
        status = "Sem dados";
    }
    escrever_texto_centralizado(status, 46, 2);
}

static void mostrar_configuracao_wifi(const char *senha, int progresso_wifi){
    clear();
    desenhar_retangulo(0, 0, 128, 64, false);
    escrever_texto_centralizado("CONFIGURAR COMEDOURO", 4, 1);
    desenhar_linha(1, 15, 126, 15);
    if (senha){
        escrever_texto_centralizado("Rede: Comedouro", 20, 1);
        escrever_texto_centralizado("Senha", 31, 1);
        escrever_texto_centralizado(senha, 41, 1);
        escrever_texto_centralizado("Acesse 192.168.4.1", 53, 1);
    } else {
        char texto[12];
        snprintf(texto, sizeof(texto), "%d/%d s", progresso_wifi * TEMPO_BOOT_S / 100, TEMPO_BOOT_S);
        escrever_texto_centralizado("Segure o BOOT", 20, 1);
        escrever_texto_centralizado(texto, 32, 2);
        desenhar_barra(progresso_wifi, 100);
    }
    atualizar_display();
}

void atualizar_oled(const dados_tela_t *dados, unsigned long agora, int progresso_wifi){
    static unsigned long ultima_tela = -INTERVALO_TELA_MS;
    static int tela = 0;
    static bool mostrando_wifi = false;
    static int ultimo_progresso = 0;
    const char *senha = senha_portal_wifi();
    if (senha || progresso_wifi > 0){
        if (mostrando_wifi && ultimo_progresso == progresso_wifi) return;
        mostrar_configuracao_wifi(senha, progresso_wifi);
        mostrando_wifi = true;
        ultimo_progresso = progresso_wifi;
        return;
    }
    if (mostrando_wifi){
        if (ultimo_progresso == 100 && !wifi_configurado()) return;
        mostrando_wifi = false;
        ultimo_progresso = 0;
        ultima_tela = agora - INTERVALO_TELA_MS;
    }
    if (!dados || agora - ultima_tela < INTERVALO_TELA_MS){
        return;
    }

    const char *hora_atual = dados->hora_atual;
    if (tela == 1 && (!hora_atual || !agenda_recebida())){
        tela = 2;
    }
    clear();
    desenhar_retangulo(0, 0, 128, 64, false);
    int divisor = tela == 2 ? 11 : 17;
    desenhar_linha(1, divisor, 126, divisor);

    if (tela == 0){
        mostrar_reservatorio(dados->ocupacao_reservatorio);
    } else if (tela == 1){
        mostrar_proxima_porcao(hora_atual);
    } else if (tela == 2){
        mostrar_status(hora_atual);
    } else {
        mostrar_tigela(dados);
    }

    atualizar_display();
    tela = (tela + 1) % QUANTIDADE_TELAS;
    ultima_tela = agora;
}
