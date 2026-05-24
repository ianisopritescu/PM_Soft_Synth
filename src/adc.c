#include "adc.h"

void adc_init() {
    // Referința: AVCC cu condensator extern la AREF (REFS0=1, REFS1=0)
    ADMUX = (1 << REFS0);
    
    // Activează ADC (ADEN) și setează Prescaler la 128 (16MHz / 128 = 125kHz)
    // ADPS2, ADPS1, ADPS0 setate pe 1
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
}

uint16_t adc_read(uint8_t channel) {
    // Curățăm pinii de selecție (MUX0-3) și setăm canalul dorit
    // Protejăm biții de referință REFS0/1 prin mascarea cu 0xF0
    ADMUX = (ADMUX & 0xF0) | (channel & 0x0F);
    
    // Pornim conversia (ADC Start Conversion)
    ADCSRA |= (1 << ADSC);
    
    // Așteptăm până când conversia este gata (ADSC devine 0)
    while (ADCSRA & (1 << ADSC));
    
    // Returnăm rezultatul pe 10 biți
    return ADC;
}