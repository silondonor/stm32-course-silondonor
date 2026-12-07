/*
 * app.c — UART2 con DMA: recepcion ping-pong, envio por DMA y el loop principal
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: es el diseño final. El DMA recibe en dos bloques que se turnan
 * (A y B), asi nunca escribe donde se esta leyendo. Las respuestas tambien
 * salen por DMA, asi el micro no se queda esperando. Cada letra va a la
 * linea y con Enter se ejecuta el comando (help, info, blink, mco, rtc, acc,
 * rgb, oled). Tambien atiende el reloj, el acelerometro y la OLED.
 */

//include: librerias que se van a usar
#include <stdbool.h>           // Para usar bool (true / false)
#include <stdio.h>             // Para snprintf(): armar textos con numeros
#include <string.h>            // Para strlen() y memcpy(): contar y copiar
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "app.h"               // Aqui estan declaradas app_init() y app_loop()
#include "system.h"            // Para Error_Handler()
#include "cmd_parser.h"        // Para cmd_parse(): partir la linea en palabras
#include "commands.h"          // Para commands_execute(): ejecutar el comando
#include "display.h"           // Para display_Task(): redibujar la OLED
#include "rtc.h"               // Para rtc_Task() y el aviso de la alarma
#include "accel.h"             // Para el acelerometro: captura y envio de datos

#define RX_BLOCK_SIZE   32U    // Tamaño de cada bloque de recepcion (pequeño a proposito)
#define TX_BUF_SIZE     1536U  // Tamaño de los buffers de envio (cabe el help completo)
#define REPLY_SIZE      1536U  // Tamaño de la respuesta de un comando
#define LINE_MAX_LEN    63U    // Maximo de letras de un comando
#define DUMP_LINE_MAX   40U    // Largo maximo de una linea de datos del acelerometro
#define DUMP_PER_LOOP   8U     // Maximo de lineas de datos que se agregan por vuelta

// Un bloque de recepcion
typedef struct {
    uint8_t data[RX_BLOCK_SIZE];    // Aqui el DMA deja las letras
    volatile uint16_t size;         // Cuantas letras trae (vale cuando ready es true)
    volatile bool ready;            // true: el bloque es de app_loop(); false: es del DMA
} rx_block_t;

static UART_HandleTypeDef huart2;                // Handle del USART2
static DMA_HandleTypeDef hdma_usart2_rx;         // Handle del DMA que recibe
static volatile uint32_t rx_error_count = 0U;    // Cuantos errores de recepcion van
static volatile uint32_t rx_last_error = 0U;     // Codigo del ultimo error

static rx_block_t rx_block[2];                   // Los dos bloques: A (0) y B (1)
static volatile uint8_t rx_dma_index = 0U;       // Que bloque esta llenando el DMA ahora
static volatile bool rx_paused = false;          // true si los dos bloques estaban ocupados
static volatile uint32_t rx_pause_count = 0U;    // Cuantas veces se pauso

static DMA_HandleTypeDef hdma_usart2_tx;         // Handle del DMA que envia
static uint8_t tx_fill[TX_BUF_SIZE];             // Aqui se va juntando el texto para enviar
static uint16_t tx_fill_len = 0U;                // Cuantas letras hay esperando
static uint8_t tx_dma_buf[TX_BUF_SIZE];          // De aqui lee el DMA mientras envia
static volatile bool tx_busy = false;            // true mientras el DMA esta enviando

static char line[LINE_MAX_LEN + 1U];             // La linea que se va escribiendo (+1 para el '\0')
static uint16_t line_len = 0U;                   // Cuantas letras lleva la linea
static bool line_too_long = false;               // true si la linea se paso de largo

/* Explicacion: se usan dos bloques (A y B) que se turnan. Cada bloque
   tiene un "dueño": mientras ready es false, el DMA lo puede llenar;
   cuando el callback lo pone en true, el bloque es de app_loop() y el DMA
   no lo toca hasta que se lo devuelvan. Asi, mientras el DMA llena uno, el
   programa lee el otro, y nunca se escribe donde se esta leyendo. Con un
   solo bloque, letras nuevas podrian pisar un comando que todavia no se
   ha leido. */

//cabeceras (prototipos) de funciones
static void uart2_init(void);
static void uart2_start_rx(void);
static void uart2_send_text(const char *text);
static void uart2_send_bytes(const uint8_t *data, uint16_t length);
static void uart2_flush(void);
static void line_add_byte(uint8_t new_byte);
static void line_execute(void);

