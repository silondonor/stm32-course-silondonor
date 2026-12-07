/*
 * rgb.c — LED RGB con PWM (TIM3) y respiro con DMA en modo burst
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: maneja el LED RGB de catodo comun.
 * Cada color sale por un canal PWM del TIM3:
 *   verde = PA6 (CH1), rojo = PA7 (CH2), azul = PC9 (CH4), todos con AF2.
 * Con "rgb color" se escoge cualquier mezcla (0 a 100 % cada color).
 * Tiene dos modos:
 *   - Fijo: se escribe el CCR de cada color y el color se queda quieto.
 *   - Respiro: el DMA1 Stream2 (canal 5 = TIM3_UP) copia en cada vuelta
 *     del TIM3 una fila de una tabla con forma de seno a los 4 CCR a la vez
 *     (modo burst). Asi respira cualquier mezcla, sin usar la CPU.
 */
#include <math.h>              // Para sinf(): armar la tabla del respiro
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "rgb.h"               // Prototipos de este archivo
#include "system.h"            // Para Error_Handler()

#define RGB_PERIOD_TICKS  1000U     // ARR + 1: 1000 pasos de brillo
#define RGB_TABLE_SIZE    2000U     // Filas de la tabla: una respiracion completa
#define RGB_BURST_LEN     4U        // Datos por fila: CCR1, CCR2, CCR3 y CCR4
#define RGB_START_MS      2000U     // Duracion de una respiracion al arrancar
#define RGB_PI            3.14159265f   // Numero pi

static TIM_HandleTypeDef htim_rgb;                  // Handle del TIM3
static DMA_HandleTypeDef hdma_rgb;                  // Handle del DMA1 Stream2 (global: el DMA lo usa siempre)
static uint32_t breath_table[RGB_TABLE_SIZE][RGB_BURST_LEN];   // Brillos del respiro (global: el DMA la lee siempre)
static bool breathing = false;                      // true si esta respirando
static uint32_t percent_red = 0U;                   // % fijo del rojo
static uint32_t percent_green = 0U;                 // % fijo del verde
static uint32_t percent_blue = 0U;                  // % fijo del azul
static uint32_t speed_ms = RGB_START_MS;            // Duracion de una respiracion

//cabeceras (prototipos) de funciones
static void rgb_GpioInit(void);
static void rgb_TimerInit(void);
static void rgb_DmaInit(void);
static void rgb_BuildTable(void);
static void rgb_StopBreath(void);
static void rgb_WriteFixed(void);
static uint32_t rgb_Prescaler(uint32_t breath_ms);
static uint32_t rgb_TimerClockHz(void);

/*
 * rgb_Init: prepara los pines, el TIM3 con sus 3 canales PWM y el DMA del
 * respiro. Arranca con el LED apagado (color fijo 0 0 0).
 */
void rgb_Init(void)
{
    rgb_GpioInit();                                    // 1. Pines PA6, PA7 y PC9
    rgb_TimerInit();                                   // 2. TIM3 en PWM con 3 canales
    rgb_DmaInit();                                     // 3. DMA1 Stream2 unido al TIM3

    // 4. Prender los 3 canales (en 0 %): el TIM3 empieza a contar
    if (HAL_TIM_PWM_Start(&htim_rgb, TIM_CHANNEL_1) != HAL_OK) {   // Verde
        Error_Handler();                               // Si falla, el micro se queda trabado
    }
    if (HAL_TIM_PWM_Start(&htim_rgb, TIM_CHANNEL_2) != HAL_OK) {   // Rojo
        Error_Handler();
    }
    if (HAL_TIM_PWM_Start(&htim_rgb, TIM_CHANNEL_4) != HAL_OK) {   // Azul
        Error_Handler();
    }
}

/* Explicacion: es el orden de siempre: pines, timer, DMA y prender. Se
   prenden 3 canales, uno por color. El DMA todavia no
   arranca: solo arranca cuando se pide el respiro con rgb_BreathOn(). La
   tabla tampoco se arma aqui, porque depende del color escogido. */

/*
 * rgb_SetColor: escoge el color. Cada valor va de 0 a 100 %.
 * Si esta respirando, sigue respirando con el color nuevo; si no, queda fijo.
 * Devuelve false si algun % pasa de 100.
 */
