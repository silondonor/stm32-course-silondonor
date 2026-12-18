# Set the minimum version of CMake that can be used
cmake_minimum_required(VERSION 3.20)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Set target definition variables required by the toolchain file
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)

# Set the toolchain file for cross-compilation
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition
project(Dip_Coater)

# Ruta del paquete de firmware STM32Cube (si cambia la version, se cambia aqui)
set(CMSIS_ROOT "$ENV{HOME}/STM32Cube/Repository/STM32Cube_FW_F4_V1.28.3")

# Enable CMake support for ASM and C/CPP languages
enable_language(C ASM)

set(PROJECT_NAME Dip_Coater)

# Create an executable object type
add_executable(${PROJECT_NAME})

# ---- Selector de aplicacion -------------------------------------------
# Un main.c fijo y varias aplicaciones: APP escoge que app.c se compila.
# Cada etapa nueva agrega su nombre en STRINGS y una linea APP_DIR_<nombre>.
set(APP "base" CACHE STRING "Application to build")
set_property(CACHE APP PROPERTY STRINGS base oled ambiente encoder interfaz motor bano)

set(APP_DIR_base     ${CMAKE_SOURCE_DIR}/Core/app_0_base)
set(APP_DIR_oled     ${CMAKE_SOURCE_DIR}/Core/app_1_oled)
set(APP_DIR_ambiente ${CMAKE_SOURCE_DIR}/Core/app_2_ambiente)
set(APP_DIR_encoder  ${CMAKE_SOURCE_DIR}/Core/app_3_encoder)
set(APP_DIR_interfaz ${CMAKE_SOURCE_DIR}/Core/app_4_interfaz)
set(APP_DIR_motor    ${CMAKE_SOURCE_DIR}/Core/app_5_motor)
set(APP_DIR_bano     ${CMAKE_SOURCE_DIR}/Core/app_6_bano)

if(NOT DEFINED APP_DIR_${APP})
    message(FATAL_ERROR "Unknown APP='${APP}': there is no APP_DIR_${APP} line in CMakeLists.txt")
endif()

target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${APP_DIR_${APP}}/app.c)
message(STATUS ">>> Building APP = ${APP}")

# Archivos compartidos por todas las etapas (.c en Core/Src, .h en Core/Inc)
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/Core/Src/system.c
    ${CMAKE_SOURCE_DIR}/Core/Src/heartbeat.c
    ${CMAKE_SOURCE_DIR}/Core/Src/cmd_parser.c
    ${CMAKE_SOURCE_DIR}/Core/Src/commands.c
    ${CMAKE_SOURCE_DIR}/Core/Src/pwm.c
    ${CMAKE_SOURCE_DIR}/Core/Src/uart2.c
    ${CMAKE_SOURCE_DIR}/Core/Src/i2c1.c
    ${CMAKE_SOURCE_DIR}/Core/Src/oled.c
    ${CMAKE_SOURCE_DIR}/Core/Src/aht20.c
    ${CMAKE_SOURCE_DIR}/Core/Src/encoder.c
    ${CMAKE_SOURCE_DIR}/Core/Src/recipe.c
    ${CMAKE_SOURCE_DIR}/Core/Src/axis.c
    ${CMAKE_SOURCE_DIR}/Core/Src/run.c
    ${CMAKE_SOURCE_DIR}/Core/Src/ui.c
    ${CMAKE_SOURCE_DIR}/Core/Src/stepper.c
    ${CMAKE_SOURCE_DIR}/Core/Src/limit.c
    ${CMAKE_SOURCE_DIR}/Core/Src/ds18b20.c
    ${CMAKE_SOURCE_DIR}/Core/Src/heater.c
    ${CMAKE_SOURCE_DIR}/Core/Src/watchdog.c
)

# Include additional CMake files for flags, components, and files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/files.cmake)

# Add sources to executable/library
target_sources(${PROJECT_NAME} PRIVATE
    # Archivos del proyecto (main.c, startup, syscall.c y sysmem.c ya estan
    # en cmake/files.cmake, los pone la extension: no se repiten)
    ${CMAKE_SOURCE_DIR}/Core/Src/stm32f4xx_it.c
    ${CMAKE_SOURCE_DIR}/Core/Src/system_stm32f4xx.c

    # Drivers HAL: una linea por cada archivo copiado
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim_ex.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_iwdg.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_i2c.c
    ${CMAKE_SOURCE_DIR}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_i2c_ex.c
  # User defined sources
)

# Add include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/Core/Inc                             # Aqui esta stm32f4xx_hal_conf.h
    ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc           # Headers de HAL (nuevo)
    ${CMSIS_ROOT}/Drivers/CMSIS/Core/Include                 # Aqui esta core_cm4.h (nucleo Cortex-M4)
    ${CMSIS_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include  # Aqui esta stm32f4xx.h (registros del micro)
  # User defined include directories
)

# Compiler options
target_compile_options(${PROJECT_NAME} PRIVATE
  # User defined compiler options
)

# Add additional defined symbols
target_compile_definitions(${PROJECT_NAME} PRIVATE
STM32F411xE
  # Add additional defined symbols here
)

# Linker options
target_link_options(${PROJECT_NAME} PRIVATE 
  # User defined linker options
)

# Add additional linker search directories
target_link_directories(${PROJECT_NAME} PRIVATE
  # Add additional linker search directories here
)

# Add additional linker libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
  # Add additional linker libraries here
)
