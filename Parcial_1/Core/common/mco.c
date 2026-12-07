/*
 * mco.c — salida de reloj MCO1 en PA8
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: saca por el pin PA8 (Arduino D7) uno de los relojes internos
 * del micro, para poder medirlo por fuera con un osciloscopio. Se puede
 * escoger el reloj (HSI, LSE o PLL) y dividirlo entre 1 y 5. Lo usa el
 * comando "mco".
 */
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "mco.h"               // Prototipos de este archivo

static mco_source_t mco_source = MCO_SRC_HSI;   // Reloj que esta saliendo
static uint32_t mco_div = 1U;                   // Prescaler actual

//cabeceras (prototipos) de funciones
static void mco_Apply(void);
static uint32_t mco_HalSource(mco_source_t source);
static uint32_t mco_HalDiv(uint32_t div);

/*
 * mco_Init: deja el MCO1 activo desde el arranque, con el HSI sin dividir
 * (16 MHz en PA8).
 */
void mco_Init(void)
{
    mco_source = MCO_SRC_HSI;          // Arrancar con el HSI
    mco_div = 1U;                      // Sin dividir
    mco_Apply();                       // Escribir la configuracion en el micro
}

/*
 * mco_SetSource: cambia el reloj que sale por PA8.
 * Devuelve false si el valor no es HSI, LSE ni PLL.
 */
bool mco_SetSource(mco_source_t source)
{
    if ((source != MCO_SRC_HSI) && (source != MCO_SRC_LSE) && (source != MCO_SRC_PLL)) {   // Verificamos que sea valido
        return false;                  // No se cambia nada
    }
    mco_source = source;               // Guardar el reloj nuevo
    mco_Apply();                       // Escribir la configuracion en el micro
    return true;                       // Cambio hecho
}

/*
 * mco_SetDiv: cambia el prescaler del MCO1.
 * Devuelve false si no esta entre 1 y 5.
 */
bool mco_SetDiv(uint32_t div)
{
    if ((div < MCO_DIV_MIN) || (div > MCO_DIV_MAX)) {   // Verificamos el rango
        return false;                  // No se cambia nada
    }
    mco_div = div;                     // Guardar el prescaler nuevo
    mco_Apply();                       // Escribir la configuracion en el micro
    return true;                       // Cambio hecho
}

/*
 * mco_GetSource: devuelve el reloj que esta saliendo (lo usa el comando "mco").
 */
mco_source_t mco_GetSource(void)
{
    return mco_source;                 // Reloj actual
}

/*
 * mco_GetDiv: devuelve el prescaler actual.
 */
uint32_t mco_GetDiv(void)
{
    return mco_div;                    // Prescaler actual
}

/*
 * mco_GetFreqHz: calcula la frecuencia que deberia verse en PA8:
 * frecuencia del reloj escogido dividida entre el prescaler.
 */
uint32_t mco_GetFreqHz(void)
{
    uint32_t source_hz;                // Frecuencia del reloj escogido

    switch (mco_source) {                              // Segun el reloj...
    case MCO_SRC_LSE:
        source_hz = LSE_VALUE;                         // 32768 Hz
        break;
    case MCO_SRC_PLL:
        source_hz = HAL_RCC_GetSysClockFreq();         // El PLL es el reloj del sistema: 100 MHz
        break;
    case MCO_SRC_HSI:
    default:
        source_hz = HSI_VALUE;                         // 16 MHz
        break;
    }
    return source_hz / mco_div;                        // Dividir entre el prescaler
}

/*
 * mco_Apply: escribe en el micro el reloj y el prescaler guardados.
 */
static void mco_Apply(void)
{
    HAL_RCC_MCOConfig(RCC_MCO1, mco_HalSource(mco_source), mco_HalDiv(mco_div));   // Configurar PA8 y el MCO1
}

/* Explicacion: HAL_RCC_MCOConfig() hace todo lo del MCO1 de una vez:
   prende el reloj del GPIOA, pone PA8 en funcion alterna AF0 (la del
   MCO1) con velocidad muy alta, y escribe en el registro RCC->CFGR los
   bits MCO1 (cual reloj sale) y MCO1PRE (entre cuanto se divide). Es lo
   mismo que se haria a mano en bare-metal: primero limpiar esos bits y
   despues ponerlos. La velocidad muy alta del pin es necesaria porque por
   PA8 pueden salir hasta 100 MHz.

   La funcion no devuelve nada (es void), por eso aqui no hay
   "!= HAL_OK". */

/*
 * mco_HalSource: pasa el reloj escogido al valor que entiende HAL.
 */
static uint32_t mco_HalSource(mco_source_t source)
{
    uint32_t hal_source;               // Valor para HAL

    switch (source) {                                  // Segun el reloj...
    case MCO_SRC_LSE:
        hal_source = RCC_MCO1SOURCE_LSE;               // LSE
        break;
    case MCO_SRC_PLL:
        hal_source = RCC_MCO1SOURCE_PLLCLK;            // PLL
        break;
    case MCO_SRC_HSI:
    default:
        hal_source = RCC_MCO1SOURCE_HSI;               // HSI
        break;
    }
    return hal_source;
}

/*
 * mco_HalDiv: pasa el prescaler (1 a 5) al valor que entiende HAL.
 */
static uint32_t mco_HalDiv(uint32_t div)
{
    uint32_t hal_div;                  // Valor para HAL

    switch (div) {                                     // Segun el prescaler...
    case 2U:
        hal_div = RCC_MCODIV_2;                        // Dividir entre 2
        break;
    case 3U:
        hal_div = RCC_MCODIV_3;                        // Dividir entre 3
        break;
    case 4U:
        hal_div = RCC_MCODIV_4;                        // Dividir entre 4
        break;
    case 5U:
        hal_div = RCC_MCODIV_5;                        // Dividir entre 5
        break;
    case 1U:
    default:
        hal_div = RCC_MCODIV_1;                        // Sin dividir
        break;
    }
    return hal_div;
}

/* Explicacion: el resto del programa usa nombres propios (MCO_SRC_PLL, un
   numero del 1 al 5) y solo este archivo sabe que valores pide HAL. Asi
   commands.c no necesita saber nada de los registros del RCC.

   Ojo: el manual del micro recomienda escoger el reloj del MCO1 justo
   despues del reset, porque cambiarlo en marcha puede sacar un pulso raro
   ("glitch") en PA8 en el momento del cambio. Aqui se cambia por comando,
   asi que se acepta ese pulso: solo pasa una vez, en el instante del
   cambio, y despues la señal queda bien. */