/*
 * app_init: se ejecuta una vez al prender.
 * Prepara el USART2 con sus DMA, deja listo el
 * mensaje de inicio y arranca la recepcion en el bloque A.
 */
void app_init(void)
{
    uart2_init();                                              // Configurar el USART2 (y los dos DMA)
    uart2_send_text("\r\nParcial 1 - Taller V. Escriba help para ver los comandos.\r\n> ");  // Dejar listo el mensaje de inicio
    uart2_start_rx();                                          // Arrancar la recepcion en el bloque A
}

/*
 * app_loop: el main la llama sin parar.
 * 1. Si el DMA termino un bloque, pasa sus letras a la linea y lo devuelve.
 * 2. Avisa errores y pausas.
 * 3. Lee el reloj y avisa la alarma (CoolTerm y OLED).
 * 4. Acelerometro: captura, aviso de fin y envio de los datos por partes.
 * 5. Manda el texto que este esperando.
 * 6. Redibuja la OLED cada 200 ms (en pausa durante la captura).
 */
void app_loop(void)
{
    static uint8_t read_index = 0U;          // Bloque que toca leer: A, B, A...
    static uint32_t reported_errors = 0U;    // Errores que ya se avisaron
    static uint32_t reported_pauses = 0U;    // Pausas que ya se avisaron
    char msg[96];                            // Texto que se va a mandar
    rtc_time_t now;                          // Hora del reloj (para el aviso de la alarma)

    // 1. Usar el siguiente bloque, si el DMA ya lo termino
    if (rx_block[read_index].ready) {                          // Verificamos si el bloque ya es de app_loop()
        bool restart_aux;                                      // Hay que volver a arrancar la recepcion?

        for (uint16_t i = 0U; i < rx_block[read_index].size; i++) {   // Recorrer cada letra del bloque
            line_add_byte(rx_block[read_index].data[i]);               // Pasarla a la linea
        }

        __disable_irq();                                       // Apagar interrupciones un momento
        rx_block[read_index].ready = false;                    // Devolver el bloque al DMA
        restart_aux = rx_paused;                               // Ver si la recepcion estaba en pausa
        rx_paused = false;                                     // Quitar la pausa
        __enable_irq();                                        // Prender interrupciones otra vez

        if (restart_aux) {                                     // Verificamos si estaba en pausa
            rx_dma_index = read_index;                         // La recepcion estaba esperando este bloque
            uart2_start_rx();                                  // Arrancarla otra vez
        }
        read_index = (uint8_t)(1U - read_index);               // Pasar al otro bloque (0 -> 1, 1 -> 0)
    }

    /* Explicacion: cuando se termina de usar un bloque, se devuelve y se mira
       si la recepcion estaba en pausa, todo con las interrupciones apagadas un
       momento para que el callback no se meta en medio. Las letras pasan una
       por una a la linea, asi aunque un comando llegue partido en dos bloques
       (por ejemplo 32 letras en A y 10 en B) se vuelve a juntar antes de
       ejecutarlo. */

    // 2. Avisar lo que vieron las interrupciones
    if (rx_error_count != reported_errors) {                  // Verificamos si hay errores nuevos
        reported_errors = rx_error_count;                     // Ya quedan avisados
        (void)snprintf(msg, sizeof msg, "\r\n[error de la UART 0x%02lX, recepcion reiniciada]\r\n",
                       (unsigned long)rx_last_error);         // Armar el aviso con el codigo del error
        uart2_send_text(msg);                                 // Dejarlo listo para enviar
    }
    if (rx_pause_count != reported_pauses) {                  // Verificamos si hubo pausas nuevas
        reported_pauses = rx_pause_count;                     // Ya quedan avisadas
        uart2_send_text("\r\n[recepcion en pausa: bloques ocupados, se perdieron letras]\r\n");  // Avisar que se perdieron letras
    }

    // 3. Reloj: leer la hora cada 250 ms y avisar si sono la alarma
    rtc_Task();
    if (rtc_TakeAlarm()) {                                    // Verificamos si la alarma acaba de sonar
        rtc_GetTime(&now);                                    // Hora en que sono
        (void)snprintf(msg, sizeof msg, "\r\n[ALARMA %02u:%02u:%02u]\r\n> ",
                       now.hours, now.minutes, now.seconds);  // Armar el aviso
        uart2_send_text(msg);                                 // Dejarlo listo para enviar
        display_ShowAlarm();                                  // Aviso visible en la OLED por 5 s
    }

    // 4. Acelerometro: guardar datos, avisar fin de captura y mandar los datos por partes
    accel_Task();
    if (accel_TakeCaptureDone()) {                            // Verificamos si la captura acaba de terminar
        (void)snprintf(msg, sizeof msg, "\r\n[captura lista: %u datos en %lu ms, perdidos %lu. Escriba acc data]\r\n> ",
                       ACCEL_SAMPLES, (unsigned long)accel_GetCaptureMs(),
                       (unsigned long)accel_GetLost());       // Armar el aviso
        uart2_send_text(msg);                                 // Dejarlo listo para enviar
    }
    for (uint32_t i = 0U; i < DUMP_PER_LOOP; i++) {           // Unas cuantas lineas por vuelta
        if ((TX_BUF_SIZE - tx_fill_len) < DUMP_LINE_MAX) {    // Verificamos que quepa una linea
            break;                                            // No cabe: se sigue en la siguiente vuelta
        }
        if (!accel_NextDumpLine(msg, sizeof msg)) {           // Pedir la siguiente linea
            break;                                            // Ya no hay mas datos
        }
        uart2_send_text(msg);                                 // Agregarla para enviar
    }

    // 5. Mandar el texto que este esperando
    uart2_flush();

    // 6. Pantalla: redibujar la pagina actual cada 200 ms (en pausa durante la captura)
    if (!accel_IsCapturing()) {                               // Verificamos que no se este capturando
        display_Task();
    }
}

