#include "i2c.h"
#include <util/delay.h>

void i2c_init() {
    TWBR = 72; // SCL la 100kHz pentru 16MHz CPU
    TWSR = 0;  // Prescaler 1
}

void i2c_start() {
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    while (!(TWCR & (1 << TWINT)));
}

void i2c_stop() {
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);
}

void i2c_write(uint8_t data) {
    TWDR = data;
    TWCR = (1 << TWINT) | (1 << TWEN);
    while (!(TWCR & (1 << TWINT)));
}

void scan_i2c_and_report() {
    USART0_print("\r\nIncepere scanare magistrala I2C...\r\n");
    uint8_t found_count = 0;

    for (uint8_t addr = 1; addr < 127; addr++) {
        i2c_start();
        
        TWDR = (addr << 1); // SLA+W
        TWCR = (1 << TWINT) | (1 << TWEN);
        while (!(TWCR & (1 << TWINT)));

        // Verificam registrul de status (0x18 = ACK primit de la slave)
        if ((TWSR & 0xF8) == 0x18) {
            USART0_print("Dispozitiv gasit la adresa: ");
            transmit_hex(addr);
            USART0_print("\r\n");
            found_count++;
        }
        i2c_stop();
        _delay_ms(5);
    }

    if (found_count == 0) {
        USART0_print("Nu s-a gasit niciun dispozitiv.\r\n");
    } else {
        USART0_print("Scanare finalizata cu succes.\r\n");
    }
}