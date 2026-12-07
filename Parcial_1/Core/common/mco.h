/*
 * mco.h — salida de reloj MCO1 en PA8
 * Autor: Simon Londoño Restrepo
 */
#ifndef _MCO_H_                // Evita incluir el archivo dos veces
#define _MCO_H_

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint32_t

#define MCO_DIV_MIN  1U        // Prescaler mas pequeño del MCO1
#define MCO_DIV_MAX  5U        // Prescaler mas grande del MCO1

// Relojes que se pueden sacar por el MCO1
typedef enum {
    MCO_SRC_HSI,               // HSI interno de 16 MHz
    MCO_SRC_LSE,               // Cristal LSE de 32,768 kHz
    MCO_SRC_PLL                // Salida del PLL (100 MHz)
} mco_source_t;

void mco_Init(void);                          // Deja el MCO1 activo en PA8: HSI / 1
bool mco_SetSource(mco_source_t source);      // Cambia el reloj que sale por PA8
bool mco_SetDiv(uint32_t div);                // Cambia el prescaler (1 a 5)
mco_source_t mco_GetSource(void);             // Reloj que esta saliendo
uint32_t mco_GetDiv(void);                    // Prescaler actual
uint32_t mco_GetFreqHz(void);                 // Frecuencia que deberia verse en PA8

#endif /* _MCO_H_ */
