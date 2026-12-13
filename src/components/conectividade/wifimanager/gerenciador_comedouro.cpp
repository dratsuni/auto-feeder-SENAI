#include <Arduino.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <freertos/queue.h>
#include <time.h>
#include "include/gerenciador_comedouro.h"
#include "../wifi/include/wifi.h"

#define BOTAO_TIGELA "<form action='/tigela'><button>Configurar tigela</button></form><br>"
#define BOTAO_SAIR "<form method='post' action='/sair'><button>Sair</button></form><br>"

enum EstadoWifi { WIFI_CONECTANDO, WIFI_CONFIGURANDO, WIFI_PRONTO };

static EstadoWifi estado = WIFI_CONECTANDO;
static portMUX_TYPE trava = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t tarefa_wifi;
static WiFiManager portal;
static Preferences memoria;
static int fuso;
static char senha[11];
static int capacidade_atual;
static bool reutilizar_rede;
static QueueHandle_t pedidos_tigela;
static QueueHandle_t respostas_tigela;

static const char modelo_fuso[] = R"HTML(
<label for="fuso">Fuso horário do comedouro</label>
<select name="fuso" id="fuso" required>
    <option value="">Selecione o fuso</option>
    <option value="2"%s>Fernando de Noronha (UTC-2)</option>
    <option value="3"%s>Brasília / Bahia (UTC-3)</option>
    <option value="4"%s>Manaus / Cuiabá (UTC-4)</option>
    <option value="5"%s>Acre / Eirunepé (UTC-5)</option>
</select>
)HTML";
static char formulario[sizeof(modelo_fuso) + 10];

static const char pagina[] = R"HTML(
<script>
document.addEventListener('DOMContentLoaded', function () {
    const botao = document.querySelector('form[action="/wifi"] button');
    if (botao) botao.textContent = 'Configurar Wi-Fi';
    const lista = document.getElementById('fuso');
    if (!lista) return;

    if (document.querySelector('label[for=s]')) {
        document.querySelector('label[for=s]').textContent = 'Rede Wi-Fi';
        document.querySelector('label[for=p]').textContent = 'Senha';
        document.querySelector('label[for=showpass]').textContent = 'Mostrar senha';
        const etapa = location.search === '?etapa=2';
        if (etapa) {
            document.querySelector('.wrap').insertAdjacentHTML(
                'afterbegin',
                '<p style="font:1.1em sans-serif">Etapa 2 de 2</p>' +
                '<h2>Configurar Wi-Fi</h2>'
            );
        }
        lista.form.querySelector('button').textContent = etapa ? 'Conectar e concluir' : 'Conectar';
    }

    const fusos = {
        Noronha: 2, Araguaina: 3, Bahia: 3, Belem: 3, Fortaleza: 3,
        Maceio: 3, Recife: 3, Santarem: 3, Sao_Paulo: 3, Boa_Vista: 4,
        Campo_Grande: 4, Cuiaba: 4, Manaus: 4, Porto_Velho: 4,
        Eirunepe: 5, Rio_Branco: 5
    };
    const zona = window.Intl && Intl.DateTimeFormat().resolvedOptions().timeZone;
    if (zona && zona.startsWith('America/') && fusos[zona.slice(8)]) {
        lista.value = fusos[zona.slice(8)];
    }
});
</script>
)HTML";

static void definir_estado(EstadoWifi novo){
    portENTER_CRITICAL(&trava);
    estado = novo;
    portEXIT_CRITICAL(&trava);
}

static EstadoWifi estado_wifi(){
    portENTER_CRITICAL(&trava);
    EstadoWifi atual = estado;
    portEXIT_CRITICAL(&trava);
    return atual;
}

static void abrir_portal(WiFiManager *){
    definir_estado(WIFI_CONFIGURANDO);
    Serial.println("[Portal] Configuracao iniciada.");
}

static void preparando_conexao(){
    Serial.println("[Portal] Formulario Wi-Fi recebido. Aguardando conexao.");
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
    fuso = novo;
    if (!memoria.putUChar("utc", fuso)){
        Serial.println("[Portal] Falha ao salvar o fuso horario.");
    } else {
        Serial.println("[Portal] Fuso horario salvo.");
    }
}