bool rgb_SetColor(uint32_t red, uint32_t green, uint32_t blue)
{
    if ((red > 100U) || (green > 100U) || (blue > 100U)) {   // Verificamos el rango
        return false;                                         // No se cambia nada
    }
    percent_red = red;                                        // Guardar cada %
    percent_green = green;
    percent_blue = blue;
    if (breathing) {                                          // Verificamos si esta respirando
        rgb_StopBreath();                                     // Parar el DMA un momento
        return rgb_BreathOn();                                // Volver a arrancar con la tabla del color nuevo
    }
    rgb_WriteFixed();                                         // Color fijo: escribir los CCR
    return true;                                              // Cambio hecho
}

/* Explicacion: el % se multiplica por 10
   para tener el CCR (50 % -> 500). Mezclando los 3 colores salen otros:
   rojo + azul = morado, rojo + verde = amarillo, los 3 = blanco. Si el LED
   esta respirando, la tabla se tiene que volver a armar con el color
   nuevo, por eso se para el DMA, se arma y se arranca otra vez. */

/*
 * rgb_BreathOn: arma la tabla con el color escogido y arranca el DMA en
 * modo burst. Devuelve false si el DMA no arranco.
 */
bool rgb_BreathOn(void)
{
    rgb_StopBreath();                                         // Si ya respiraba, parar primero
    rgb_BuildTable();                                         // Tabla seno con el color escogido

    // Burst: cada vuelta del TIM3 escribe 4 registros seguidos desde el CCR1
    htim_rgb.Instance->DCR = TIM_DMABASE_CCR1 | TIM_DMABURSTLENGTH_4TRANSFERS;   // DBA = CCR1, DBL = 4 datos

    // Arrancar el DMA: de la tabla al registro DMAR del TIM3
    if (HAL_DMA_Start_IT(&hdma_rgb, (uint32_t)breath_table, (uint32_t)&htim_rgb.Instance->DMAR,
                         RGB_TABLE_SIZE * RGB_BURST_LEN) != HAL_OK) {   // Verificamos que arranco
        rgb_WriteFixed();                                     // No arranco: dejar el color fijo
        return false;
    }
    __HAL_TIM_ENABLE_DMA(&htim_rgb, TIM_DMA_UPDATE);          // Cada vuelta del TIM3 le pide datos al DMA (bit UDE)
    breathing = true;                                         // Ya esta respirando
    return true;
}

/* Explicacion: si el DMA escribiera un solo CCR en cada vuelta, solo
   respiraria un color. Por eso se usa el modo "burst" del timer: en el registro DCR se le dice al TIM3 desde que registro empezar
   (DBA = CCR1) y cuantos escribir (DBL = 4). El DMA ya no escribe en el
   CCR sino en el registro DMAR, que es como una "puerta": el TIM3 reparte
   lo que entra por ahi en CCR1, CCR2, CCR3 y CCR4, uno detras del otro.
   Asi, en cada vuelta cambian los 3 colores a la vez y cualquier mezcla
   respira. El CCR3 (PB0) no tiene pin configurado, asi que su valor no se
   usa.

   HAL_DMA_Start_IT() prepara el DMA (origen =
   la tabla, destino = DMAR, cuantos datos = 2000 filas x 4) y
   __HAL_TIM_ENABLE_DMA(TIM_DMA_UPDATE) prende el bit UDE para que cada
   vuelta del TIM3 pida datos. El DMA esta en modo circular, asi que el LED
   respira para siempre. No se usa HAL_TIM_PWM_Start_DMA() porque esa
   funcion busca el DMA del canal y no el de la vuelta (TIM3_UP). */

/*
 * rgb_BreathOff: deja de respirar y deja el color escogido fijo.
 */
void rgb_BreathOff(void)
{
    rgb_StopBreath();                  // Parar el DMA
    rgb_WriteFixed();                  // Escribir el color fijo en los CCR
}

/*
 * rgb_SetSpeed: cambia cuanto dura una respiracion (500 a 8000 ms).
 * Devuelve false si esta fuera de ese rango.
 */
bool rgb_SetSpeed(uint32_t breath_ms)
{
    if ((breath_ms < RGB_SPEED_MIN_MS) || (breath_ms > RGB_SPEED_MAX_MS)) {   // Verificamos el rango
        return false;                                                         // No se cambia nada
    }
    speed_ms = breath_ms;                                                     // Guardar la duracion
    __HAL_TIM_SET_PRESCALER(&htim_rgb, rgb_Prescaler(breath_ms));             // PSC nuevo (entra en la siguiente vuelta)
    return true;                                                              // Cambio hecho
}

