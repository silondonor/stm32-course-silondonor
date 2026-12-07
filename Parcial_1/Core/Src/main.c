/*
 * main.c
 * Autor: Simon Londoño Restrepo
 *
 * DESCRIPCION GENERAL
 * Parcial 1 - Taller V 2026-S2, en la NUCLEO-F411RE, con HAL y sin CubeMX.
 * El micro corre a 100 MHz. Desde el PC (CoolTerm) se le escriben comandos
 * a la placa por el puerto serie (UART con DMA) y ella los ejecuta.
 * Partes: LED de estado, MCO1, RTC (Tiny RTC DS1307), acelerometro ADXL345,
 * LED RGB con respiro y pantalla OLED.
 * El trabajo del loop (UART, comandos, reloj, acelerometro, OLED) esta en
 * Core/common/app.c.
 *
 * HARDWARE
 * - NUCLEO-F411RE: HSI de 16 MHz + PLL = 100 MHz (APB1 a 50 MHz, APB2 a 100 MHz).
 * - USART2 (PA2/PA3) va por el ST-LINK al PC como /dev/ttyACM0.
 *
 * PINES Y TIMERS
 * - PH1: LED2 verde de la placa adaptadora, heartbeat (muestra que el micro esta vivo).
 *   PH1 queda libre porque no se usa cristal HSE (el reloj sale del HSI).
 * - TIM2: interrupcion cada 250 ms para el heartbeat.
 * - TIM3 + DMA1 Stream2: LED RGB catodo comun, verde = PA6 (CH1), rojo = PA7 (CH2),
 *   azul = PC9 (CH4). El respiro lo hace el DMA copiando una tabla al CCR.
 * - PA8 (D7): MCO1, saca el HSI, el LSE o el PLL dividido entre 1 y 5.
 * - Cristal LSE (X2, 32,768 kHz): prendido en system.c para el MCO1.
 * - I2C1: PB6 = SCL (D10), PB7 = SDA, a 400 kHz. OLED SSD1306 128x64 en 0x3C y
 *   acelerometro ADXL345 (GY-291) en 0x53 (CS a 3V3, SDO a GND).
 * - PC1 (A4): INT1 del ADXL345, interrupcion EXTI1 en cada dato nuevo (800 Hz).
 * - I2C2: PB10 = SCL (D6), PB9 = SDA (D14), a 100 kHz. Tiny RTC (DS1307, 5 V) en 0x68.
 *
 * FUNCIONAMIENTO POR PARTES
 * 1. main() prepara HAL, el reloj, el heartbeat, el MCO1, el LED RGB, el I2C1, el RTC,
 *    el acelerometro y la OLED.
 * 2. Llama a app_init() una vez y a app_loop() siempre (estan en app.c).
 * 3. El LED parpadea solo, desde la interrupcion de TIM2 (heartbeat.c).
 */

//include: librerias que se van a usar
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "system.h"            // Para SystemClock_Config() y Error_Handler()
#include "heartbeat.h"         // Para heartbeat_init()
#include "mco.h"               // Para mco_Init()
#include "rgb.h"               // Para rgb_Init()
#include "i2c1.h"              // Para i2c1_Init()
#include "display.h"           // Para display_Init()
#include "rtc.h"               // Para rtc_Init()
#include "accel.h"             // Para accel_Init()
#include "app.h"               // Para app_init() y app_loop()

/*
 * main: lo primero que corre (despues del startup).
 * Prepara todo y despues se queda repitiendo app_loop() para siempre.
 */
int main(void)
{
    HAL_Init();                // Iniciar HAL: SysTick de 1 ms, cache y prioridades
    SystemClock_Config();      // Configurar el reloj: PLL a 100 MHz
    heartbeat_init(250U);      // El LED cambia cada 250 ms = parpadea a 2 Hz
    mco_Init();                // MCO1 activo en PA8 desde el arranque (HSI / 1)
    rgb_Init();                // LED RGB con TIM3 + DMA del respiro (arranca apagado)
    i2c1_Init();               // Bus I2C1 (PB6/PB7) para la OLED y el acelerometro
    rtc_Init();                // Tiny RTC por I2C2 (si no esta conectado, sigue sin reloj)
    accel_Init();              // ADXL345 por I2C1 a 800 Hz, INT1 en PC1 (si no esta, sigue sin sensor)
    display_Init();            // Prender la OLED (si no esta conectada, sigue sin pantalla)
    app_init();                // Preparar la UART con DMA y mandar el saludo

    while (1) {                // Bucle infinito
        app_loop();            // Comandos, reloj, acelerometro y OLED, una y otra vez
    }
}

/* Explicacion: el main solo prepara las partes en orden y despues le pasa
   el trabajo a app.c. Cada parte tiene su propio archivo (el reloj en
   system.c, el LED en heartbeat.c, el MCO1 en mco.c...) y aqui solo se
   llama a su funcion _Init. El I2C1 va antes del acelerometro y de la
   OLED, porque los dos lo usan. */
