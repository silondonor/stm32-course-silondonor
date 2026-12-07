/*
 * rtc.c — reloj Tiny RTC (DS1307) por I2C2
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: maneja el modulo Tiny RTC, que lleva la hora y la fecha con su
 * propio cristal de 32,768 kHz y su pila (asi la hora sigue aunque se
 * desconecte la placa). El micro habla con el chip DS1307 por el I2C2:
 *   PB10 = SCL (AF4), PB9 = SDA (AF9), a 100 kHz, direccion 0x68.
 * El modulo va a 5 V y trae pull-ups a 5 V; PB9 y PB10 aguantan 5 V.
 * Cada 250 ms se lee la hora y se guarda en memoria; los comandos y la
 * OLED usan esa copia. La alarma se revisa en cada lectura.
 */
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "rtc.h"               // Prototipos de este archivo
#include "system.h"            // Para Error_Handler()

#define RTC_ADDRESS      0x68U     // Direccion I2C del DS1307 (7 bits)
#define RTC_REG_SECONDS  0x00U     // Primer registro: segundos (despues minutos, horas, dia, fecha, mes, año)
#define RTC_REG_DATE     0x04U     // Registro de la fecha (dia del mes)
#define RTC_CH_BIT       0x80U     // Bit 7 de los segundos: 1 = reloj detenido (Clock Halt)
#define RTC_12H_BIT      0x40U     // Bit 6 de las horas: 1 = modo 12 horas
#define RTC_PM_BIT       0x20U     // Bit 5 de las horas en modo 12 h: 1 = PM
#define RTC_I2C_SPEED    100000U   // El DS1307 solo aguanta 100 kHz
#define RTC_TIMEOUT_MS   50U       // Maximo que se espera una transferencia
#define RTC_READ_MS      250U      // Cada cuanto se lee la hora

static I2C_HandleTypeDef hi2c2;          // Handle del I2C2 (static: solo este archivo lo usa)
static bool rtc_present = false;         // true si el DS1307 contesta
static rtc_time_t now = {0};             // Ultima hora leida
static rtc_time_t alarm_time = {0};      // Hora de la alarma
static bool alarm_on = false;            // true si hay alarma programada
static bool alarm_match = false;         // true mientras la hora es igual a la alarma
static bool alarm_fired = false;         // Bandera: la alarma acaba de sonar
static uint32_t last_read = 0U;          // Ultima vez que se leyo la hora (ms)

//cabeceras (prototipos) de funciones
static void rtc_I2cInit(void);
static bool rtc_ReadAll(void);
static bool rtc_WriteRegs(uint8_t reg, const uint8_t *data, uint16_t length);
static void rtc_StartClock(void);
static void rtc_CheckAlarm(void);
static uint8_t rtc_ToBcd(uint8_t value);
static uint8_t rtc_FromBcd(uint8_t bcd);
static uint8_t rtc_DaysInMonth(uint8_t month, uint8_t year);

/*
 * rtc_Init: prepara el I2C2, revisa que el DS1307 conteste, lo pone a
 * contar si estaba detenido y lee la hora por primera vez.
 */
void rtc_Init(void)
{
    rtc_I2cInit();                                                             // Pines y periferico I2C2
    rtc_present = (HAL_I2C_IsDeviceReady(&hi2c2, (uint16_t)(RTC_ADDRESS << 1), 2U,
                                         RTC_TIMEOUT_MS) == HAL_OK);           // Verificamos que el DS1307 conteste
    if (rtc_present) {
        rtc_StartClock();                                                      // Que cuente y en modo 24 h
        (void)rtc_ReadAll();                                                   // Primera lectura
    }
    last_read = HAL_GetTick();                                                 // Empezar a contar desde ahora
}

/* Explicacion: si el Tiny RTC no esta conectado no se llama a
   Error_Handler(): el resto de la placa sigue funcionando y los comandos
   rtc responden que no hay reloj. */

/*
 * rtc_Task: se llama una y otra vez desde app_loop(). Cada 250 ms lee la
 * hora del DS1307 y revisa la alarma.
 */
void rtc_Task(void)
{
    if ((HAL_GetTick() - last_read) < RTC_READ_MS) {   // Verificamos si ya pasaron 250 ms
        return;                                        // Todavia no
    }
    last_read = HAL_GetTick();                         // Guardar la hora de esta lectura
    rtc_present = rtc_ReadAll();                       // Leer la hora (false si no contesto)
    if (rtc_present) {
        rtc_CheckAlarm();                              // Revisar si llego la hora de la alarma
    }
}

