#pragma once
#define BUFFER_SSID_SIZE 254
#define BUFFER_PASSWORD_SIZE 254



void registrar_eventos_wifi();
unsigned int numero_conexao_wifi();
void conectar_wifi(char *ssid, char *password);



