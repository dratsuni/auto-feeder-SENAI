#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "./include/http.h"

#define HTTP_TIMEOUT_MS 5000

static String endereco_base;
static WiFiClientSecure cliente;
static HTTPClient http;
static portMUX_TYPE trava = portMUX_INITIALIZER_UNLOCKED;
static unsigned long ultimo_sucesso;
static bool recebeu_resposta;

bool http_init(const char *url_base){
    String endereco = url_base;
    endereco.trim();
    if (endereco.endsWith("/")){
        endereco.remove(endereco.length() - 1);
    }

    if (!endereco.startsWith("https://") || endereco.length() <= 8){
        return false;
    }

    endereco_base = endereco;
    cliente.setInsecure();
    cliente.setHandshakeTimeout(HTTP_TIMEOUT_MS / 1000);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(true);
    return true;
}

void http_desconectar(){
    cliente.stop();
    portENTER_CRITICAL(&trava);
    recebeu_resposta = false;
    portEXIT_CRITICAL(&trava);
}

bool http_online(unsigned long limite_ms){
    portENTER_CRITICAL(&trava);
    bool recebeu = recebeu_resposta;
    unsigned long ultimo = ultimo_sucesso;
    portEXIT_CRITICAL(&trava);
    return recebeu && millis() - ultimo < limite_ms;
}

static int fazer_requisicao(const char *metodo, const char *caminho, const char *json,
                            String *resposta, String *etag){
    if (endereco_base.isEmpty() || caminho == nullptr || caminho[0] != '/'){
        return HTTP_ERRO_ARGUMENTO;
    }

    if (WiFi.status() != WL_CONNECTED){
        return HTTPC_ERROR_NOT_CONNECTED;
    }

    unsigned long inicio = millis();
    if (!http.begin(cliente, endereco_base + caminho)){
        return HTTP_ERRO_ARGUMENTO;
    }

    int status;
    if (json != nullptr){
        http.addHeader("Content-Type", "application/json");
        status = http.sendRequest(metodo, json);
    } else {
        if (etag){
            const char *cabecalhos[] = {"ETag"};
            http.collectHeaders(cabecalhos, 1);
            http.addHeader("X-Firebase-ETag", "true");
        }
        status = http.GET();
        if (etag && status == 200){
            *etag = http.header("ETag");
        }
    }

    if (status >= 200 && status < 300 && status != 204 && http.getSize() != 0){
        StreamString corpo;
        int leitura = http.writeToStream(&corpo);
        if (leitura < 0){
            status = leitura;
        } else if (resposta != nullptr){
            *resposta = corpo;
        }
    }

    http.end();
    if (status >= 200 && status < 300){
        unsigned long agora = millis();
        portENTER_CRITICAL(&trava);
        ultimo_sucesso = agora;
        recebeu_resposta = true;
        portEXIT_CRITICAL(&trava);
    } else {
        cliente.stop();
    }
    Serial.printf("[HTTP] %s %s: %d | %lu ms\n", metodo, caminho, status, millis() - inicio);
    return status;
}

int http_get(const char *caminho, String *resposta, String *etag){
    if (resposta == nullptr){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("GET", caminho, nullptr, resposta, etag);
}

int http_put(const char *caminho, const char *json){
    if (json == nullptr || json[0] == '\0'){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("PUT", caminho, json, nullptr, nullptr);
}

int http_post(const char *caminho, const char *json){
    if (json == nullptr || json[0] == '\0'){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("POST", caminho, json, nullptr, nullptr);
}
