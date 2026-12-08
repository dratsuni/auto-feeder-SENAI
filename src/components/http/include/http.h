#ifndef HTTP_H
#define HTTP_H

#include <Arduino.h>

#define HTTP_ERRO_ARGUMENTO -100


bool http_init(const char *url_base);


int http_get(const char *caminho, String *resposta);
int http_put(const char *caminho, const char *json);
int http_post(const char *caminho, const char *json);

#endif