/* Explicacion: el DMA avanza un valor de la tabla en cada vuelta del TIM3.
   Una respiracion = 2000 valores, entonces dura 2000 vueltas. Si el TIM3
   va mas rapido (PSC mas pequeño), la respiracion dura menos. Con el reloj
   de 100 MHz sale facil: duracion = (PSC + 1) x 20 ms.
     - 2000 ms -> PSC = 99  -> PWM a 1 kHz
     - 500 ms  -> PSC = 24  -> PWM a 4 kHz
     - 8000 ms -> PSC = 399 -> PWM a 250 Hz
   En todos los casos el PWM es tan rapido que el ojo no ve parpadeo. */

/*
 * rgb_IsBreathing: dice si esta respirando (lo usa el comando "rgb").
 */
bool rgb_IsBreathing(void)
{
    return breathing;                  // true = respirando
}

/*
 * rgb_GetPercent: devuelve el % fijo de un color.
 */
uint32_t rgb_GetPercent(rgb_color_t color)
{
    uint32_t percent;                  // % del color pedido

    switch (color) {                                   // Segun el color...
    case RGB_GREEN:
        percent = percent_green;
        break;
    case RGB_BLUE:
        percent = percent_blue;
        break;
    case RGB_RED:
    default:
        percent = percent_red;
        break;
    }
    return percent;
}

/*
 * rgb_GetSpeed: devuelve cuanto dura una respiracion en ms.
 */
uint32_t rgb_GetSpeed(void)
{
    return speed_ms;                   // Duracion actual
}

/* ---- ISR del DMA ---------------------------------------------------- */

/*
 * DMA1_Stream2_IRQHandler: interrupcion del DMA del respiro. Le pasa el
 * aviso a HAL para que limpie las banderas.
 */
void DMA1_Stream2_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_rgb);     // HAL verifica y limpia las banderas del DMA
}

/* Explicacion: esta funcion es obligatoria. HAL_DMA_Start_IT() prende
   las interrupciones del DMA (mitad de la tabla, tabla completa y error).
   Si esta funcion no existiera, la primera interrupcion caeria en el
   Default_Handler, que es un ciclo infinito, y toda la placa se congelaria
   (tambien el LED de estado). Aqui no hay que hacer nada mas: el respiro
   sigue solo, solo hay que limpiar las banderas.

   Va en rgb.c y no en stm32f4xx_it.c, igual que la del TIM2 esta en
   heartbeat.c: asi el handle puede ser "static" y ningun otro archivo lo
   puede dañar. */

/* ---- Funciones privadas --------------------------------------------- */

/*
 * rgb_GpioInit: pone PA6, PA7 y PC9 en funcion alterna AF2 (TIM3).
 */
static void rgb_GpioInit(void)
{
    GPIO_InitTypeDef gpio = {0};             // Estructura de los pines, limpia en 0

    __HAL_RCC_GPIOA_CLK_ENABLE();            // Activar señal reloj de GPIOA (verde y rojo)
    __HAL_RCC_GPIOC_CLK_ENABLE();            // Activar señal reloj de GPIOC (azul)

    gpio.Pin       = GPIO_PIN_6 | GPIO_PIN_7; // PA6 = verde, PA7 = rojo
    gpio.Mode      = GPIO_MODE_AF_PP;         // Funcion alterna: el pin lo maneja el TIM3
    gpio.Pull      = GPIO_NOPULL;             // Sin pull-up ni pull-down
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;     // Velocidad baja (el PWM es lento)
    gpio.Alternate = GPIO_AF2_TIM3;           // AF2 = TIM3
    HAL_GPIO_Init(GPIOA, &gpio);              // Aplicar en el puerto A

    gpio.Pin = GPIO_PIN_9;                    // PC9 = azul (lo demas igual)
    HAL_GPIO_Init(GPIOC, &gpio);              // Aplicar en el puerto C
}

/* Explicacion: el pin no es una salida normal
   (OUTPUT) sino funcion alterna (AF): el que lo prende y apaga es el TIM3,
   no el codigo. Si se pone un AF equivocado, el pin nunca cambia y no sale
   ningun error, por eso hay que revisar la tabla del datasheet: PA6, PA7 y
   PC9 son TIM3 con AF2. */

/*
 * rgb_TimerInit: TIM3 en modo PWM. PSC segun la velocidad del respiro,
 * ARR = 999 (1000 pasos) y los canales 1, 2 y 4 en PWM1 arrancando en 0.
 */
