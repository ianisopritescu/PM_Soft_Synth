#ifndef ADC_H_
#define ADC_H_

#include <avr/io.h>
#include <stdio.h>

void adc_init();

uint16_t adc_read(uint8_t channel);


#endif // ADC_H_