/* ---- Lado de la interrupcion ---------------------------------------- */

/*
 * USART2_IRQHandler: interrupcion del USART2.
 * Llegan: linea quieta (IDLE), errores y "termino de enviar".
 */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);           // HAL verifica las banderas y llama al callback que toca
}

/*
 * DMA1_Stream5_IRQHandler: interrupcion del DMA que recibe (buffer lleno).
 */
void DMA1_Stream5_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_rx);    // HAL verifica las banderas del DMA que recibe
}

/*
 * DMA1_Stream6_IRQHandler: interrupcion del DMA que envia.
 */
void DMA1_Stream6_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_usart2_tx);    // HAL verifica las banderas del DMA que envia
}

/* Explicacion: son tres interrupciones: la del USART2 (letras que
   dejan de llegar, errores y fin de envio), la del DMA que recibe y la del
   DMA que envia. Cada una solo le pasa el aviso a HAL. */

/*
 * HAL_UART_MspInit: HAL la llama sola desde HAL_UART_Init().
 * Aqui se prepara todo lo que necesita el USART2: relojes, pines, los dos DMA
 * e interrupciones.
 */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};            // Estructura de los pines, limpia en 0

    if (huart->Instance != USART2) {        // Verificamos que sea el USART2
        return;                             // Si no, no hacer nada
    }

    // 1. Relojes: USART2, sus pines (GPIOA) y el DMA1
    __HAL_RCC_USART2_CLK_ENABLE();          // Activar señal reloj del USART2
    __HAL_RCC_GPIOA_CLK_ENABLE();           // Activar señal reloj de GPIOA
    __HAL_RCC_DMA1_CLK_ENABLE();            // Activar señal reloj del DMA1

    // 2. Pines: PA2 = TX, PA3 = RX, los dos para el USART2 con AF7
    gpio.Pin       = GPIO_PIN_2 | GPIO_PIN_3; // Pines 2 y 3
    gpio.Mode      = GPIO_MODE_AF_PP;         // Funcion alterna: los maneja el USART2
    gpio.Pull      = GPIO_PULLUP;             // Pull-up: en reposo la linea UART esta en 1
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;    // Velocidad alta
    gpio.Alternate = GPIO_AF7_USART2;         // AF7 = USART2
    HAL_GPIO_Init(GPIOA, &gpio);              // Aplicar la configuracion

    // 3. DMA para recibir: stream 5, canal 4
    hdma_usart2_rx.Instance                 = DMA1_Stream5;          // Stream 5 del DMA1
    hdma_usart2_rx.Init.Channel             = DMA_CHANNEL_4;         // Canal 4 = recepcion del USART2
    hdma_usart2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;  // Del USART2 a la memoria
    hdma_usart2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;      // Siempre lee del mismo registro del USART2
    hdma_usart2_rx.Init.MemInc              = DMA_MINC_ENABLE;       // En la memoria avanza una casilla cada vez
    hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;   // Lee de a 1 byte
    hdma_usart2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;   // Escribe de a 1 byte
    hdma_usart2_rx.Init.Mode                = DMA_NORMAL;            // Para cuando el bloque se llena
    hdma_usart2_rx.Init.Priority            = DMA_PRIORITY_HIGH;     // Prioridad alta
    hdma_usart2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;  // Sin FIFO: pasa directo
    if (HAL_DMA_Init(&hdma_usart2_rx) != HAL_OK) {                   // Verificamos que se configuro bien
        Error_Handler();                                             // Si falla, el micro se queda trabado
    }
    __HAL_LINKDMA(huart, hdmarx, hdma_usart2_rx);   // Unir el handle del UART con el del DMA que recibe

    // 3b. DMA para enviar: stream 6, canal 4
    hdma_usart2_tx.Instance                 = DMA1_Stream6;          // Stream 6 del DMA1
    hdma_usart2_tx.Init.Channel             = DMA_CHANNEL_4;         // Canal 4 = envio del USART2
    hdma_usart2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;  // De la memoria al USART2
    hdma_usart2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;      // Siempre escribe en el mismo registro del USART2
    hdma_usart2_tx.Init.MemInc              = DMA_MINC_ENABLE;       // En la memoria avanza una casilla cada vez
    hdma_usart2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;   // De a 1 byte
    hdma_usart2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;   // De a 1 byte
    hdma_usart2_tx.Init.Mode                = DMA_NORMAL;            // Para cuando termina de enviar
    hdma_usart2_tx.Init.Priority            = DMA_PRIORITY_LOW;      // Prioridad baja (recibir es mas importante)
    hdma_usart2_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;  // Sin FIFO: pasa directo
    if (HAL_DMA_Init(&hdma_usart2_tx) != HAL_OK) {                   // Verificamos que se configuro bien
        Error_Handler();                                             // Si falla, el micro se queda trabado
    }
    __HAL_LINKDMA(huart, hdmatx, hdma_usart2_tx);   // Unir el handle del UART con el del DMA que envia

    // 4. NVIC: interrupciones de los dos DMA y del USART2
    HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 2, 0);  // Prioridad 2 para el DMA que recibe
    HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);          // Registra la interrupcion del DMA que recibe
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);        // Prioridad 2 para el USART2
    HAL_NVIC_EnableIRQ(USART2_IRQn);                // Registra la interrupcion del USART2

    // Una interrupcion mas: la del DMA que envia
    HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, 2, 0);  // Prioridad 2 para el DMA que envia
    HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);          // Registra la interrupcion del DMA que envia
}

