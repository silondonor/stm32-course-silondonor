/*
 * ds18b20.h — sensor de temperatura del baño DS18B20 por 1-Wire (PA4)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _DS18B20_H_            /* Evita incluir el archivo dos veces */
#define _DS18B20_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t */

void    ds18b20_Init(void);            /* PA4 en colector abierto y TIM11 como reloj de us */
void    ds18b20_Task(void);            /* Mide cada segundo sin esperar (va en el loop) */
bool    ds18b20_IsStarted(void);       /* true si la etapa arranco el sensor */
bool    ds18b20_IsOk(void);            /* true si la ultima medida es buena y reciente */
int32_t ds18b20_GetTempX10(void);      /* Temperatura del baño en decimas de grado */

#endif /* _DS18B20_H_ */