/* Explicacion: el modulo se usa con la fila de 5 pines, que no tiene la
   salida SQ (pulso de 1 segundo). Por eso el micro le pregunta la
   hora al DS1307 cada 250 ms usando HAL_GetTick() (los ms que cuenta el
   SysTick), sin HAL_Delay(). Se lee 4 veces por segundo para no perderse
   ningun cambio de segundo, ni el momento exacto de la alarma. */

/*
 * rtc_IsPresent: dice si el DS1307 contesto en la ultima lectura.
 */
bool rtc_IsPresent(void)
{
    return rtc_present;                // true = hay reloj
}

/*
 * rtc_GetTime: copia la ultima hora leida en 'time'.
 */
void rtc_GetTime(rtc_time_t *time)
{
    *time = now;                       // Copiar toda la estructura
}

/*
 * rtc_SetTime: pone la hora en el DS1307 (formato 24 h).
 * Devuelve false si los numeros no son validos o si el reloj no contesto.
 */
bool rtc_SetTime(uint8_t hours, uint8_t minutes, uint8_t seconds)
{
    uint8_t regs[3];                   // Segundos, minutos y horas en BCD

    if ((hours > 23U) || (minutes > 59U) || (seconds > 59U)) {   // Verificamos el rango
        return false;
    }
    regs[0] = rtc_ToBcd(seconds);      // Segundos (bit CH = 0: el reloj cuenta)
    regs[1] = rtc_ToBcd(minutes);      // Minutos
    regs[2] = rtc_ToBcd(hours);        // Horas (bit 12/24 = 0: modo 24 h)
    if (!rtc_WriteRegs(RTC_REG_SECONDS, regs, 3U)) {             // Escribir desde el registro 0
        return false;
    }
    rtc_present = rtc_ReadAll();                                 // Leer de nuevo para ver la hora nueva
    alarm_match = false;                                         // Volver a revisar la alarma desde cero
    return rtc_present;
}

/*
 * rtc_SetDate: pone la fecha en el DS1307. El año va de 0 a 99 (2000 a 2099).
 * Devuelve false si la fecha no existe (por ejemplo 31/04) o si el reloj no contesto.
 */
bool rtc_SetDate(uint8_t day, uint8_t month, uint8_t year)
{
    uint8_t regs[3];                   // Fecha, mes y año en BCD

    if ((month < 1U) || (month > 12U) || (year > 99U)) {                 // Verificamos mes y año
        return false;
    }
    if ((day < 1U) || (day > rtc_DaysInMonth(month, year))) {            // Verificamos que el dia exista en ese mes
        return false;
    }
    regs[0] = rtc_ToBcd(day);          // Dia del mes
    regs[1] = rtc_ToBcd(month);        // Mes
    regs[2] = rtc_ToBcd(year);         // Año
    if (!rtc_WriteRegs(RTC_REG_DATE, regs, 3U)) {                        // Escribir desde el registro 4
        return false;
    }
    rtc_present = rtc_ReadAll();                                         // Leer de nuevo
    return rtc_present;
}

/*
 * rtc_SetAlarm: programa la alarma. Devuelve false si la hora no es valida.
 */
bool rtc_SetAlarm(uint8_t hours, uint8_t minutes, uint8_t seconds)
{
    if ((hours > 23U) || (minutes > 59U) || (seconds > 59U)) {   // Verificamos el rango
        return false;
    }
    alarm_time.hours = hours;          // Guardar la hora de la alarma
    alarm_time.minutes = minutes;
    alarm_time.seconds = seconds;
    alarm_match = false;               // Todavia no ha llegado
    alarm_on = true;                   // Alarma activa
    return true;
}

/*
 * rtc_ClearAlarm: quita la alarma.
 */
void rtc_ClearAlarm(void)
{
    alarm_on = false;                  // Sin alarma
    alarm_fired = false;               // Borrar un aviso pendiente
}

/*
 * rtc_GetAlarm: si hay alarma la copia en 'alarm' y devuelve true.
 */
bool rtc_GetAlarm(rtc_time_t *alarm)
{
    *alarm = alarm_time;               // Copiar la hora de la alarma
    return alarm_on;                   // true si esta activa
}

/*
 * rtc_TakeAlarm: devuelve true una sola vez cuando la alarma sono, y baja la bandera.
 */
bool rtc_TakeAlarm(void)
{
    bool fired = alarm_fired;          // Leer la bandera
    alarm_fired = false;               // Bajarla: el aviso se da una sola vez
    return fired;
}

/* Explicacion: el DS1307 no tiene alarma propia, por eso la alarma se hace
   en el micro: en cada lectura se compara la hora con la de la alarma.
   Como se lee 4 veces por segundo, la hora coincide en varias lecturas
   seguidas; alarm_match recuerda que ya coincidio y asi la bandera
   alarm_fired se levanta una sola vez. app.c la lee con rtc_TakeAlarm() y
   manda el aviso por el UART, igual que los callbacks que levantan
   banderas y el loop que las atiende. */