/* Explicacion: aqui se configuran dos DMA: uno para recibir (stream 5) y
   otro para enviar (stream 6), los dos del DMA1. El de enviar tiene menos
   prioridad porque recibir es mas importante. Si se olvida unir el DMA de
   enviar con el UART (__HAL_LINKDMA), HAL no sabe por donde mandar y el
   micro se traba. */

/*
 * HAL_UARTEx_RxEventCallback: HAL la llama cuando se termino un bloque.
 * Le entrega el bloque lleno a app_loop() y sigue recibiendo en el otro,
 * si esta libre. Si no esta libre, pausa la recepcion.
 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if ((huart->Instance == USART2) &&
        (HAL_UARTEx_GetRxEventType(huart) != HAL_UART_RXEVENT_HT)) {   // Verificamos: USART2 y no es "medio buffer"
        uint8_t filled_index = rx_dma_index;                           // El bloque que se acaba de llenar
        uint8_t other_index = (uint8_t)(1U - filled_index);           // El otro bloque

        rx_block[filled_index].size = Size;          // Cuantas letras llegaron
        rx_block[filled_index].ready = true;         // Desde ahora el bloque es de app_loop()
        if (!rx_block[other_index].ready) {          // Verificamos si el otro bloque esta libre
            rx_dma_index = other_index;              // Esta libre: el DMA sigue en ese
            uart2_start_rx();                        // Arrancar la recepcion ahi
        } else {
            rx_paused = true;                        // Los dos ocupados: pausar (app_loop() arranca despues)
            rx_pause_count++;                        // Una pausa mas
        }
    }
}

/* Explicacion: si los dos bloques estan ocupados (llego otro bloque y
   todavia no se termino con el anterior), no hay donde recibir. En vez de
   escribir encima, la recepcion se pausa y el programa avisa que se
   perdieron letras. Cuando se devuelve un bloque, se vuelve a arrancar.
   Asi los datos llegan bien o faltan, pero nunca se dañan sin avisar. */

