/**
 * main.c - Sintetizator DDS Polifonic (MINIMAL - fara OLED)
 *
 * Focus: USART + Synth + ADC. Fara OLED (elimina I2C lent).
 *
 * Protocol USART:
 *   'A'-'G' (majuscule) -> NOTE ON
 *   'a'-'g' (minuscule) -> NOTE OFF
 *   '1'-'7'             -> NOTE ON (compatibilitate Serial Monitor)
 *   '0' / SPACE         -> ALL NOTES OFF
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include "synth.h"
#include "usart.h"
#include "adc.h"

/* UBRR pentru 38400 baud la F_CPU=16MHz */
#define UART_UBRR  25u

/* Numele notelor pentru debug */
static const char * const note_names[NUM_NOTES] = {
    "DO", "RE", "MI", "FA", "SO", "LA", "SI"
};

/* -----------------------------------------------------------------------
 * Proceseaza un caracter primit prin USART
 * ----------------------------------------------------------------------- */
static void process_uart_char(char c) {
    if (c >= 'A' && c <= 'G') {
        uint8_t note = (uint8_t)(c - 'A');
        synth_note_on(note);
        USART0_print("ON ");
        USART0_print(note_names[note]);
        USART0_print("\r\n");
    }
    else if (c >= 'a' && c <= 'g') {
        uint8_t note = (uint8_t)(c - 'a');
        synth_note_off(note);
    }
    else if (c >= '1' && c <= '7') {
        uint8_t note = (uint8_t)(c - '1');
        synth_note_on(note);
        USART0_print("ON ");
        USART0_print(note_names[note]);
        USART0_print("\r\n");
    }
    else if (c == '0' || c == ' ') {
        for (uint8_t n = 0; n < NUM_NOTES; n++) {
            synth_note_off(n);
        }
    }
}

/* -----------------------------------------------------------------------
 * Main
 * ----------------------------------------------------------------------- */
int main(void) {
    /* Initializare: doar USART + ADC + Synth (fara OLED/I2C) */
    USART0_init(UART_UBRR);
    adc_init();
    synth_init();

    /* Activeaza intreruperile globale */
    sei();

    /* Asteapta stabilizarea PAM8403 */
    _delay_ms(500);

    /* Mesaj scurt de bun venit */
    USART0_print("SYNTH OK\r\n");

    /* Contor pentru ADC (citire la fiecare ~50ms) */
    uint8_t adc_cnt = 0;

    /* ------- MAIN LOOP ------- */
    while (1) {

        /* 1. Verifica USART - PRIORITATE MAXIMA */
        if (USART0_available()) {
            char c = USART0_read();
            process_uart_char(c);
        }

        /* 2. Citeste ADC la interval regulat */
        if (++adc_cnt == 0) {   /* overflow la 256 iteratii */
            uint16_t a0 = adc_read(0);   /* Attack  */
            uint16_t a1 = adc_read(1);   /* Decay   */
            uint16_t a2 = adc_read(2);   /* Sustain */
            uint16_t a3 = adc_read(4);   /* Release */
            uint16_t a6 = adc_read(5);   /* Volume  */

            synth_update_adsr(a0, a1, a2, a3);
            synth_update_volume(a6);
        }
    }

    return 0;
}
