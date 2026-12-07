/*
 * accel.c — acelerometro ADXL345 por I2C1, con su interrupcion INT1 en PC1
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: maneja el ADXL345 (modulo GY-291), que mide la aceleracion en
 * los ejes X, Y, Z. Comparte el I2C1 con la OLED (PB6 = SCL, PB7 = SDA,
 * 400 kHz) y su direccion es 0x53 (SDO a GND).
 *   - El sensor mide 800 veces por segundo (lo mas cercano a 1 kHz que
 *     tiene) y cada dato nuevo lo avisa por INT1, que va a PC1 (EXTI1).
 *   - Con "acc capture" se guardan 512 datos por eje en tres arreglos
 *     int16_t, uno por cada interrupcion del sensor.
 *   - Con "acc data" se mandan los 512 datos por la UART, por partes.
 *   - Fuera de la captura se lee el valor actual cada 20 ms para la OLED
 *     y el comando "acc".
 * Escala: modo de resolucion completa, 256 = 1 g (3,9 mg por unidad).
 */
#include <stdio.h>             // Para snprintf(): armar las lineas de datos
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "accel.h"             // Prototipos de este archivo
#include "i2c1.h"              // Para leer y escribir por el I2C1

#define ACCEL_ADDRESS      0x53U   // Direccion I2C del ADXL345 (7 bits, SDO a GND)
#define ACCEL_REG_DEVID    0x00U   // Registro con el numero del chip
#define ACCEL_DEVID        0xE5U   // Lo que debe tener el registro DEVID
#define ACCEL_REG_BW_RATE  0x2CU   // Registro de la velocidad de muestreo
#define ACCEL_REG_POWER    0x2DU   // Registro POWER_CTL: medir o dormir
#define ACCEL_REG_INT_EN   0x2EU   // Registro INT_ENABLE: que interrupciones se usan
#define ACCEL_REG_INT_MAP  0x2FU   // Registro INT_MAP: a que pin va cada interrupcion
#define ACCEL_REG_INT_SRC  0x30U   // Registro INT_SOURCE: que interrupcion paso
#define ACCEL_REG_FORMAT   0x31U   // Registro DATA_FORMAT: rango y resolucion
#define ACCEL_REG_DATAX0   0x32U   // Primer registro de datos (X, Y, Z: 2 bytes cada uno)
#define ACCEL_RATE_800HZ   0x0DU   // BW_RATE = 0x0D: 800 muestras por segundo
#define ACCEL_MEASURE      0x08U   // POWER_CTL bit 3: empezar a medir
#define ACCEL_DATA_READY   0x80U   // Bit 7: interrupcion de dato nuevo (DATA_READY)
#define ACCEL_OVERRUN      0x01U   // Bit 0 de INT_SOURCE: un dato se sobrescribio sin leerse
#define ACCEL_FULL_RES_16G 0x0BU   // DATA_FORMAT: resolucion completa, +-16 g, INT activa en alto
#define ACCEL_LSB_PER_G    256     // 256 unidades = 1 g
#define ACCEL_READ_MS      20U     // Cada cuanto se lee el valor actual (fuera de la captura)

static bool accel_present = false;               // true si el ADXL345 contesta
static volatile bool flag_data_ready = false;    // Bandera: la interrupcion aviso un dato nuevo
static int16_t accel_x[ACCEL_SAMPLES];           // Captura del eje X
static int16_t accel_y[ACCEL_SAMPLES];           // Captura del eje Y
static int16_t accel_z[ACCEL_SAMPLES];           // Captura del eje Z
static int16_t now_x = 0;                        // Ultima lectura de X (sin captura)
static int16_t now_y = 0;                        // Ultima lectura de Y
static int16_t now_z = 0;                        // Ultima lectura de Z
static uint32_t sample_index = 0U;               // Cuantas muestras van en la captura
static bool capturing = false;                   // true mientras se captura
static bool capture_ready = false;               // true si hay una captura completa
static bool capture_done = false;                // Bandera: la captura acaba de terminar
static uint32_t lost_samples = 0U;               // Muestras perdidas en la captura
static uint32_t first_tick = 0U;                 // Cuando llego la primera muestra (ms)
static uint32_t capture_ms = 0U;                 // Cuanto duro la captura (ms)
static uint32_t last_read = 0U;                  // Ultima lectura del valor actual (ms)
static bool dumping = false;                     // true mientras se mandan los datos
static uint32_t dump_line = 0U;                  // Que linea toca mandar

