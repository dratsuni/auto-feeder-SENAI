#include <Arduino.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "include/gerenciador_comedouro.h"
#include "include/paginas_comedouro.h"
#include "../wifi/include/wifi.h"
#include "../../hx711/include/tigela.h"
#include "../../oled/include/config_tela.h"

#define NOME_PORTAL "Comedouro"
#define TEMPO_CONEXAO_S 15
#define TEMPO_PORTAL_S 180
#define INTERVALO_RECONEXAO_MS 1000

static bool configurado;
static WiFiManager portal;
static uint32_t tentativa_wifi;
static Preferences memoria;
static int fuso;
static char senha[11];
static bool reutilizar_rede;

static char formulario[sizeof(modelo_fuso) + 10];

static void abrir_portal(WiFiManager *){
    mostrar_configuracao_wifi(senha, 0);
    Serial.println("[Portal] Configuracao iniciada.");
}

static void preparando_conexao(){
    tentativa_wifi = esp_random();
    portal.server->sendHeader("X-Tentativa", String(tentativa_wifi));
    Serial.println("[Portal] Formulario Wi-Fi recebido. Aguardando conexao.");
}

static void resultado_wifi(){
    portal.server->sendHeader("Cache-Control", "no-store");
    portal.server->sendHeader("X-Tentativa", String(tentativa_wifi));
    bool conectado = portal.getLastConxResult() == WL_CONNECTED;
    portal.server->send(200, "text/plain", conectado ? "conectado" : "falha");
}

static int ler_fuso(){
    String valor = portal.server->arg("fuso");
    if (valor.length() != 1 || valor[0] < '2' || valor[0] > '5') return 0;
    return valor[0] - '0';
}

static void salvar_fuso(){
    int novo = ler_fuso();
    if (!novo){
        Serial.println("[Portal] Fuso horario ausente ou invalido.");
        return;
    }
    if (fuso == novo){
        Serial.println("[Portal] Fuso horario mantido.");
        return;
    }
    if (!memoria.putUChar("utc", novo)){
        Serial.println("[Portal] Falha ao salvar o fuso horario.");
        return;
    }
    fuso = novo;
    Serial.println("[Portal] Fuso horario salvo.");
}

static void pagina_tigela(){
    int capacidade_atual = capacidade_tigela();
    String html = inicio_tigela;
    if (!capacidade_atual){
        html += reutilizar_rede ? aviso_rede_salva : etapa_tigela;
    }
    html += campo_capacidade;
    html += CAPACIDADE_MAX_G;
    html += "\" value=\"";
    if (capacidade_atual) html += capacidade_atual;
    html += "\"></label>";
    if (reutilizar_rede && !fuso){
        html += formulario;
        html += script_comum;
    }
    html += instrucoes_tigela;
    html += capacidade_atual ? botao_salvar_tigela : botao_continuar;
    html += "</html>";
    portal.server->sendHeader("Cache-Control", "no-store");
    portal.server->send(200, "text/html; charset=utf-8", html);
}

static void etapa_wifi(){
    portal.server->sendHeader("Location", "/wifi?etapa=2");
    portal.server->send(303);
}

static int ler_capacidade(){
    String valor = portal.server->arg("gramas");
    if (!valor.length() || valor.length() > 4) return 0;

    const char *texto = valor.c_str();
    if (strspn(texto, "0123456789") != valor.length()) return 0;
    return atoi(texto);
}

static void salvar_tigela(){
    bool primeiro_cadastro = !capacidade_tigela();
    const char *erro;
    if (reutilizar_rede && !fuso && !ler_fuso()){
        erro = "Selecione o fuso horário.";
    } else {
        erro = configurar_tigela(ler_capacidade());
    }

    if (primeiro_cadastro && !erro){
        if (reutilizar_rede){
            if (!fuso) salvar_fuso();
            if (fuso){
                Serial.println("[Portal] Tigela salva. Retomando rede salva.");
                portal.server->send(200, "text/plain; charset=utf-8", "Tigela salva. Conectando ao Wi-Fi salvo.");
            } else {
                portal.server->send(500, "text/plain; charset=utf-8", "Tigela salva. Falha ao salvar o fuso. Reconecte-se ao portal.");
            }
            portal.stopConfigPortal();
        } else {
            Serial.println("[Portal] Tigela salva. Aguardando configuracao do Wi-Fi.");
            etapa_wifi();
        }
        return;
    }

    String html = inicio_resposta;
    html += erro ? erro : "Balança zerada e capacidade salva.";
    html += link_tigela;
    if (!primeiro_cadastro) html += link_menu;
    portal.server->send(erro ? 400 : 200, "text/html; charset=utf-8", html);
}

static bool falta_tigela(WebServer &){
    return !capacidade_tigela();
}

static void voltar_inicio(){
    Serial.println("[Portal] Acesso a /exit redirecionado para o inicio.");
    portal.server->sendHeader("Cache-Control", "no-store");
    portal.server->sendHeader("Location", "/");
    portal.server->send(303);
}

