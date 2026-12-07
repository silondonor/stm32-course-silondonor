/*
 * system.c — reloj del micro y manejo de errores
 * Autor: Simon Londoño Restrepo
 */
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "system.h"            // Prototipos de este archivo

/*
 * SystemClock_Config: configura el reloj del micro a 100 MHz.
 * Se parte del HSI interno de 16 MHz y el PLL lo sube a 100 MHz.
 * Buses: AHB = 100 MHz, APB1 = 50 MHz (su maximo), APB2 = 100 MHz.
 * Tambien prende el LSE (32,768 kHz) para poder sacarlo por el MCO1.
 */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0}; // Estructura del oscilador, limpia en 0
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0}; // Estructura de los buses, limpia en 0

    // 1. Regulador de voltaje en escala 1: la unica que deja pasar de 84 MHz
    __HAL_RCC_PWR_CLK_ENABLE();                                     // Activar señal reloj del PWR
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);  // Escala 1
    HAL_PWR_EnableBkUpAccess();                                     // Quitar la proteccion del dominio de backup (para el LSE)

    // 2. HSI y LSE prendidos, y PLL: 16 MHz / M * N / P = 16 / 8 * 100 / 2 = 100 MHz
    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI |
                                            RCC_OSCILLATORTYPE_LSE;     // Osciladores HSI y LSE
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;                 // HSI prendido
    RCC_OscInitStruct.LSEState            = RCC_LSE_ON;                 // LSE prendido (cristal X2 de 32,768 kHz)
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT; // Calibracion de fabrica
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;                 // PLL prendido
    RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;          // El PLL toma el HSI
    RCC_OscInitStruct.PLL.PLLM            = 8U;                         // 16 MHz / 8 = 2 MHz a la entrada
    RCC_OscInitStruct.PLL.PLLN            = 100U;                       // 2 MHz * 100 = 200 MHz adentro (VCO)
    RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV2;              // 200 MHz / 2 = 100 MHz de salida
    RCC_OscInitStruct.PLL.PLLQ            = 4U;                         // Salida para USB, no se usa
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {              // Verificamos que el LSE y el PLL arrancaron
        Error_Handler();                                                // Si falla, el micro se queda trabado
    }

    // 3. PLL como reloj del sistema y division de cada bus
    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK |
                                       RCC_CLOCKTYPE_HCLK   |
                                       RCC_CLOCKTYPE_PCLK1  |
                                       RCC_CLOCKTYPE_PCLK2;     // Relojes que se van a configurar
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK; // Reloj del sistema = PLL
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;         // HCLK = 100 MHz
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;           // APB1 = 50 MHz (no puede pasar de 50)
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;           // APB2 = 100 MHz

    // FLASH_LATENCY_3: a 100 MHz la flash necesita 3 esperas en cada lectura
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK) {   // Verificamos el cambio de reloj
        Error_Handler();                                                        // Si falla, el micro se queda trabado
    }
}

/* Explicacion: el HSI da 16 MHz y el PLL los multiplica. Primero se
   dividen entre M = 8 para que entren 2 MHz, que es lo que mejor le
   funciona al PLL. Adentro se multiplican por N = 100 y quedan 200 MHz, y a
   la salida se dividen entre P = 2: quedan 100 MHz.

   Para correr a 100 MHz hacen falta otras tres cosas:
   - Escala 1 del regulador: el micro necesita un poco mas de voltaje
     adentro para correr tan rapido.
   - APB1 dividido entre 2: ese bus maximo aguanta 50 MHz. Los timers de
     APB1 (TIM2 a TIM5) reciben el doble cuando el bus esta dividido, o sea
     100 MHz. heartbeat.c calcula ese reloj solo, por eso el LED queda
     a 250 ms.
   - 3 esperas de la flash: la memoria del programa es mas lenta que el
     micro a 100 MHz. Si no se le dan esas esperas, el micro lee mal las
     instrucciones y se cuelga.

   Se revisa lo que devuelve cada funcion: si el PLL no arranca,
   se llama a Error_Handler() y el LED se queda quieto. */

/* Explicacion (LSE): el LSE es el cristal X2 de 32,768 kHz de la Nucleo.
   Se prende aqui para poder mostrarlo por el MCO1 (PA8). La hora no la
   lleva el RTC interno sino el modulo Tiny RTC (DS1307), que tiene su
   propio cristal y su pila.
   El LSE vive en el "dominio de backup", una parte del micro que sigue
   igual aunque se haga reset. Esa parte viene protegida contra escritura, y
   HAL_PWR_EnableBkUpAccess() quita la proteccion. Un cristal tarda en
   arrancar (hasta unos 2 segundos), por eso la placa puede demorarse un
   poco al prender. Si el cristal no arranca en 5 segundos, HAL devuelve
   error, se llama a Error_Handler() y el LED de estado nunca empieza a
   parpadear. */

/*
 * Error_Handler: se llama cuando una funcion HAL falla.
 * Apaga las interrupciones y se queda trabado para siempre.
 */
void Error_Handler(void)
{
    __disable_irq();           // Apagar todas las interrupciones: el LED se congela
    while (1) {
        // Se queda aqui; con el debugger se ve en que parte fallo
    }
}

/* Explicacion: se revisa lo que devuelve cada funcion de
   HAL. Si alguna falla, se llama a Error_Handler(), que apaga las
   interrupciones y se queda aqui para siempre. Como el LED depende de una
   interrupcion, se queda quieto, y asi se sabe que algo salio mal. Con el
   debugger se puede ver en que parte fallo. */
