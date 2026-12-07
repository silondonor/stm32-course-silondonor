/*
 * heartbeat.h — LED de estado (heartbeat) con TIM2
 * Autor: Simon Londoño Restrepo
 */
#ifndef HEARTBEAT_H            // Evita incluir el archivo dos veces
#define HEARTBEAT_H

#include <stdbool.h>           // Para usar bool (true / false)
#include <stdint.h>            // Para usar uint32_t

#define HEARTBEAT_MIN_MS    50U   // Lo mas rapido que puede cambiar el LED (ms)
#define HEARTBEAT_MAX_MS  5000U   // Lo mas lento que puede cambiar el LED (ms)

void     heartbeat_init(uint32_t toggle_ms);       // Configura el LED y el TIM2
bool     heartbeat_set_period(uint32_t toggle_ms); // Cambia la velocidad del LED (la usa el comando "blink")
uint32_t heartbeat_get_period(void);               // Devuelve la velocidad actual del LED

#endif