/*
 * HAL_UART_TxCpltCallback: HAL la llama cuando salio la ultima letra.
 * Libera el envio para que uart2_flush() pueda mandar lo siguiente.
 */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {        // Verificamos que sea el USART2
        tx_busy = false;                    // El DMA que envia ya esta libre
    }
}

/*
 * HAL_UART_ErrorCallback: HAL la llama si el USART2 o sus DMA tuvieron un error.
 * Anota el error y vuelve a arrancar la recepcion (si no esta en pausa).
 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {                   // Verificamos que sea el USART2
        rx_last_error = HAL_UART_GetError(huart);      // Guardar el codigo del error
        rx_error_count++;                              // Un error mas
        if (huart->gState == HAL_UART_STATE_READY) {   // Verificamos si el error tambien corto un envio
            tx_busy = false;                           // Entonces liberar el envio
        }
        if (!rx_paused) {                              // Verificamos que no este en pausa
            uart2_start_rx();                          // El error detuvo la recepcion: arrancarla otra vez
        }
    }
}

/* ---- Funciones privadas --------------------------------------------- */

/*
 * uart2_init: llena el handle del USART2 y llama a HAL_UART_Init().
 * Relojes, pines, DMA e interrupciones los hace HAL_UART_MspInit(), que HAL llama sola.
 */
static void uart2_init(void)
{
    huart2.Instance          = USART2;                 // Periferico que se usa: USART2
    huart2.Init.BaudRate     = 115200U;                // Velocidad: 115200 bits por segundo
    huart2.Init.WordLength   = UART_WORDLENGTH_8B;     // 8 bits de datos
    huart2.Init.StopBits     = UART_STOPBITS_1;        // 1 bit de parada
    huart2.Init.Parity       = UART_PARITY_NONE;       // Sin paridad
    huart2.Init.Mode         = UART_MODE_TX_RX;        // Transmite y recibe
    huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;    // Sin control de flujo
    huart2.Init.OverSampling = UART_OVERSAMPLING_16;   // Sobremuestreo x16 (lo normal)
    if (HAL_UART_Init(&huart2) != HAL_OK) {            // Verificamos que se configuro bien (aqui se llama MspInit)
        Error_Handler();                               // Si falla, el micro se queda trabado
    }
}

/*
 * uart2_start_rx: arranca la recepcion por DMA en el bloque rx_dma_index.
 * Termina cuando la linea queda quieta o cuando el bloque se llena.
 */
static void uart2_start_rx(void)
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, rx_block[rx_dma_index].data,
                                     RX_BLOCK_SIZE) == HAL_OK) {          // Verificamos que arranco
        __HAL_DMA_DISABLE_IT(&hdma_usart2_rx, DMA_IT_HT);                // Apagar el aviso de "medio buffer"
    }
}

/*
 * uart2_send_bytes: agrega letras al texto que espera para enviarse y
 * regresa enseguida (no espera). Si no caben, no agrega nada.
 */
static void uart2_send_bytes(const uint8_t *data, uint16_t length)
{
    if (length > (TX_BUF_SIZE - tx_fill_len)) {        // Verificamos si cabe
        return;                                        // No cabe: no se agrega
    }
    memcpy(&tx_fill[tx_fill_len], data, length);       // Copiarlo al final de tx_fill
    tx_fill_len = (uint16_t)(tx_fill_len + length);    // Ahora hay mas letras esperando
}

/*
 * uart2_send_text: agrega un texto al que espera para enviarse.
 */
static void uart2_send_text(const char *text)
{
    uart2_send_bytes((const uint8_t *)text, (uint16_t)strlen(text));   // Agregarlo como bytes
}

/*
 * uart2_flush: se llama al final de cada app_loop(). Si el DMA esta libre y
 * hay texto esperando, lo copia a tx_dma_buf y arranca el envio.
 */
