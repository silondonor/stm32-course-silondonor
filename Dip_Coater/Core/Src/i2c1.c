/*
 * i2c1.c — bus I2C1 (PB8 = SCL, PB9 = SDA) para la OLED y el sensor de ambiente
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: prepara el I2C1 a 400 kHz y da funciones sencillas para
 * escribir y leer registros de un dispositivo. Lo comparten la OLED
 * (direccion 0x3C) y el AHT20 (0x38), los dos a 3,3 V.
 * Las funciones esperan a que termine cada transferencia (modo bloqueante),
 * sin interrupciones ni DMA.
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "i2c1.h"              /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define I2C1_SPEED_HZ    400000U   /* Modo rapido: 400 kHz */
#define I2C1_TIMEOUT_MS  50U       /* Maximo que se espera una transferencia */

static I2C_HandleTypeDef hi2c1;    /* Handle del I2C1 (static: solo este archivo lo usa) */
static bool i2c1_started = false;  /* true cuando ya se llamo i2c1_Init() */

/* cabeceras (prototipos) de funciones privadas */
static void i2c1_Wait(void);
static void i2c1_FreeBus(void);

/*
 * i2c1_Init: libera el bus, pone PB8 y PB9 en funcion alterna AF4 (I2C1), de colector
 * abierto, y configura el I2C1 a 400 kHz.
 */
void i2c1_Init(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura de los pines, limpia en 0 */

	/* 0. Liberar el bus por si un dispositivo quedo trabado (por ejemplo al recargar el programa) */
	i2c1_FreeBus();

	/* 1. Relojes: GPIOB para los pines, I2C1 para el periferico */
	__HAL_RCC_GPIOB_CLK_ENABLE();            /* Activar señal reloj de GPIOB */
	__HAL_RCC_I2C1_CLK_ENABLE();             /* Activar señal reloj del I2C1 */

	/* 2. Pines: PB8 = SCL, PB9 = SDA */
	gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9; /* Pines 8 y 9 */
	gpio.Mode      = GPIO_MODE_AF_OD;         /* Funcion alterna de colector abierto (open-drain) */
	gpio.Pull      = GPIO_NOPULL;             /* Sin pull-up interna: los modulos ya traen sus resistencias */
	gpio.Speed     = GPIO_SPEED_FREQ_HIGH;    /* Velocidad alta para los flancos de 400 kHz */
	gpio.Alternate = GPIO_AF4_I2C1;           /* AF4 = I2C1 */
	HAL_GPIO_Init(GPIOB, &gpio);              /* Aplicar la configuracion */

	/* 3. Periferico I2C1 */
	hi2c1.Instance             = I2C1;                     /* Periferico que se usa: I2C1 */
	hi2c1.Init.ClockSpeed      = I2C1_SPEED_HZ;            /* 400 kHz */
	hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;          /* Proporcion del reloj en modo rapido */
	hi2c1.Init.OwnAddress1     = 0U;                       /* El micro es maestro: no necesita direccion */
	hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;  /* Direcciones de 7 bits */
	hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;  /* Una sola direccion */
	hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;  /* Sin llamada general */
	hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;    /* Se deja que el esclavo pida espera */
	if (HAL_I2C_Init(&hi2c1) != HAL_OK) {                  /* Verificamos que se configuro bien */
		Error_Handler();                                   /* Si falla, el micro se queda trabado */
	}
	i2c1_started = true;                                   /* Ya se puede usar el bus */
}

/* Explicacion: en el I2C los dos cables (SCL y SDA) son compartidos por
   todos los dispositivos. Nadie pone un 1 a la fuerza: cada uno solo puede
   bajar la linea a 0, y las resistencias pull-up la suben a 1. Por eso los
   pines van en modo colector abierto (AF_OD) y no push-pull: si dos
   dispositivos hablaran a la vez con push-pull, uno pondria 1 y el otro 0
   y habria un corto. Las pull-ups ya vienen en la tarjetica de la OLED y
   en la del AHT20, conectadas a 3,3 V.

   PB8 y PB9 se escogieron porque en la tabla de funciones alternas del
   datasheet los dos tienen AF4 = I2C1 (SCL y SDA), salen a la adaptadora y
   no los usa ningun otro modulo del dip-coater.

   HAL calcula solo los registros de velocidad (CCR y TRISE) con la
   frecuencia del APB1 (16 MHz) para que el reloj SCL quede a 400 kHz. */

/*
 * i2c1_IsStarted: dice si el bus ya se configuro (lo usa el comando "i2c").
 */
bool i2c1_IsStarted(void)
{
	return i2c1_started;               /* true = el bus esta listo */
}

/*
 * i2c1_Recover: destraba el bus I2C1. Apaga el periferico, manda 9 pulsos
 * de reloj a mano por SCL, genera un STOP y vuelve a configurar todo.
 */
void i2c1_Recover(void)
{
	(void)HAL_I2C_DeInit(&hi2c1);            /* Apagar el I2C1 */
	__HAL_RCC_I2C1_FORCE_RESET();            /* Reiniciar sus registros desde el RCC (borra BUSY) */
	__HAL_RCC_I2C1_RELEASE_RESET();

	i2c1_Init();                             /* Pulsos, STOP y configuracion otra vez */
}

