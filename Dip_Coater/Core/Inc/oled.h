/*
 * oled.h — pantalla OLED 0,96" SSD1306 (128 x 64) por I2C1
 * Autor: Simon Londoño Restrepo
 */
#ifndef _OLED_H_               /* Evita incluir el archivo dos veces */
#define _OLED_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar uint8_t */

#define OLED_WIDTH   128U      /* Puntos a lo ancho */
#define OLED_HEIGHT  64U       /* Puntos a lo alto */
#define OLED_CHAR_W  6U        /* Ancho de una letra (5 puntos + 1 de espacio) */
#define OLED_CHAR_H  8U        /* Alto de una letra (7 puntos + 1 de espacio) */

bool oled_Init(void);                                              /* Prende la pantalla; false si no responde */
bool oled_IsPresent(void);                                         /* true si la pantalla respondio al arrancar */
void oled_Clear(void);                                             /* Borra la imagen en memoria */
void oled_DrawPixel(int32_t x, int32_t y, bool on);                /* Prende o apaga un punto */
void oled_DrawText(int32_t x, int32_t y, const char *text);        /* Escribe texto (x, y = esquina de arriba a la izquierda) */
void oled_DrawTextInverse(int32_t x, int32_t y, const char *text); /* Escribe texto en negativo (fondo prendido) */
void oled_DrawTextBig(int32_t x, int32_t y, const char *text);     /* Escribe texto al doble de tamaño */
void oled_ClearRect(int32_t x, int32_t y, int32_t w, int32_t h);   /* Apaga un rectangulo */
void oled_DrawRect(int32_t x, int32_t y, int32_t w, int32_t h);    /* Dibuja el borde de un rectangulo */
void oled_FillRect(int32_t x, int32_t y, int32_t w, int32_t h);    /* Dibuja un rectangulo lleno */
bool oled_Update(void);
uint32_t oled_GetErrorCount(void);                                 /* Envios que fallaron */
uint32_t oled_GetRecoverCount(void);                               /* Veces que se recupero */                                            /* Manda la imagen a la pantalla por I2C */

#endif /* _OLED_H_ */
