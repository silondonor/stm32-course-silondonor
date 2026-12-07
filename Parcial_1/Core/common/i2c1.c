/*
 * i2c1.c — bus I2C1 (PB6 = SCL, PB7 = SDA) para la OLED y el acelerometro
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: prepara el I2C1 a 400 kHz y da funciones sencillas para
 * escribir y leer registros de un dispositivo. Lo comparten la OLED
 * (direccion 0x3C) y el ADXL345 (0x53), los dos a 3,3 V.
 * Las funciones esperan a que termine cada transferencia (modo bloqueante),
 * sin interrupciones ni DMA.
 */
#include "stm32f4xx_hal.h"     // Librerias HAL
#include "i2c1.h"              // Prototipos de este archivo
#include "system.h"            // Para Error_Handler()

#define I2C1_SPEED_HZ    400000U   // Modo rapido: 400 kHz
#define I2C1_TIMEOUT_MS  50U       // Maximo que se espera una transferencia

static I2C_HandleTypeDef hi2c1;    // Handle del I2C1 (static: solo este archivo lo usa)

/*
 * i2c1_Init: pone PB6 y PB7 en funcion alterna AF4 (I2C1), de colector
 * abierto, y configura el I2C1 a 400 kHz.
 */
void i2c1_Init(void)
{
    GPIO_InitTypeDef gpio = {0};             // Estructura de los pines, limpia en 0

    // 1. Relojes: GPIOB para los pines, I2C1 para el periferico
    __HAL_RCC_GPIOB_CLK_ENABLE();            // Activar señal reloj de GPIOB
    __HAL_RCC_I2C1_CLK_ENABLE();             // Activar señal reloj del I2C1

    // 2. Pines: PB6 = SCL, PB7 = SDA
    gpio.Pin       = GPIO_PIN_6 | GPIO_PIN_7; // Pines 6 y 7
    gpio.Mode      = GPIO_MODE_AF_OD;         // Funcion alterna de colector abierto (open-drain)
    gpio.Pull      = GPIO_NOPULL;             // Sin pull-up interna: la OLED ya trae sus resistencias
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;    // Velocidad alta para los flancos de 400 kHz
    gpio.Alternate = GPIO_AF4_I2C1;           // AF4 = I2C1
    HAL_GPIO_Init(GPIOB, &gpio);              // Aplicar la configuracion

    // 3. Periferico I2C1
    hi2c1.Instance             = I2C1;                     // Periferico que se usa: I2C1
    hi2c1.Init.ClockSpeed      = I2C1_SPEED_HZ;            // 400 kHz
    hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;          // Proporcion del reloj en modo rapido
    hi2c1.Init.OwnAddress1     = 0U;                       // El micro es maestro: no necesita direccion
    hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;  // Direcciones de 7 bits
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;  // Una sola direccion
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;  // Sin llamada general
    hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;    // Se deja que el esclavo pida espera
    if (HAL_I2C_Init(&hi2c1) != HAL_OK) {                  // Verificamos que se configuro bien
        Error_Handler();                                   // Si falla, el micro se queda trabado
    }
}

/* Explicacion: en el I2C los dos cables (SCL y SDA) son compartidos por
   todos los dispositivos. Nadie pone un 1 a la fuerza: cada uno solo puede
   bajar la linea a 0, y las resistencias pull-up la suben a 1. Por eso los
   pines van en modo colector abierto (AF_OD) y no push-pull: si dos
   dispositivos hablaran a la vez con push-pull, uno pondria 1 y el otro 0
   y habria un corto. Las pull-ups ya vienen en la tarjetica de la OLED (y
   del ADXL345), conectadas a 3,3 V.

   HAL calcula solo los registros de velocidad (CCR y TRISE) con la
   frecuencia del APB1 (50 MHz) para que el reloj SCL quede a 400 kHz. */

/*
 * i2c1_IsReady: pregunta si un dispositivo responde en esa direccion.
 * Sirve para saber si la OLED o el acelerometro estan bien conectados.
 */
bool i2c1_IsReady(uint8_t address)
{
    return HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(address << 1), 2U, I2C1_TIMEOUT_MS) == HAL_OK;   // true si contesto
}

/*
 * i2c1_Write: escribe 'length' bytes en el dispositivo, empezando en el registro 'reg'.
 * Devuelve false si el dispositivo no contesto.
 */
bool i2c1_Write(uint8_t address, uint8_t reg, const uint8_t *data, uint16_t length)
{
    return HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(address << 1), reg, I2C_MEMADD_SIZE_8BIT,
                             (uint8_t *)data, length, I2C1_TIMEOUT_MS) == HAL_OK;   // true si salio bien
}

/*
 * i2c1_Read: lee 'length' bytes del dispositivo, empezando en el registro 'reg'.
 * Devuelve false si el dispositivo no contesto.
 */
bool i2c1_Read(uint8_t address, uint8_t reg, uint8_t *data, uint16_t length)
{
    return HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(address << 1), reg, I2C_MEMADD_SIZE_8BIT,
                            data, length, I2C1_TIMEOUT_MS) == HAL_OK;               // true si salio bien
}

/* Explicacion: cada dispositivo I2C tiene una direccion de 7 bits (la OLED
   0x3C, el ADXL345 0x53). En el cable se manda la direccion corrida un bit
   a la izquierda, y el ultimo bit dice si se va a escribir (0) o a leer
   (1); por eso se pasa "address << 1" a HAL. Mem_Write y Mem_Read mandan
   primero el numero de registro y despues los datos, que es como se habla
   con casi todos los sensores y pantallas. Si el dispositivo no contesta
   en 50 ms, HAL devuelve error y la funcion devuelve false: asi un cable
   suelto no deja el micro trabado. */