//cabeceras (prototipos) de funciones
static void accel_PinInit(void);
static bool accel_WriteReg(uint8_t reg, uint8_t value);
static bool accel_ReadSample(int16_t *x, int16_t *y, int16_t *z, uint8_t *source);
static void accel_CaptureStep(void);
static int32_t accel_ToMg(int16_t raw);

/*
 * accel_Init: revisa que el ADXL345 conteste, lo configura a 800 Hz con
 * la interrupcion de dato nuevo en INT1 y prepara PC1 (EXTI1).
 */
void accel_Init(void)
{
    uint8_t devid = 0U;                // Numero del chip leido

    accel_PinInit();                                                  // PC1 como entrada con interrupcion
    accel_present = i2c1_Read(ACCEL_ADDRESS, ACCEL_REG_DEVID, &devid, 1U) &&
                    (devid == ACCEL_DEVID);                           // Verificamos que sea un ADXL345
    if (!accel_present) {
        return;                                                       // Sin sensor: el resto sigue funcionando
    }
    accel_present = accel_WriteReg(ACCEL_REG_POWER, 0x00U) &&         // Dormido mientras se configura
                    accel_WriteReg(ACCEL_REG_FORMAT, ACCEL_FULL_RES_16G) &&   // 256 = 1 g, hasta 16 g
                    accel_WriteReg(ACCEL_REG_BW_RATE, ACCEL_RATE_800HZ) &&    // 800 Hz
                    accel_WriteReg(ACCEL_REG_INT_MAP, 0x00U) &&       // Todas las interrupciones a INT1
                    accel_WriteReg(ACCEL_REG_INT_EN, ACCEL_DATA_READY) &&     // Solo la de dato nuevo
                    accel_WriteReg(ACCEL_REG_POWER, ACCEL_MEASURE);   // Empezar a medir
    last_read = HAL_GetTick();                                        // Empezar a contar desde ahora
}

/* Explicacion: primero se lee el registro DEVID; si no vale 0xE5 no es un
   ADXL345 (o no esta conectado) y el programa sigue sin sensor, igual que
   con la OLED y el RTC. La configuracion se hace con el sensor dormido y
   al final se pone a medir:
     - DATA_FORMAT: resolucion completa, asi siempre 256 = 1 g, y rango de
       +-16 g para que una vibracion fuerte del bafle no se corte.
     - BW_RATE: 800 Hz. El ADXL345 no tiene 1 kHz: tiene 800 o 1600 Hz.
       Con 800 Hz una señal de 100 Hz tiene 8 puntos por ciclo, y los 512
       datos cubren 0,64 s (6 ciclos de una señal de 10 Hz).
     - INT_ENABLE / INT_MAP: la interrupcion DATA_READY (dato nuevo) sale
       por el pin INT1. */

/*
 * accel_Task: se llama una y otra vez desde app_loop(). Durante la
 * captura guarda cada dato nuevo; si no, lee el valor actual cada 20 ms.
 */
void accel_Task(void)
{
    uint8_t source;                    // INT_SOURCE (no se usa fuera de la captura)

    if (!accel_present) {                                         // Verificamos que haya sensor
        return;
    }
    if (capturing) {                                              // Verificamos si se esta capturando
        accel_CaptureStep();                                      // Guardar el dato nuevo (si lo hay)
        return;
    }
    if ((HAL_GetTick() - last_read) < ACCEL_READ_MS) {            // Verificamos si ya pasaron 20 ms
        return;                                                   // Todavia no
    }
    last_read = HAL_GetTick();                                    // Guardar la hora de esta lectura
    (void)accel_ReadSample(&now_x, &now_y, &now_z, &source);      // Leer X, Y, Z
}

