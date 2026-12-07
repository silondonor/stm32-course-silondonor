/*
 * i2c1.h — bus I2C1 (PB6 = SCL, PB7 = SDA) para la OLED y el acelerometro
 * Autor: Simon Londoño Restrepo
 */
#ifndef _I2C1_H_               // Evita incluir el archivo dos veces
#define _I2C1_H_

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint8_t y uint16_t

void i2c1_Init(void);                                                       // Prepara PB6/PB7 y el I2C1 a 400 kHz
bool i2c1_IsReady(uint8_t address);                                         // true si el dispositivo responde
bool i2c1_Write(uint8_t address, uint8_t reg, const uint8_t *data, uint16_t length);   // Escribe bytes desde un registro
bool i2c1_Read(uint8_t address, uint8_t reg, uint8_t *data, uint16_t length);          // Lee bytes desde un registro

#endif /* _I2C1_H_ */
