#ifndef I2C_H_
#define I2C_H_

#include <avr/io.h>
#include <stdio.h>
#include <usart.h>


void i2c_init();
void i2c_start();
void i2c_stop();
void i2c_write(uint8_t data);

#endif // I2C_H_