/*
 * accel_IsPresent: dice si el ADXL345 contesto al arrancar.
 */
bool accel_IsPresent(void)
{
    return accel_present;              // true = hay sensor
}

/*
 * accel_GetMg: copia la ultima lectura en mg (1000 mg = 1 g).
 */
void accel_GetMg(int32_t *x, int32_t *y, int32_t *z)
{
    *x = accel_ToMg(now_x);            // X en mg
    *y = accel_ToMg(now_y);            // Y en mg
    *z = accel_ToMg(now_z);            // Z en mg
}

/*
 * accel_StartCapture: empieza a llenar los 3 arreglos. Devuelve false si
 * no hay sensor o si ya se esta capturando o mandando datos.
 */
bool accel_StartCapture(void)
{
    uint8_t source;                    // INT_SOURCE (se descarta)

    if (!accel_present || capturing || dumping) {                 // Verificamos que se pueda
        return false;
    }
    sample_index = 0U;                                            // Empezar en la muestra 0
    lost_samples = 0U;                                            // Sin perdidas todavia
    capture_ready = false;                                        // La captura vieja ya no vale
    (void)accel_ReadSample(&now_x, &now_y, &now_z, &source);      // Leer el dato que estaba esperando
    flag_data_ready = false;                                      // Limpiando bandera
    capturing = true;                                             // Desde ahora cada dato nuevo se guarda
    return true;
}

/* Explicacion: antes de empezar se lee una vez el dato que estuviera
   esperando. Leer los datos es lo que baja el pin INT1; asi la primera
   muestra de la captura es un dato nuevo de verdad y el pin vuelve a subir
   (flanco de subida) cuando llegue. */

/*
 * accel_IsCapturing: dice si se esta capturando (app_loop() pausa la OLED).
 */
bool accel_IsCapturing(void)
{
    return capturing;                  // true = capturando
}

/*
 * accel_HasCapture: dice si ya hay una captura completa para mandar.
 */
bool accel_HasCapture(void)
{
    return capture_ready;              // true = hay 512 datos por eje
}

/*
 * accel_TakeCaptureDone: devuelve true una sola vez cuando termina la
 * captura, y baja la bandera.
 */
bool accel_TakeCaptureDone(void)
{
    bool done = capture_done;          // Leer la bandera
    capture_done = false;              // Bajarla: el aviso se da una sola vez
    return done;
}

/*
 * accel_GetCaptureMs: cuanto duro la ultima captura, de la primera a la
 * ultima muestra (a 800 Hz deben ser unos 639 ms).
 */
uint32_t accel_GetCaptureMs(void)
{
    return capture_ms;                 // Duracion en ms
}

/*
 * accel_GetLost: cuantas muestras se perdieron en la ultima captura.
 */
uint32_t accel_GetLost(void)
{
    return lost_samples;               // 0 = no se perdio ninguna
}

/*
 * accel_StartDump: empieza a mandar la captura. Devuelve false si no hay
 * captura completa.
 */
bool accel_StartDump(void)
{
    if (!capture_ready || capturing) {         // Verificamos que haya captura lista
        return false;
    }
    dump_line = 0U;                            // Empezar por el titulo
    dumping = true;                            // app_loop() va pidiendo las lineas
    return true;
}

/*
 * accel_NextDumpLine: arma la siguiente linea de datos en 'text'. Devuelve
 * false cuando ya se mandaron todas.
 *   linea 0: titulo; linea 1: nombres de columnas; lineas 2 a 513: una
 *   muestra cada una (n,x,y,z); linea 514: fin.
 */