/* ---- Funciones privadas --------------------------------------------- */

/*
 * rtc_I2cInit: PB10 = SCL (AF4) y PB9 = SDA (AF9), colector abierto, y el
 * I2C2 a 100 kHz.
 */
static void rtc_I2cInit(void)
{
    GPIO_InitTypeDef gpio = {0};             // Estructura de los pines, limpia en 0

    __HAL_RCC_GPIOB_CLK_ENABLE();            // Activar señal reloj de GPIOB
    __HAL_RCC_I2C2_CLK_ENABLE();             // Activar señal reloj del I2C2

    gpio.Pin       = GPIO_PIN_10;             // PB10 = SCL
    gpio.Mode      = GPIO_MODE_AF_OD;         // Funcion alterna de colector abierto
    gpio.Pull      = GPIO_NOPULL;             // Sin pull-up interna: el modulo trae las suyas (a 5 V)
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;    // Velocidad alta para los flancos
    gpio.Alternate = GPIO_AF4_I2C2;           // AF4 = I2C2 en PB10
    HAL_GPIO_Init(GPIOB, &gpio);              // Aplicar en PB10

    gpio.Pin       = GPIO_PIN_9;              // PB9 = SDA
    gpio.Alternate = GPIO_AF9_I2C2;           // AF9 = I2C2 en PB9 (ojo: no es AF4)
    HAL_GPIO_Init(GPIOB, &gpio);              // Aplicar en PB9

    hi2c2.Instance             = I2C2;                     // Periferico que se usa: I2C2
    hi2c2.Init.ClockSpeed      = RTC_I2C_SPEED;            // 100 kHz
    hi2c2.Init.DutyCycle       = I2C_DUTYCYCLE_2;          // (solo importa en modo rapido)
    hi2c2.Init.OwnAddress1     = 0U;                       // El micro es maestro
    hi2c2.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;  // Direcciones de 7 bits
    hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;  // Una sola direccion
    hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;  // Sin llamada general
    hi2c2.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;    // Se deja que el esclavo pida espera
    if (HAL_I2C_Init(&hi2c2) != HAL_OK) {                  // Verificamos que se configuro bien
        Error_Handler();                                   // Si falla, el micro se queda trabado
    }
}

/* Explicacion: el Tiny RTC va en un bus aparte (I2C2) porque funciona a
   5 V y sus resistencias pull-up suben SDA y SCL a 5 V. En el I2C1 estan
   la OLED y el acelerometro, que solo aguantan 3,3 V: si estuvieran en el
   mismo bus se podrian dañar. PB9 y PB10 del micro son "FT" (aguantan 5 V)
   en modo colector abierto. Ojo con las funciones alternas: en PB10 el
   I2C2 es AF4, pero en PB9 es AF9 (lo dice la tabla del datasheet). El
   DS1307 solo funciona hasta 100 kHz, por eso este bus va mas lento que el
   I2C1. */

/*
 * rtc_ReadAll: lee los 7 registros de hora y fecha y los guarda en 'now'.
 * Devuelve false si el DS1307 no contesto.
 */
static bool rtc_ReadAll(void)
{
    uint8_t regs[7];                   // Segundos, minutos, horas, dia de la semana, fecha, mes, año

    if (HAL_I2C_Mem_Read(&hi2c2, (uint16_t)(RTC_ADDRESS << 1), RTC_REG_SECONDS, I2C_MEMADD_SIZE_8BIT,
                         regs, 7U, RTC_TIMEOUT_MS) != HAL_OK) {   // Leer los 7 registros de una vez
        return false;
    }
    now.seconds = rtc_FromBcd(regs[0] & 0x7FU);   // Quitar el bit CH
    now.minutes = rtc_FromBcd(regs[1] & 0x7FU);
    now.hours   = rtc_FromBcd(regs[2] & 0x3FU);   // Modo 24 h: bits 0 a 5
    now.day     = rtc_FromBcd(regs[4] & 0x3FU);   // regs[3] es el dia de la semana: no se usa
    now.month   = rtc_FromBcd(regs[5] & 0x1FU);
    now.year    = rtc_FromBcd(regs[6]);
    return true;
}

/* Explicacion: el DS1307 guarda cada numero en BCD: cada cifra decimal va
   en 4 bits. Por ejemplo 45 segundos se guarda como 0x45 (4 arriba y 5
   abajo), no como 45 en binario (0x2D). Por eso al leer se pasa de BCD a
   numero normal y al escribir al reves. Los "& 0x7F" quitan bits que no
   son parte del numero, como el bit CH de los segundos. */

