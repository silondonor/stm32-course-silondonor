/*
 * rgb.h — LED RGB con PWM (TIM3) y respiro con DMA en modo burst
 * Autor: Simon Londoño Restrepo
 */
#ifndef _RGB_H_                // Evita incluir el archivo dos veces
#define _RGB_H_

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint32_t

#define RGB_SPEED_MIN_MS  500U     // Respiracion mas rapida: 0,5 s
#define RGB_SPEED_MAX_MS  8000U    // Respiracion mas lenta: 8 s

// Colores del LED RGB
typedef enum {
    RGB_RED,                   // Rojo   (PA7, TIM3 CH2)
    RGB_GREEN,                 // Verde  (PA6, TIM3 CH1)
    RGB_BLUE                   // Azul   (PC9, TIM3 CH4)
} rgb_color_t;

void rgb_Init(void);                                           // Prepara TIM3, los 3 pines y el DMA; arranca apagado
bool rgb_SetColor(uint32_t red, uint32_t green, uint32_t blue); // Escoge el color, cada uno de 0 a 100 %
bool rgb_BreathOn(void);                                       // El color escogido empieza a respirar (DMA)
void rgb_BreathOff(void);                                      // Deja de respirar: queda el color fijo
bool rgb_SetSpeed(uint32_t breath_ms);                         // Cuanto dura una respiracion (500 a 8000 ms)
bool rgb_IsBreathing(void);                                    // true si esta respirando
uint32_t rgb_GetPercent(rgb_color_t color);                    // % de un color
uint32_t rgb_GetSpeed(void);                                   // Duracion de una respiracion en ms

#endif /* _RGB_H_ */