bool accel_NextDumpLine(char *text, size_t size)
{
    uint32_t n;                        // Numero de muestra

    if (!dumping) {                                            // Verificamos si hay algo que mandar
        return false;
    }
    if (dump_line == 0U) {                                     // Titulo
        (void)snprintf(text, size, "datos: %u muestras a %u Hz, 256 = 1 g\r\n",
                       ACCEL_SAMPLES, ACCEL_RATE_HZ);
    } else if (dump_line == 1U) {                              // Nombres de columnas
        (void)snprintf(text, size, "n,x,y,z\r\n");
    } else if (dump_line < (ACCEL_SAMPLES + 2U)) {             // Una muestra
        n = dump_line - 2U;
        (void)snprintf(text, size, "%lu,%d,%d,%d\r\n", (unsigned long)n,
                       accel_x[n], accel_y[n], accel_z[n]);
    } else {                                                   // Fin
        (void)snprintf(text, size, "fin de datos\r\n");
        dumping = false;                                       // Ya no hay mas lineas
    }
    dump_line++;                                               // La siguiente vez, la siguiente linea
    return true;
}

/* Explicacion: 512 lineas son unos 8000 caracteres y el buffer de envio
   de la UART solo tiene 256. Por eso no se manda todo de una vez:
   app_loop() pide una linea a la vez, solo cuando cabe en el buffer, y
   el DMA la va mandando. Las columnas van separadas por comas, asi se
   pueden copiar de CoolTerm a una hoja de calculo si hace falta. */

/* ---- Interrupcion ---------------------------------------------------- */

/*
 * EXTI1_IRQHandler: interrupcion del pin PC1 (INT1 del ADXL345).
 * La funcion de HAL limpia la bandera y llama al callback.
 */
void EXTI1_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_1);      // Limpiando bandera y llamar al callback
}

/*
 * HAL_GPIO_EXTI_Callback: solo levanta la bandera del dato nuevo.
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_1) {              // Verificamos que sea PC1
        flag_data_ready = true;                // Levantar la bandera: hay un dato nuevo
    }
}

/* Explicacion: la interrupcion no lee el sensor: solo limpia la bandera del EXTI (EXTI->PR, lo hace la funcion de
   HAL) y levanta flag_data_ready. La lectura por I2C se hace en el loop,
   porque tarda y una interrupcion debe salir rapido. */

/* ---- Funciones privadas --------------------------------------------- */

/*
 * accel_PinInit: PC1 como entrada con interrupcion en flanco de subida
 * (EXTI1).
 */
static void accel_PinInit(void)
{
    GPIO_InitTypeDef gpio = {0};             // Estructura del pin, limpia en 0

    __HAL_RCC_GPIOC_CLK_ENABLE();            // Activar señal reloj de GPIOC

    gpio.Pin  = GPIO_PIN_1;                  // PC1 = INT1 del ADXL345
    gpio.Mode = GPIO_MODE_IT_RISING;         // Entrada con interrupcion en flanco de subida
    gpio.Pull = GPIO_NOPULL;                 // Sin pull: el ADXL345 maneja el pin
    HAL_GPIO_Init(GPIOC, &gpio);             // Aplicar en PC1 (tambien conecta PC1 a la linea EXTI1)

    HAL_NVIC_SetPriority(EXTI1_IRQn, 3, 0);  // Prioridad 3 (igual que el heartbeat)
    HAL_NVIC_EnableIRQ(EXTI1_IRQn);          // Prender la interrupcion EXTI1 en el NVIC
}

/* Explicacion: con GPIO_MODE_IT_RISING, HAL_GPIO_Init() hace lo mismo que
   en bare-metal: prende el reloj del SYSCFG, escoge el puerto C en
   SYSCFG->EXTICR (para la linea 1), activa el flanco de subida en
   EXTI->RTSR y desenmascara la linea en EXTI->IMR. */

/*
 * accel_WriteReg: escribe un registro del ADXL345. Devuelve false si no
 * contesto.
 */
static bool accel_WriteReg(uint8_t reg, uint8_t value)
{
    return i2c1_Write(ACCEL_ADDRESS, reg, &value, 1U);   // Un byte en el registro
}

/*
 * accel_ReadSample: lee INT_SOURCE y los datos de X, Y, Z de una sola vez.
 * Devuelve false si el sensor no contesto.
 */
