/*
 * heartbeat.h — LED de estado (heartbeat) con TIM5
 * Autor: Simon Londoño Restrepo
 */
#ifndef _HEARTBEAT_H_            /* Evita incluir el archivo dos veces */
#define _HEARTBEAT_H_

#include <stdbool.h>           /* Para usar bool (true / false) */
#include <stdint.h>            /* Para usar uint32_t */

#define HEARTBEAT_MIN_MS    50U   /* Lo mas rapido que puede cambiar el LED (ms) */
#define HEARTBEAT_MAX_MS  5000U   /* Lo mas lento que puede cambiar el LED (ms) */

void     heartbeat_Init(uint32_t toggle_ms);       /* Configura el LED y el TIM5 */
bool     heartbeat_SetPeriod(uint32_t toggle_ms); /* Cambia la velocidad del LED */
uint32_t heartbeat_GetPeriod(void);               /* Devuelve la velocidad actual del LED */

#endif /* _HEARTBEAT_H_ */
