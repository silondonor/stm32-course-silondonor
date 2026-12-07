/*
 * accel.h — acelerometro ADXL345 por I2C1, con su interrupcion INT1 en PC1
 * Autor: Simon Londoño Restrepo
 */
#ifndef _ACCEL_H_              // Evita incluir el archivo dos veces
#define _ACCEL_H_

#include <stdbool.h>           // Para usar bool
#include <stddef.h>            // Para usar size_t
#include <stdint.h>            // Para usar int32_t y uint32_t

#define ACCEL_SAMPLES   512U   // Datos por eje en una captura
#define ACCEL_RATE_HZ   800U   // Muestreo del ADXL345 (lo mas cercano a 1 kHz)

void accel_Init(void);                                  // Prepara el ADXL345 y la interrupcion en PC1
void accel_Task(void);                                  // Se llama siempre desde app_loop(): lee los datos
bool accel_IsPresent(void);                             // true si el ADXL345 contesta
void accel_GetMg(int32_t *x, int32_t *y, int32_t *z);   // Ultima lectura en mg (1000 mg = 1 g)
bool accel_StartCapture(void);                          // Empieza a llenar los 3 arreglos de 512
bool accel_IsCapturing(void);                           // true mientras se captura
bool accel_HasCapture(void);                            // true si ya hay una captura completa
bool accel_TakeCaptureDone(void);                       // true una sola vez cuando termina la captura
uint32_t accel_GetCaptureMs(void);                      // Cuanto duro la ultima captura (ms)
uint32_t accel_GetLost(void);                           // Muestras perdidas (el sensor las sobrescribio)
bool accel_StartDump(void);                             // Empieza a mandar la captura por la UART
bool accel_NextDumpLine(char *text, size_t size);       // Siguiente linea para mandar; false si ya no hay

#endif /* _ACCEL_H_ */