static void pagina_tigela(){
    String html = R"HTML(<!doctype html><html lang="pt-BR"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Configurar tigela</title>
<style>body{font:1.1em sans-serif;max-width:23em;margin:2em auto;padding:0 1em}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:.6em;margin:.5em 0}
button{background:#1fa3ec;color:white;border:0;border-radius:.3em}</style>
)HTML";
    if (!capacidade_atual){
        html += reutilizar_rede ? "<p>Usaremos a rede Wi-Fi salva.</p>" : "<p>Etapa 1 de 2</p>";
    }
    html += R"HTML(<h2>Configurar tigela</h2>
<form method="post" action="/tigela">
<label>Capacidade de ração (g)
<input name="gramas" type="number" inputmode="numeric" required min="1" max=")HTML";
    html += CAPACIDADE_MAX_G;
    html += "\" value=\"";
    if (capacidade_atual) html += capacidade_atual;
    html += "\"></label>";
    if (reutilizar_rede && !fuso){
        html += formulario;
        html += pagina;
    }
    html += "<p>Coloque a tigela vazia na balança. Deixe-a parada até a confirmação.</p>";
    if (capacidade_atual){
        html += "<button>Zerar balança e salvar</button></form><p><a href='/'>Voltar</a></p>";
    } else {
        html += "<button>Zerar e continuar</button></form>";
    }
    html += "</html>";
    portal.server->sendHeader("Cache-Control", "no-store");
    portal.server->send(200, "text/html; charset=utf-8", html);
}

static void etapa_wifi(){
    portal.server->sendHeader("Location", "/wifi?etapa=2");
    portal.server->send(303);
}

static void salvar_tigela(){
    bool primeiro_cadastro = !capacidade_atual;
    String valor = portal.server->arg("gramas");
    int capacidade = 0;
    if (valor.length() <= 4){
        for (unsigned int i = 0; i < valor.length(); i++){
            if (valor[i] < '0' || valor[i] > '9'){
                capacidade = 0;
                break;
            }
            capacidade = capacidade * 10 + valor[i] - '0';
        }
    }

    const char *erro = "Informe uma capacidade válida em gramas.";
    if (reutilizar_rede && !fuso && !ler_fuso()){
        erro = "Selecione o fuso horário.";
    } else if (capacidade > 0 && capacidade <= CAPACIDADE_MAX_G){
        xQueueOverwrite(pedidos_tigela, &capacidade);
        xQueueReceive(respostas_tigela, &erro, portMAX_DELAY);
        if (!erro) capacidade_atual = capacidade;
    }

    if (primeiro_cadastro && !erro){
        if (reutilizar_rede){
            if (!fuso) salvar_fuso();
            Serial.println("[Portal] Tigela salva. Retomando rede salva.");
            portal.server->send(200, "text/plain; charset=utf-8", "Tigela salva. Conectando ao Wi-Fi salvo.");
            portal.stopConfigPortal();
        } else {
            Serial.println("[Portal] Tigela salva. Aguardando configuracao do Wi-Fi.");
            etapa_wifi();
        }
        return;
    }

    String html = "<meta name='viewport' content='width=device-width,initial-scale=1'><h2>";
    html += erro ? erro : "Balança zerada e capacidade salva.";
    html += "</h2><a href='/tigela'>Configurar tigela</a>";
    if (!primeiro_cadastro) html += " · <a href='/'>Voltar ao menu</a>";
    portal.server->send(erro ? 400 : 200, "text/html; charset=utf-8", html);
}

