/*
 * heater.h — control de temperatura del baño (calefactor en PA6 + DS18B20)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _HEATER_H_             /* Evita incluir el archivo dos veces */
#define _HEATER_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t y uint32_t */

#define HEATER_MAX_C   60      /* Temperatura maxima del baño (C) */

void        heater_Init(void);                 /* PWM en 0 % y calefactor apagado */
void        heater_Task(void);                 /* Control PI cada segundo (va en el loop) */
bool        heater_IsStarted(void);            /* true si la etapa arranco el calefactor */
bool        heater_SetTarget(int32_t celsius); /* Objetivo en C (0 = apagado); false si esta fuera de rango */
int32_t     heater_GetTarget(void);            /* Objetivo actual en C (0 = apagado) */
uint32_t    heater_GetDuty(void);              /* Potencia actual en % */
bool        heater_IsAtTarget(void);           /* true si el baño esta a +-1 C del objetivo */
bool        heater_SetMaxDuty(int32_t percent); /* Tope de potencia (10 a 60 %); false si esta fuera de rango */
int32_t     heater_GetMaxDuty(void);           /* Tope de potencia actual en % */
const char *heater_GetStateText(void);         /* "off", "heating", "sensor error" u "overtemp" */

#endif /* _HEATER_H_ */
