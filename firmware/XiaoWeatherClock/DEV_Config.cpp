/*****************************************************************************
* | File      	:   DEV_Config.c
* | Author      :   Waveshare team
* | Function    :   Hardware underlying interface
* | Info        :
*----------------
* |	This version:   V1.0
* | Date        :   2020-02-19
* | Info        :
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documnetation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to  whom the Software is
# furished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS OR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
#
******************************************************************************/
// XIAO adaptation: use the external module's hardware SPI protocol, with
// explicit pins and a conservative clock. No S3 power-enable GPIO is used.
#include "DEV_Config.h"
#include <SPI.h>
static bool spiReady = false;

UBYTE DEV_Module_Init(void) {
    pinMode(EPD_BUSY_PIN, INPUT);
    pinMode(EPD_RST_PIN, OUTPUT);
    pinMode(EPD_DC_PIN, OUTPUT);
    pinMode(EPD_CS_PIN, OUTPUT);
    digitalWrite(EPD_CS_PIN, HIGH);
    if (!spiReady) {
        SPI.begin(EPD_SCK_PIN, -1, EPD_MOSI_PIN, -1);
        spiReady = true;
    }
    return 0;
}
void DEV_SPI_Begin(void) {
    SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
}
void DEV_SPI_End(void) { SPI.endTransaction(); }
void GPIO_Mode(UWORD pin, UWORD mode) { pinMode(pin, mode == 0 ? INPUT : OUTPUT); }
void DEV_SPI_WriteByte(UBYTE data) {
    // CS/DC are asserted by the display driver. Hold setup and hold times
    // explicitly rather than depending on software-loop instruction timing.
    delayMicroseconds(2);
    SPI.transfer(data);
    delayMicroseconds(2);
}
UBYTE DEV_SPI_ReadByte(void) { return SPI.transfer(0); }
void DEV_SPI_Write_nByte(UBYTE *data, UDOUBLE len) {
    for (UDOUBLE i = 0; i < len; ++i) DEV_SPI_WriteByte(data[i]);
}
void DEV_Module_Exit(void) {
    if (spiReady) { SPI.end(); spiReady = false; }
    digitalWrite(EPD_RST_PIN, LOW);
}
