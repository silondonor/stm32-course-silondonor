/*
 * rtc.h — reloj Tiny RTC (DS1307) por I2C2
 * Autor: Simon Londoño Restrepo
 */
#ifndef _RTC_H_                // Evita incluir el archivo dos veces
#define _RTC_H_

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint8_t

// Fecha y hora (todo en numeros normales, no en BCD)
typedef struct {
    uint8_t hours;             // 0 a 23
    uint8_t minutes;           // 0 a 59
    uint8_t seconds;           // 0 a 59
    uint8_t day;               // 1 a 31
    uint8_t month;             // 1 a 12
    uint8_t year;              // 0 a 99 (2000 a 2099)
} rtc_time_t;

void rtc_Init(void);                                                // Prepara I2C2 y el DS1307
void rtc_Task(void);                                                // Se llama siempre desde app_loop(): lee la hora cada 250 ms
bool rtc_IsPresent(void);                                           // true si el DS1307 contesta
void rtc_GetTime(rtc_time_t *time);                                 // Copia la ultima hora leida
bool rtc_SetTime(uint8_t hours, uint8_t minutes, uint8_t seconds);  // Pone la hora
bool rtc_SetDate(uint8_t day, uint8_t month, uint8_t year);         // Pone la fecha
bool rtc_SetAlarm(uint8_t hours, uint8_t minutes, uint8_t seconds); // Programa la alarma
void rtc_ClearAlarm(void);                                          // Quita la alarma
bool rtc_GetAlarm(rtc_time_t *alarm);                               // false si no hay alarma; si hay, la copia
bool rtc_TakeAlarm(void);                                           // true una sola vez cuando la alarma sono

#endif /* _RTC_H_ */
