#ifndef OLED_H
#define OLED_H

void init_oled();
void print_text(const char *p, int cursor_position_x, int curso_position_y, int text_size, void (*clear_func) ());
void clear();
void escrever_texto(const char *texto, int x, int y, int tamanho);
void escrever_texto_centralizado(const char *texto, int y, int tamanho);
void desenhar_linha(int x1, int y1, int x2, int y2);
void desenhar_retangulo(int x, int y, int largura, int altura, bool preenchido);
void atualizar_display();

#endif
