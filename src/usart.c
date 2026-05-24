/**
 * usart.c - USART0 cu RX polling non-blocant pentru ATmega328P
 *
 * Transmisia (TX): blocanta (polling pe UDRE0).
 * Receptia (RX):  polling non-blocant (verifica RXC0 inainte de citire).
 *
 * Configurare: 38400 baud, 8N1, la F_CPU=16MHz (UBRR=25)
 */

#include <avr/io.h>
#include <stdio.h>
#include "usart.h"

/* -----------------------------------------------------------------------
 * USART0_init - initializare USART (fara RX interrupt)
 * ----------------------------------------------------------------------- */
void USART0_init(unsigned int ubrr)
{
    /* Seteaza baud rate-ul */
    UBRR0H = (unsigned char)(ubrr >> 8);
    UBRR0L = (unsigned char)ubrr;

    /* Porneste transmitatorul SI receptorul (fara RXCIE0!) */
    UCSR0B = (1 << RXEN0) | (1 << TXEN0);

    /* Seteaza formatul frame-ului: 8 biti de date, 1 bit de stop, fara paritate */
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
}

/* -----------------------------------------------------------------------
 * USART0_available - verifica daca exista date de citit (non-blocant)
 * Returneaza 1 daca exista un caracter in buffer, 0 altfel.
 * ----------------------------------------------------------------------- */
uint8_t USART0_available(void)
{
    return (UCSR0A & (1 << RXC0)) ? 1 : 0;
}

/* -----------------------------------------------------------------------
 * USART0_read - citeste un caracter (non-blocant)
 * ATENTIE: apeleaza doar daca USART0_available() a returnat 1!
 * Returneaza '\0' daca nu sunt date disponibile.
 * ----------------------------------------------------------------------- */
char USART0_read(void)
{
    if (!(UCSR0A & (1 << RXC0))) return '\0';
    return (char)UDR0;
}

/* -----------------------------------------------------------------------
 * USART0_receive - citeste un caracter (BLOCANT - asteapta pana primeste)
 * ----------------------------------------------------------------------- */
char USART0_receive(void)
{
    while (!(UCSR0A & (1 << RXC0)));
    return (char)UDR0;
}

/* -----------------------------------------------------------------------
 * Functii de transmisie
 * ----------------------------------------------------------------------- */

void USART0_transmit(char data)
{
    /* Asteapta pana bufferul e gol */
    while (!(UCSR0A & (1 << UDRE0)));

    /* Pune datele in buffer; transmisia porneste automat */
    UDR0 = data;
}

void USART0_print(const char *data)
{
    while (*data != '\0')
        USART0_transmit(*data++);
}

void transmit_hex(uint8_t val)
{
    const char hex_chars[] = "0123456789ABCDEF";
    USART0_transmit('0');
    USART0_transmit('x');
    USART0_transmit(hex_chars[(val >> 4) & 0x0F]);
    USART0_transmit(hex_chars[val & 0x0F]);
}

void USART0_print_int(uint16_t val)
{
    char buffer[6];     /* max "65535" + '\0' */
    sprintf(buffer, "%u", val);
    USART0_print(buffer);
}