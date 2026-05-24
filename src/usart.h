#ifndef USART_H_
#define USART_H_

#include <avr/io.h>
#include <stdint.h>

/* Initializare USART (polling, fara interrupt RX) */
void USART0_init(unsigned int ubrr);

/* Transmite un caracter (blocant) */
void USART0_transmit(char data);

/* Transmite un sir de caractere */
void USART0_print(const char *data);

/* Transmite o valoare in hex (ex: "0x3C") */
void transmit_hex(uint8_t val);

/* Transmite un numar intreg ca sir ASCII */
void USART0_print_int(uint16_t val);

/* Verifica daca exista date de citit (non-blocant). 1=da, 0=nu */
uint8_t USART0_available(void);

/* Citeste un caracter (non-blocant). Returneaza '\0' daca nu sunt date. */
char USART0_read(void);

/* Citeste un caracter (BLOCANT - asteapta pana primeste) */
char USART0_receive(void);

#endif /* USART_H_ */