static void uart2_flush(void)
{
    if ((!tx_busy) && (tx_fill_len > 0U)) {                // Verificamos: DMA libre y hay texto
        memcpy(tx_dma_buf, tx_fill, tx_fill_len);          // Copiar el texto al buffer que lee el DMA
        tx_busy = true;                                    // Marcar ocupado ANTES (el callback puede llegar rapido)
        if (HAL_UART_Transmit_DMA(&huart2, tx_dma_buf, tx_fill_len) == HAL_OK) {  // Arrancar el envio por DMA
            tx_fill_len = 0U;                              // tx_fill queda vacio
        } else {
            tx_busy = false;                               // No arranco: se intenta la proxima vez
        }
    }
}

/* Explicacion: el texto se manda con DMA, asi el micro no se queda
   esperando a que salga cada letra. Hay dos buffers: en tx_fill se va
   juntando todo lo que hay que mandar, y cuando el DMA esta libre se copia
   a tx_dma_buf y se le pasa. Mientras el DMA esta enviando (tx_busy), ese
   buffer no se toca. */

/*
 * line_add_byte: agrega una letra a la linea y la devuelve al PC (eco).
 * Si es Enter (\r, \n o \r\n), termina la linea y ejecuta el comando.
 */
static void line_add_byte(uint8_t new_byte)
{
    static uint8_t previous_byte = 0U;      // La letra anterior (se recuerda entre llamadas)

    if ((new_byte == '\n') && (previous_byte == '\r')) {   // Verificamos si es el \n que viene despues del \r
        previous_byte = new_byte;           // Recordarlo
        return;                             // Ya atendi este Enter con el \r
    }
    previous_byte = new_byte;               // Recordar esta letra para la proxima vez

    if ((new_byte == '\r') || (new_byte == '\n')) {        // Verificamos si es Enter
        uart2_send_text("\r\n");             // Bajar de linea en el terminal
        line_execute();                     // Ejecutar la linea
        uart2_send_text("> ");              // Prompt nuevo
    } else if (line_len < LINE_MAX_LEN) {   // Verificamos que quepa
        line[line_len] = (char)new_byte;    // Guardar la letra
        line_len++;                         // Una letra mas
        uart2_send_bytes(&new_byte, 1U);    // Eco: se agrega al texto que se va a enviar
    } else {
        line_too_long = true;               // Se sigue leyendo, pero la linea ya no sirve
    }
}

/* Explicacion: cada letra que llega se guarda en la linea y se devuelve
   (eco) para que se vea en CoolTerm. El eco no se manda de una vez: se
   agrega al texto pendiente y lo manda el DMA despues. */

/*
 * line_execute: la linea ya esta completa. La convierte en texto de C, la
 * parte en palabras, ejecuta el comando y deja lista la respuesta. Despues
 * la vacia para la siguiente.
 */
static void line_execute(void)
{
    cmd_t cmd;                              // El comando ya separado
    static char reply[REPLY_SIZE];          // Respuesta del comando (static: no ocupa la pila)

    if (line_too_long) {                                    // Verificamos si se paso de largo
        uart2_send_text("error: linea demasiado larga\r\n");        // Avisar el error
    } else {
        line[line_len] = '\0';                              // Poner el fin de texto
        if (cmd_parse(line, &cmd)) {                        // Partir en palabras (false si esta vacia)
            commands_execute(&cmd, reply, sizeof reply);    // Ejecutar el comando y armar la respuesta
            uart2_send_text(reply);                         // Agregar la respuesta para enviar
            uart2_send_text("\r\n");                        // Y bajar de linea
        }
    }
    line_len = 0U;                          // Vaciar la linea
    line_too_long = false;                  // Y borrar el error
}

/* Explicacion: la respuesta mas larga es el help (unas 1100 letras), por
   eso la respuesta y los dos buffers de envio son de 1536. La respuesta
   es "static" para que no quede en la pila: la pila del micro es pequeña
   (1 KB minimo en el linker script) y un arreglo tan grande la podria
   llenar. Con static vive en la RAM normal, como una variable global, pero
   solo esta funcion la puede usar. */

/* Que pasaria si...
   1. Si el loop se demora 2 segundos en leer cada bloque, y se pega
      "hello" y despues se escriben "x" y "y" rapido: "hello" y "x" llegan
      bien, pero la "y" se pierde y sale el aviso de
      recepcion pausada, porque los dos bloques estaban ocupados.
   2. Si se escribe mal el nombre del callback de envio, sale el primer
      mensaje y despues nada mas. Pero con "blink 1000" el LED si cambia:
      la placa recibe y ejecuta bien, lo que se trabo es el envio. */
