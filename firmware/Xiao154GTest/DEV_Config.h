#pragma once
#include <Arduino.h>
#include <stdint.h>

#define UBYTE uint8_t
#define UWORD uint16_t
#define UDOUBLE uint32_t

// XIAO ESP32C3: D8, D10, D1, D2, D3, D4 respectively.
#define EPD_SCK_PIN 8
#define EPD_MOSI_PIN 10
#define EPD_CS_PIN 3
#define EPD_DC_PIN 4
#define EPD_RST_PIN 5
#define EPD_BUSY_PIN 6

// External eight-pin module: no S3 onboard power-enable pin.
#define D_9PIN 0
#define GPIO_PIN_SET 1
#define GPIO_PIN_RESET 0
#define DEV_Digital_Write(pin, value) digitalWrite(pin, (value) ? HIGH : LOW)
#define DEV_Digital_Read(pin) DEV_Read(pin)
#define DEV_Delay_ms(ms) delay(ms)

UBYTE DEV_Module_Init();
void GPIO_Mode(UWORD pin, UWORD mode);
void DEV_SPI_WriteByte(UBYTE data);
UBYTE DEV_SPI_ReadByte();
void DEV_SPI_Write_nByte(UBYTE *data, UDOUBLE len);
void DEV_Module_Exit();
int DEV_Read(UWORD pin);
extern uint32_t busyLowSamples;
extern uint32_t busyHighSamples;
extern uint32_t busyEdges;
