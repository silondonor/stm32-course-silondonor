/*
 * aht20.h — sensor de ambiente AHT20 (temperatura y humedad) por I2C1
 * Autor: Simon Londoño Restrepo
 */
#ifndef _AHT20_H_              /* Evita incluir el archivo dos veces */
#define _AHT20_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t y uint32_t */

void     aht20_Init(void);         /* Arranca la maquina de estados (el I2C1 ya debe estar listo) */
void     aht20_Task(void);         /* Mide cada segundo sin esperar (va en el loop) */
bool     aht20_IsStarted(void);    /* true si la etapa arranco el sensor */
bool     aht20_IsOk(void);         /* false si el sensor no contesto */
bool     aht20_HasData(void);      /* true cuando ya hay una medida */
int32_t  aht20_GetTempX10(void);   /* Temperatura en decimas de grado */
uint32_t aht20_GetHumX10(void);    /* Humedad en decimas de % */

#endif /* _AHT20_H_ */
