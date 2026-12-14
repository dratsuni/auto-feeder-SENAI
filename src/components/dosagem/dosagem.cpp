#include <Arduino.h>
#include "include/dosagem.h"
#include "../conectividade/agendamento/include/agendamento.h"
#include "../conectividade/firebase/include/firebase.h"
#include "../conectividade/wifimanager/include/gerenciador_comedouro.h"
#include "../hx711/include/tigela.h"
#include "../pinos/include/pino.h"
#include "../servo/include/servo.h"

#define SERVO_PARADO_US 1500
#define SERVO_GIRO_US 2000
#define MARGEM_REDUCAO_G 10
#define LIMITE_DOSAGEM_MS 15000UL

static bool servo_pronto;
static bool dosando;
static bool dosagem_manual;
static bool giro_lento;
static bool liberar_racao;
static bool liberacao_atendida;
static float peso_inicial_pote;
static int porcao_atual_g;
static unsigned long inicio_dosagem;

static Preferences *memoria_dosagem;
static uint32_t ultimo_horario;

void iniciar_servo_dosagem(){
    servo_pronto = servo_init(PINO_SERVO, SERVO_PARADO_US, SERVO_GIRO_US);
}

void iniciar_dosagem(Preferences *memoria){
    memoria_dosagem = memoria;
    if (memoria_dosagem){
        ultimo_horario = memoria_dosagem->getUInt("ultimo_horario", 0);
    }
}

bool esta_dosando(){
    return dosando;
}

static bool dosagem_configurada(){
    return servo_pronto && capacidade_tigela() > 0 && FATOR_POTE != 0.0f && wifi_configurado();
}

static void parar_dosagem(const char *motivo){
    if (servo_parar()){
        dosando = false;
        dosagem_manual = false;
        Serial.println(motivo);
    }
}

void acompanhar_dosagem(unsigned long agora){
    float liberado = peso_tigela() - peso_inicial_pote;
    float restante = porcao_atual_g - liberado;

    if (!dosagem_manual && !tigela_tem_leitura(agora)){
        parar_dosagem("Dosagem interrompida: falha na balanca.");
    } else if (dosagem_manual ? tigela_cheia_confirmada() : peso_tigela() >= capacidade_tigela()){
        parar_dosagem("Servo parado: limite da tigela atingido.");
    } else if (dosagem_manual && !liberar_racao){
        parar_dosagem("Liberacao cancelada pelo Firebase.");
    } else if (!dosagem_manual && restante <= 0){
        parar_dosagem("Servo parado: porcao atingida.");
    } else if (agora - inicio_dosagem >= LIMITE_DOSAGEM_MS){
        parar_dosagem("Dosagem interrompida: limite de tempo.");
    } else if (!dosagem_manual && !giro_lento && restante <= MARGEM_REDUCAO_G){
        giro_lento = servo_girar(true);
    }
}

static void verificar_liberacao(unsigned long agora){
    if (!liberar_racao || liberacao_atendida || !dosagem_configurada() ||
        !tigela_tem_leitura(agora)){
        return;
    }

    liberacao_atendida = true;
    if (peso_tigela() >= capacidade_tigela()){
        Serial.println("Liberacao ignorada: tigela cheia.");
    } else if (servo_girar(false)){
        inicio_dosagem = agora;
        dosagem_manual = true;
        dosando = true;
        Serial.println("Liberando racao ate o limite da tigela.");
    }
}

static void verificar_horario(time_t horario, const char *hora_atual, unsigned long agora){
    if (!hora_atual || !memoria_dosagem || !dosagem_configurada() || !tigela_tem_leitura(agora)){
        return;
    }

    int gramas = buscar_porcao(hora_atual);
    uint32_t horario_atual = horario / 60;
    if (gramas == 0 || horario_atual <= ultimo_horario){
        return;
    }

    ultimo_horario = horario_atual;
    if (memoria_dosagem->putUInt("ultimo_horario", ultimo_horario) != sizeof(ultimo_horario)){
        Serial.println("Porcao cancelada: erro ao salvar horario.");
        return;
    }

    if (peso_tigela() + gramas > capacidade_tigela()){
        Serial.println("Porcao pulada: sem espaco no pote.");
        return;
    }

    giro_lento = gramas <= MARGEM_REDUCAO_G;
    if (servo_girar(giro_lento)){
        peso_inicial_pote = peso_tigela();
        porcao_atual_g = gramas;
        inicio_dosagem = millis();
        dosagem_manual = false;
        dosando = true;
    }
}

void reiniciar_liberacao_manual(){
    descartar_liberacao_anterior();
    liberar_racao = false;
    liberacao_atendida = true;
}

void atualizar_comando_manual(){
    if (!ler_liberacao(&liberar_racao)) return;

    if (liberar_racao && !dosagem_configurada()){
        liberacao_atendida = true;
    } else if (liberar_racao && !liberacao_atendida){
        Serial.println("Comando recebido: liberar racao.");
    }
    if (!liberar_racao){
        liberacao_atendida = false;
    }
}

void verificar_dosagem(time_t horario, const char *hora_atual, unsigned long agora){
    verificar_liberacao(agora);
    if (!dosando){
        verificar_horario(horario, hora_atual, agora);
    }
}