/*
 * rtc_WriteRegs: escribe 'length' registros del DS1307 desde 'reg'.
 */
static bool rtc_WriteRegs(uint8_t reg, const uint8_t *data, uint16_t length)
{
    return HAL_I2C_Mem_Write(&hi2c2, (uint16_t)(RTC_ADDRESS << 1), reg, I2C_MEMADD_SIZE_8BIT,
                             (uint8_t *)data, length, RTC_TIMEOUT_MS) == HAL_OK;   // true si salio bien
}

/*
 * rtc_StartClock: si el reloj estaba detenido (bit CH = 1, pasa la primera
 * vez o si se acabo la pila) lo pone a contar desde 00:00:00. Si estaba en
 * modo 12 h, lo pasa a 24 h sin cambiar la hora.
 */
static void rtc_StartClock(void)
{
    uint8_t regs[3];                   // Segundos, minutos y horas
    uint8_t hours;                     // Hora en formato 24 h

    if (HAL_I2C_Mem_Read(&hi2c2, (uint16_t)(RTC_ADDRESS << 1), RTC_REG_SECONDS, I2C_MEMADD_SIZE_8BIT,
                         regs, 3U, RTC_TIMEOUT_MS) != HAL_OK) {   // Leer segundos, minutos y horas
        return;
    }
    if ((regs[0] & RTC_CH_BIT) != 0U) {                           // Verificamos si el reloj esta detenido
        (void)rtc_SetTime(0U, 0U, 0U);                            // Ponerlo a contar desde 00:00:00
        return;
    }
    if ((regs[2] & RTC_12H_BIT) != 0U) {                          // Verificamos si esta en modo 12 h
        hours = rtc_FromBcd(regs[2] & 0x1FU) % 12U;               // 12 AM -> 0
        if ((regs[2] & RTC_PM_BIT) != 0U) {                       // Si es PM
            hours = (uint8_t)(hours + 12U);                       // Sumar 12
        }
        regs[2] = rtc_ToBcd(hours);                               // Horas en 24 h (bit 6 = 0)
        (void)rtc_WriteRegs(0x02U, &regs[2], 1U);                 // Escribir solo las horas
    }
}

/* Explicacion: un DS1307 nuevo (o sin pila) arranca con el bit CH (Clock
   Halt) en 1: el oscilador esta apagado y la hora no avanza. Por eso, si
   CH esta en 1, se escribe la hora 00:00:00 con CH = 0 y el reloj empieza
   a contar. Si el modulo tiene pila y ya tenia hora, no se toca nada: asi
   la hora sigue correcta aunque se desconecte la placa. */

/*
 * rtc_CheckAlarm: compara la hora con la alarma y levanta la bandera una
 * sola vez cuando coinciden.
 */
static void rtc_CheckAlarm(void)
{
    bool match;                        // true si la hora es igual a la alarma

    if (!alarm_on) {                   // Verificamos que haya alarma
        return;
    }
    match = (now.hours == alarm_time.hours) && (now.minutes == alarm_time.minutes) &&
            (now.seconds == alarm_time.seconds);                 // Comparar hh:mm:ss
    if (match && !alarm_match) {       // Verificamos si recien empezo a coincidir
        alarm_fired = true;            // Levantar la bandera
    }
    alarm_match = match;               // Recordar para la siguiente lectura
}

/*
 * rtc_ToBcd: pasa un numero (0 a 99) a BCD. Ej.: 45 -> 0x45.
 */
static uint8_t rtc_ToBcd(uint8_t value)
{
    return (uint8_t)(((value / 10U) << 4) | (value % 10U));   // Decenas arriba, unidades abajo
}

/*
 * rtc_FromBcd: pasa un BCD a numero. Ej.: 0x45 -> 45.
 */
static uint8_t rtc_FromBcd(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) * 10U) + (bcd & 0x0FU));     // Decenas x 10 + unidades
}

/*
 * rtc_DaysInMonth: cuantos dias tiene un mes (febrero tiene 29 en años bisiestos).
 */
static uint8_t rtc_DaysInMonth(uint8_t month, uint8_t year)
{
    uint8_t days;                      // Dias del mes

    switch (month) {
    case 2U:
        days = ((year % 4U) == 0U) ? 29U : 28U;   // Febrero: bisiesto cada 4 años (2000 a 2099)
        break;
    case 4U:
    case 6U:
    case 9U:
    case 11U:
        days = 30U;                    // Abril, junio, septiembre y noviembre
        break;
    default:
        days = 31U;                    // Los demas
        break;
    }
    return days;
}
