#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <cstddef>
#include "./include/oled.h"


#define LARGURA 128
#define ALTURA 64
#define  OLED_RESET -1
#define I2C_ADDRESS 0x3C

Adafruit_SSD1306 display (LARGURA, ALTURA, &Wire, OLED_RESET);


void init_oled(){
    display.begin(SSD1306_SWITCHCAPVCC, I2C_ADDRESS);
    display.setTextWrap(false);
    display.clearDisplay();
}
void print_text(const char *p, int cursor_position_x, int curso_position_y, int text_size, void (*clear_func) ()){
    if (clear_func != NULL){
        clear_func();
    }

    display.setTextSize(text_size);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(cursor_position_x, curso_position_y);
    display.println(p);
    display.display();
}

void clear(){
    display.clearDisplay();
}

void escrever_texto(const char *texto, int x, int y, int tamanho){
    display.setTextSize(tamanho);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(x, y);
    display.print(texto);
}

void escrever_texto_centralizado(const char *texto, int y, int tamanho){
    int largura_texto = strlen(texto) * 6 * tamanho;
    int x = max(2, (LARGURA - largura_texto) / 2);
    escrever_texto(texto, x, y, tamanho);
}

void desenhar_linha(int x1, int y1, int x2, int y2){
    display.drawLine(x1, y1, x2, y2, SSD1306_WHITE);
}

void desenhar_retangulo(int x, int y, int largura, int altura, bool preenchido){
    if (preenchido){
        display.fillRect(x, y, largura, altura, SSD1306_WHITE);
    } else {
        display.drawRect(x, y, largura, altura, SSD1306_WHITE);
    }
}

void atualizar_display(){
    display.display();
}