/* Explicacion: a veces un dispositivo se queda a mitad de un byte (por
   ruido o porque el micro se reinicio en plena transferencia, por ejemplo
   al cargar un programa nuevo) y deja SDA en 0. El I2C1 ve la linea
   ocupada (bandera BUSY) y no vuelve a transmitir. El reset desde el RCC
   borra la bandera BUSY que se queda pegada en el I2C del STM32F4, y
   i2c1_Init() libera el bus antes de configurarlo. */

/*
 * i2c1_FreeBus: toma SCL y SDA a mano, da 9 pulsos de reloj y un STOP para
 * que cualquier dispositivo que se quedo a mitad de un byte suelte SDA.
 */
static void i2c1_FreeBus(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura de los pines, limpia en 0 */

	__HAL_RCC_GPIOB_CLK_ENABLE();            /* Activar señal reloj de GPIOB */
	gpio.Pin   = GPIO_PIN_8 | GPIO_PIN_9;    /* SCL y SDA */
	gpio.Mode  = GPIO_MODE_OUTPUT_OD;        /* Salidas de colector abierto, manejadas a mano */
	gpio.Pull  = GPIO_NOPULL;                /* Las pull-ups estan en los modulos */
	gpio.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(GPIOB, &gpio);             /* Aplicar la configuracion */
	HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET);   /* Soltar SDA */
	for (uint32_t i = 0U; i < 9U; i++) {                  /* 9 pulsos de reloj */
		HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_RESET);
		i2c1_Wait();
		HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_SET);
		i2c1_Wait();
	}
	HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET); /* STOP: SDA baja... */
	i2c1_Wait();
	HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET);   /* ...y sube con SCL en 1 */
	i2c1_Wait();
}

/* Explicacion: si un dispositivo dejo SDA en 0 porque se quedo mandando un
   byte, se le dan pulsos de reloj a mano hasta que lo termine (maximo 8
   bits + el ACK = 9 pulsos) y suelte SDA. Despues un STOP (SDA sube
   mientras SCL esta en 1) deja el bus libre para empezar de cero. */

/*
 * i2c1_LinesHigh: lee los pines SCL y SDA. En reposo los dos deben estar
 * en 1 (las pull-ups los suben). Devuelve true si los dos estan en 1.
 */
bool i2c1_LinesHigh(bool *scl_high, bool *sda_high)
{
	*scl_high = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_8) == GPIO_PIN_SET;   /* Leer SCL (IDR funciona aunque el pin este en AF) */
	*sda_high = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_SET;   /* Leer SDA */
	return *scl_high && *sda_high;
}

/* Explicacion: el registro IDR de un puerto se puede leer aunque el pin
   este en funcion alterna. Si con el bus quieto una linea se lee en 0, es
   porque nadie la esta subiendo (el modulo no tiene 3V3, el cable esta
   suelto o va a otro pin) o porque algo la tiene pegada a GND. En ese caso
   no tiene sentido buscar dispositivos: es un problema de cables. */

/*
 * i2c1_Wait: espera corta (unos microsegundos) para los pulsos a mano.
 */
static void i2c1_Wait(void)
{
	for (volatile uint32_t i = 0U; i < 40U; i++) {
		/* Solo pasar el tiempo */
	}
}

/*
 * i2c1_IsReady: pregunta si un dispositivo responde en esa direccion.
 * Sirve para saber si la OLED o el sensor estan bien conectados.
 */
bool i2c1_IsReady(uint8_t address)
{
	return HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(address << 1), 2U, I2C1_TIMEOUT_MS) == HAL_OK;   /* true si contesto */
}

/*
 * i2c1_Write: escribe 'length' bytes en el dispositivo, empezando en el registro 'reg'.
 * Devuelve false si el dispositivo no contesto.
 */
bool i2c1_Write(uint8_t address, uint8_t reg, const uint8_t *data, uint16_t length)
{
	return HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(address << 1), reg, I2C_MEMADD_SIZE_8BIT,
							 (uint8_t *)data, length, I2C1_TIMEOUT_MS) == HAL_OK;   /* true si salio bien */
}

/*
 * i2c1_Read: lee 'length' bytes del dispositivo, empezando en el registro 'reg'.
 * Devuelve false si el dispositivo no contesto.
 */
bool i2c1_Read(uint8_t address, uint8_t reg, uint8_t *data, uint16_t length)
{
	return HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(address << 1), reg, I2C_MEMADD_SIZE_8BIT,
							data, length, I2C1_TIMEOUT_MS) == HAL_OK;               /* true si salio bien */
}

/*
 * i2c1_Receive: lee 'length' bytes del dispositivo sin mandar registro antes.
 * Algunos sensores (como el AHT20) entregan la medida asi.
 */
bool i2c1_Receive(uint8_t address, uint8_t *data, uint16_t length)
{
	return HAL_I2C_Master_Receive(&hi2c1, (uint16_t)(address << 1), data, length,
								  I2C1_TIMEOUT_MS) == HAL_OK;                       /* true si salio bien */
}

/* Explicacion: cada dispositivo I2C tiene una direccion de 7 bits (la OLED
   0x3C, el AHT20 0x38). En el cable se manda la direccion corrida un bit
   a la izquierda, y el ultimo bit dice si se va a escribir (0) o a leer
   (1); por eso se pasa "address << 1" a HAL. Mem_Write y Mem_Read mandan
   primero el numero de registro y despues los datos, que es como se habla
   con casi todos los sensores y pantallas. Si el dispositivo no contesta
   en 50 ms, HAL devuelve error y la funcion devuelve false: asi un cable
   suelto no deja el micro trabado. */