static void rgb_TimerInit(void)
{
    TIM_OC_InitTypeDef channel = {0};        // Estructura de los canales, limpia en 0

    __HAL_RCC_TIM3_CLK_ENABLE();             // Activar señal reloj de TIM3

    htim_rgb.Instance               = TIM3;                          // Timer que se usa: TIM3
    htim_rgb.Init.Prescaler         = rgb_Prescaler(RGB_START_MS);   // PSC = 99: cuenta cada 1 us
    htim_rgb.Init.CounterMode       = TIM_COUNTERMODE_UP;            // Cuenta hacia arriba
    htim_rgb.Init.Period            = RGB_PERIOD_TICKS - 1U;         // ARR = 999
    htim_rgb.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;        // Sin division extra
    htim_rgb.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE; // El ARR nuevo entra en la siguiente vuelta
    if (HAL_TIM_PWM_Init(&htim_rgb) != HAL_OK) {                     // Verificamos que se configuro bien
        Error_Handler();                                             // Si falla, el micro se queda trabado
    }

    channel.OCMode     = TIM_OCMODE_PWM1;      // PWM1: pin en 1 mientras el contador esta por debajo del CCR
    channel.Pulse      = 0U;                   // Arranca en 0 % (apagado)
    channel.OCPolarity = TIM_OCPOLARITY_HIGH;  // Activo en 1 (catodo comun prende con 1)
    channel.OCFastMode = TIM_OCFAST_DISABLE;   // Sin modo rapido
    if (HAL_TIM_PWM_ConfigChannel(&htim_rgb, &channel, TIM_CHANNEL_1) != HAL_OK) {   // Canal 1 = verde
        Error_Handler();
    }
    if (HAL_TIM_PWM_ConfigChannel(&htim_rgb, &channel, TIM_CHANNEL_2) != HAL_OK) {   // Canal 2 = rojo
        Error_Handler();
    }
    if (HAL_TIM_PWM_ConfigChannel(&htim_rgb, &channel, TIM_CHANNEL_4) != HAL_OK) {   // Canal 4 = azul
        Error_Handler();
    }
}

/* Explicacion: el ARR = 999 da 1000 pasos de brillo. Con
   PSC = 99 el TIM3 (que recibe 100 MHz) cuenta cada 1 us, y 1000 cuentas
   son 1 ms: el PWM va a 1 kHz. HAL_TIM_PWM_ConfigChannel() tambien prende
   la precarga del CCR, asi el valor nuevo que escribe el DMA entra justo
   al dar la vuelta y no a mitad de un pulso. */

/*
 * rgb_DmaInit: prepara el DMA1 Stream2 canal 5 (TIM3_UP): de memoria a
 * periferico, circular, de 32 bits, y lo une al handle del TIM3.
 */
static void rgb_DmaInit(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();             // Activar señal reloj del DMA1 (antes de tocar sus registros)

    hdma_rgb.Instance                 = DMA1_Stream2;           // Stream 2 del DMA1
    hdma_rgb.Init.Channel             = DMA_CHANNEL_5;          // Canal 5 = TIM3_UP (fijo en el micro)
    hdma_rgb.Init.Direction           = DMA_MEMORY_TO_PERIPH;   // De la tabla (memoria) al TIM3 (periferico)
    hdma_rgb.Init.PeriphInc           = DMA_PINC_DISABLE;       // Siempre escribe en el mismo registro (DMAR)
    hdma_rgb.Init.MemInc              = DMA_MINC_ENABLE;        // Avanza al siguiente valor de la tabla
    hdma_rgb.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;    // El DMAR es de 32 bits
    hdma_rgb.Init.MemDataAlignment    = DMA_MDATAALIGN_WORD;    // La tabla es uint32_t (32 bits)
    hdma_rgb.Init.Mode                = DMA_CIRCULAR;           // Al terminar la tabla vuelve a empezar
    hdma_rgb.Init.Priority            = DMA_PRIORITY_MEDIUM;    // Prioridad media
    hdma_rgb.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;   // Sin FIFO
    if (HAL_DMA_Init(&hdma_rgb) != HAL_OK) {                    // Verificamos que se configuro bien
        Error_Handler();                                        // Si falla, el micro se queda trabado
    }
    __HAL_LINKDMA(&htim_rgb, hdma[TIM_DMA_ID_UPDATE], hdma_rgb);   // Unir el DMA con la vuelta del TIM3

    HAL_NVIC_SetPriority(DMA1_Stream2_IRQn, 3, 0);   // Prioridad 3 (igual que el heartbeat)
    HAL_NVIC_EnableIRQ(DMA1_Stream2_IRQn);           // Registra la interrupcion del DMA
}

