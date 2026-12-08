#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "./include/http.h"

#define HTTP_TIMEOUT_MS 5000

static String endereco_base;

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
    return true;
}

static int fazer_requisicao(const char *metodo, const char *caminho, const char *json, String *resposta){
    if (endereco_base.isEmpty() || caminho == nullptr || caminho[0] != '/'){
        return HTTP_ERRO_ARGUMENTO;
    }

    if (WiFi.status() != WL_CONNECTED){
        return HTTPC_ERROR_NOT_CONNECTED;
    }

    WiFiClientSecure cliente;
    cliente.setInsecure();

    HTTPClient http;
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(cliente, endereco_base + caminho)){
        return HTTP_ERRO_ARGUMENTO;
    }

    int status;
    if (json != nullptr){
        http.addHeader("Content-Type", "application/json");
        status = http.sendRequest(metodo, json);
    } else {
        status = http.GET();
        if (status >= 200 && status < 300){
            StreamString corpo;
            int leitura = http.writeToStream(&corpo);
            if (leitura < 0){
                status = leitura;
            } else {
                *resposta = corpo;
            }
        }
    }

    http.end();
    return status;
}

int http_get(const char *caminho, String *resposta){
    if (resposta == nullptr){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("GET", caminho, nullptr, resposta);
}

int http_put(const char *caminho, const char *json){
    if (json == nullptr || json[0] == '\0'){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("PUT", caminho, json, nullptr);
}

int http_post(const char *caminho, const char *json){
    if (json == nullptr || json[0] == '\0'){
        return HTTP_ERRO_ARGUMENTO;
    }

    return fazer_requisicao("POST", caminho, json, nullptr);
}