static bool accel_ReadSample(int16_t *x, int16_t *y, int16_t *z, uint8_t *source)
{
    uint8_t regs[8];                   // INT_SOURCE, DATA_FORMAT, X0, X1, Y0, Y1, Z0, Z1

    if (!i2c1_Read(ACCEL_ADDRESS, ACCEL_REG_INT_SRC, regs, 8U)) {   // Leer de 0x30 a 0x37
        return false;
    }
    *source = regs[0];                                            // INT_SOURCE
    *x = (int16_t)((uint16_t)regs[2] | ((uint16_t)regs[3] << 8)); // X = byte bajo + byte alto
    *y = (int16_t)((uint16_t)regs[4] | ((uint16_t)regs[5] << 8)); // Y
    *z = (int16_t)((uint16_t)regs[6] | ((uint16_t)regs[7] << 8)); // Z
    return true;
}

/* Explicacion: cada eje viene en 2 bytes (primero el bajo, despues el
   alto) y se juntan en un int16_t, que puede ser negativo. Se leen 8
   registros seguidos desde 0x30: el INT_SOURCE dice si se perdio un dato
   (bit OVERRUN), el 0x31 no se usa, y despues vienen X, Y, Z. Asi todo
   sale en una sola lectura por I2C (unos 0,25 ms a 400 kHz), que alcanza
   de sobra entre dos datos (1,25 ms a 800 Hz). Leer los datos baja el
   pin INT1 hasta el siguiente dato. */

/*
 * accel_CaptureStep: si hay un dato nuevo, lo guarda en los arreglos.
 * Cuando completa 512, termina la captura.
 */
static void accel_CaptureStep(void)
{
    uint8_t source;                    // INT_SOURCE de esta lectura
    int16_t x;                         // Dato de X
    int16_t y;                         // Dato de Y
    int16_t z;                         // Dato de Z

    if (!flag_data_ready && (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_1) == GPIO_PIN_RESET)) {   // Verificamos si hay dato nuevo
        return;                                                   // Todavia no
    }
    flag_data_ready = false;                                      // Limpiando bandera
    if (!accel_ReadSample(&x, &y, &z, &source)) {                 // Leer el dato
        return;                                                   // No contesto: se intenta otra vez
    }
    if ((source & ACCEL_OVERRUN) != 0U) {                         // Verificamos si se perdio un dato
        lost_samples++;                                           // Contar la perdida
    }
    if (sample_index == 0U) {                                     // Verificamos si es la primera muestra
        first_tick = HAL_GetTick();                               // Guardar cuando empezo
    }
    accel_x[sample_index] = x;                                    // Guardar en los arreglos
    accel_y[sample_index] = y;
    accel_z[sample_index] = z;
    sample_index++;                                               // Una muestra mas
    if (sample_index >= ACCEL_SAMPLES) {                          // Verificamos si ya son 512
        capture_ms = HAL_GetTick() - first_tick;                  // Duracion de la captura
        capturing = false;                                        // Terminar la captura
        capture_ready = true;                                     // Ya hay datos para mandar
        capture_done = true;                                      // Levantar la bandera del aviso
        now_x = x;                                                // La ultima muestra queda como valor actual
        now_y = y;
        now_z = z;
    }
}

/* Explicacion: la bandera la levanta la interrupcion, pero ademas se
   revisa si el pin PC1 esta en alto. Si por alguna razon el loop se
   demoro y no alcanzo a leer un dato antes del siguiente, el pin se queda
   en alto (no vuelve a bajar hasta que se lea) y ya no hay flanco de
   subida que dispare la interrupcion: la captura se quedaria parada para
   siempre. Mirar el pin evita eso, y si se perdio un dato el sensor lo
   avisa con el bit OVERRUN, que se cuenta en lost_samples. Durante la
   captura app_loop() no actualiza la OLED, porque mandar una imagen tarda
   unos 25 ms y en ese tiempo se perderian unas 20 muestras. */

/*
 * accel_ToMg: pasa un dato crudo a mg (256 = 1 g = 1000 mg).
 */
static int32_t accel_ToMg(int16_t raw)
{
    return ((int32_t)raw * 1000) / ACCEL_LSB_PER_G;   // mg = dato x 1000 / 256
}