/* Explicacion: el canal 5 del Stream2 esta conectado por dentro del micro
   a la vuelta (update) del TIM3: no se escoge, se busca en la tabla del
   manual. Los dos lados son de 32 bits (WORD) porque la tabla es uint32_t
   y el DMAR es un registro de 32 bits; si no coinciden, el DMA copia
   pedazos de numeros y el brillo salta. __HAL_LINKDMA une los dos handles:
   el del TIM3 sabe cual es su DMA y el del DMA sabe cual es su timer. */

/*
 * rgb_BuildTable: llena la tabla con medio seno (de 0 a pi) multiplicado por
 * el % de cada color. Cada fila = {verde, rojo, 0, azul} para CCR1..CCR4.
 */
static void rgb_BuildTable(void)
{
    for (uint32_t i = 0U; i < RGB_TABLE_SIZE; i++) {                               // Recorrer la tabla
        float angle = ((float)i / (float)(RGB_TABLE_SIZE - 1U)) * RGB_PI;         // Angulo de 0 a pi
        float level = sinf(angle) * (float)(RGB_PERIOD_TICKS - 1U);               // Brillo maximo en este paso (0 a 999)
        breath_table[i][0] = (uint32_t)((level * (float)percent_green) / 100.0f); // CCR1 = verde
        breath_table[i][1] = (uint32_t)((level * (float)percent_red) / 100.0f);   // CCR2 = rojo
        breath_table[i][2] = 0U;                                                  // CCR3 = sin uso
        breath_table[i][3] = (uint32_t)((level * (float)percent_blue) / 100.0f);  // CCR4 = azul
    }
}

/* Explicacion: se usa un seno en vez de una rampa recta porque el ojo
   no ve el brillo en linea recta: con el seno la subida y la bajada se ven
   suaves, como una respiracion. El seno se multiplica por 999, que es el
   ARR, y despues por el % de cada color: asi en todo momento los 3 colores
   guardan la misma proporcion y la mezcla (por ejemplo morado) se ve igual,
   solo que mas fuerte o mas suave. El orden de cada fila (verde, rojo, 0,
   azul) es el orden de los registros CCR1, CCR2, CCR3 y CCR4. */

/*
 * rgb_StopBreath: si esta respirando, apaga el pedido del TIM3 y para el DMA.
 */
static void rgb_StopBreath(void)
{
    if (!breathing) {                                  // Verificamos si esta respirando
        return;                                        // No hay nada que parar
    }
    __HAL_TIM_DISABLE_DMA(&htim_rgb, TIM_DMA_UPDATE);  // El TIM3 deja de pedirle datos al DMA
    if (HAL_DMA_Abort(&hdma_rgb) != HAL_OK) {          // Parar el DMA
        Error_Handler();                               // Si falla, el micro se queda trabado
    }
    breathing = false;                                 // Ya no respira
}

/*
 * rgb_WriteFixed: escribe en los CCR el color escogido (sin respiro).
 */
static void rgb_WriteFixed(void)
{
    __HAL_TIM_SET_COMPARE(&htim_rgb, TIM_CHANNEL_2, percent_red * (RGB_PERIOD_TICKS / 100U));     // CCR2 = rojo
    __HAL_TIM_SET_COMPARE(&htim_rgb, TIM_CHANNEL_1, percent_green * (RGB_PERIOD_TICKS / 100U));   // CCR1 = verde
    __HAL_TIM_SET_COMPARE(&htim_rgb, TIM_CHANNEL_4, percent_blue * (RGB_PERIOD_TICKS / 100U));    // CCR4 = azul
}

/*
 * rgb_Prescaler: calcula el PSC para que una respiracion dure breath_ms.
 * Una respiracion = 2000 vueltas de 1000 cuentas: PSC + 1 = ms x (MHz del TIM3) / 2000.
 */
static uint32_t rgb_Prescaler(uint32_t breath_ms)
{
    uint32_t timer_mhz = rgb_TimerClockHz() / 1000000U;            // Reloj del TIM3 en MHz (100)
    return ((breath_ms * timer_mhz) / RGB_TABLE_SIZE) - 1U;        // PSC
}

/*
 * rgb_TimerClockHz: dice a que frecuencia le llega el reloj al TIM3.
 * TIM3 esta en APB1: recibe lo mismo que APB1, o el doble si APB1 esta dividido.
 */
static uint32_t rgb_TimerClockHz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                    // Leer la frecuencia de APB1
    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  // Verificamos si APB1 no esta dividido
        return pclk1;                                           // Entonces el timer va igual que APB1
    }
    return 2U * pclk1;                                          // Si esta dividido, el timer va al doble
}