static bool falta_tigela(WebServer &){
    return !capacidade_atual;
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
    portal.server->on("/exit", HTTP_ANY, voltar_inicio);
    portal.server->on("/tigela", HTTP_GET, pagina_tigela);
    portal.server->on("/tigela", HTTP_POST, salvar_tigela);
    if (!capacidade_atual){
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
    portal.setCustomMenuHTML(troca ? BOTAO_TIGELA BOTAO_SAIR : BOTAO_TIGELA);
    portal.setWebServerCallback(troca ? registrar_rotas_troca : registrar_rotas);
    portal.setConfigPortalTimeout(fuso && capacidade_atual ? 180 : 0);
    snprintf(senha, sizeof(senha), "%08lX%02lX", (unsigned long)esp_random(),
             (unsigned long)(esp_random() & 255));

    reutilizar_rede = !capacidade_atual && portal.getWiFiIsSaved();
    if (!troca && fuso && capacidade_atual) return portal.autoConnect("Comedouro", senha);

    String rede_anterior, senha_anterior;
    if (troca){
        rede_anterior = portal.getWiFiSSID();
        senha_anterior = portal.getWiFiPass();
        WiFi.disconnect();
    }

    bool conectado = portal.startConfigPortal("Comedouro", senha);
    if (!conectado && troca && rede_anterior.length()){
        Serial.println("[Portal] Tentando reconectar a rede anterior.");
        WiFi.begin(rede_anterior, senha_anterior);
    }
    return conectado;
}

static void task_wifi(void *){
    const char *menu[] = {"wifi", "custom"};
    static const char *const fusos[] = {"FNT2", "BRT3", "AMT4", "ACT5"};
    static WiFiManagerParameter campo_fuso(formulario);
    bool troca = false;

    memoria.begin("wifi_fuso", false);
    fuso = memoria.getUChar("utc", 0);
    if (fuso < 2 || fuso > 5) fuso = 0;

    registrar_eventos_wifi();
    WiFi.mode(WIFI_STA);
    portal.setTitle("Comedouro");
    portal.setDebugOutput(false);
    portal.setConnectTimeout(15);
    portal.setCustomHeadElement(pagina);
    portal.setMenu(menu, 2);
    portal.addParameter(&campo_fuso);
    portal.setAPCallback(abrir_portal);
    portal.setPreSaveConfigCallback(preparando_conexao);
    portal.setSaveConfigCallback(salvar_fuso);

    while (true){
        snprintf(formulario, sizeof(formulario), modelo_fuso,
                 fuso == 2 ? " selected" : "", fuso == 3 ? " selected" : "",
                 fuso == 4 ? " selected" : "", fuso == 5 ? " selected" : "");
        bool conectado = configurar_rede(troca);
        definir_estado(WIFI_CONECTANDO);
        if (conectado && fuso){
            configTzTime(fusos[fuso - 2], "pool.ntp.org", "time.google.com");
            Serial.println("[Portal] Wi-Fi conectado e fuso definido.");
        } else if (!troca){
            Serial.println("[Portal] Configuracao incompleta. Tentando novamente.");
            delay(1000);
            continue;
        }
        definir_estado(WIFI_PRONTO);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        troca = true;
    }
}

bool iniciar_gerenciador_comedouro(int capacidade_g){
    capacidade_atual = capacidade_g;
    pedidos_tigela = xQueueCreate(1, sizeof(int));
    respostas_tigela = xQueueCreate(1, sizeof(const char *));
    if (!pedidos_tigela || !respostas_tigela) return false;
    return xTaskCreate(task_wifi, "WiFi", 8192, NULL, 1, &tarefa_wifi) == pdPASS;
}

bool receber_pedido_tigela(int *capacidade_g){
    return pedidos_tigela && xQueueReceive(pedidos_tigela, capacidade_g, 0) == pdTRUE;
}

void responder_pedido_tigela(const char *erro){
    xQueueOverwrite(respostas_tigela, &erro);
}

void solicitar_configuracao_wifi(){
    if (!tarefa_wifi || !wifi_configurado()) return;
    definir_estado(WIFI_CONECTANDO);
    xTaskNotifyGive(tarefa_wifi);
}

bool wifi_configurado(){
    return estado_wifi() == WIFI_PRONTO;
}

const char *senha_portal_wifi(){
    return estado_wifi() == WIFI_CONFIGURANDO ? senha : NULL;
}