static void sair_portal(){
    Serial.println("[Portal] Saida solicitada pelo botao Sair.");
    portal.server->sendHeader("Cache-Control", "no-store");
    portal.server->send(200, "text/plain; charset=utf-8", "Encerrando configuração.");
    portal.stopConfigPortal();
}

static void registrar_rotas(){
    tentativa_wifi = 0;
    portal.server->on("/resultado-wifi", HTTP_GET, resultado_wifi);
    portal.server->on("/exit", HTTP_ANY, voltar_inicio);
    portal.server->on("/tigela", HTTP_GET, pagina_tigela);
    portal.server->on("/tigela", HTTP_POST, salvar_tigela);
    if (!capacidade_tigela()){
        portal.server->on("/", pagina_tigela).setFilter(falta_tigela);
        portal.server->on("/wifi", pagina_tigela).setFilter(falta_tigela);
        portal.server->on("/0wifi", pagina_tigela).setFilter(falta_tigela);
        portal.server->on("/wifisave", pagina_tigela).setFilter(falta_tigela);
    }
    if (!fuso) portal.server->on("/", HTTP_GET, etapa_wifi);
}

static void registrar_rotas_troca(){
    registrar_rotas();
    portal.server->on("/sair", HTTP_POST, sair_portal);
}

static bool configurar_rede(bool troca){
    int capacidade_atual = capacidade_tigela();
    portal.setCustomMenuHTML(troca ? BOTAO_TIGELA BOTAO_SAIR : BOTAO_TIGELA);
    portal.setWebServerCallback(troca ? registrar_rotas_troca : registrar_rotas);
    portal.setConfigPortalTimeout(fuso && capacidade_atual ? TEMPO_PORTAL_S : 0);
    snprintf(senha, sizeof(senha), "%08lX%02lX", (unsigned long)esp_random(),
             (unsigned long)(esp_random() & 255));

    reutilizar_rede = !capacidade_atual && portal.getWiFiIsSaved();
    if (!troca && fuso && capacidade_atual) return portal.autoConnect(NOME_PORTAL, senha);

    String rede_anterior, senha_anterior;
    if (troca){
        rede_anterior = portal.getWiFiSSID();
        senha_anterior = portal.getWiFiPass();
        WiFi.disconnect();
    }

    bool conectado = portal.startConfigPortal(NOME_PORTAL, senha);
    if (!conectado && troca && rede_anterior.length()){
        Serial.println("[Portal] Tentando reconectar a rede anterior.");
        WiFi.begin(rede_anterior, senha_anterior);
    }
    return conectado;
}

static bool abrir_memoria_fuso(){
    if (!memoria.begin("wifi_fuso", false)){
        Serial.println("[Portal] Falha ao abrir a memoria do fuso.");
        return false;
    }
    fuso = memoria.getUChar("utc", 0);
    if (fuso < 2 || fuso > 5) fuso = 0;
    return true;
}

static void configurar_comedouro(bool troca){
    static const char *const fusos[] = {"FNT2", "BRT3", "AMT4", "ACT5"};
    static bool memoria_aberta = false;

    configurado = false;
    while (true){
        if (!memoria_aberta) memoria_aberta = abrir_memoria_fuso();
        snprintf(formulario, sizeof(formulario), modelo_fuso,
                 fuso == 2 ? " selected" : "", fuso == 3 ? " selected" : "",
                 fuso == 4 ? " selected" : "", fuso == 5 ? " selected" : "");
        bool conectado = configurar_rede(troca);
        if (conectado && fuso && capacidade_tigela()){
            configTzTime(fusos[fuso - 2], "pool.ntp.org", "time.google.com");
            Serial.println("[Portal] Wi-Fi conectado e fuso definido.");
            break;
        }
        if (troca) break;
        Serial.println("[Portal] Configuracao incompleta. Tentando novamente.");
        delay(INTERVALO_RECONEXAO_MS);
    }
    configurado = true;
}

void iniciar_gerenciador_comedouro(){
    const char *menu[] = {"wifi", "custom"};
    static WiFiManagerParameter campo_fuso(formulario);
    static WiFiManagerParameter codigo_wifi(script_wifi);

    registrar_eventos_wifi();
    WiFi.mode(WIFI_STA);
    portal.setTitle(NOME_PORTAL);
    portal.setDebugOutput(false);
    portal.setConnectTimeout(TEMPO_CONEXAO_S);
    portal.setCustomHeadElement(script_comum);
    portal.setMenu(menu, 2);
    portal.addParameter(&campo_fuso);
    portal.addParameter(&codigo_wifi);
    portal.setAPCallback(abrir_portal);
    portal.setPreSaveConfigCallback(preparando_conexao);
    portal.setSaveConfigCallback(salvar_fuso);
    configurar_comedouro(false);
}

void trocar_wifi(){
    configurar_comedouro(true);
}

bool wifi_configurado(){
    return configurado;
}
