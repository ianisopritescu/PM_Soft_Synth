/**
 * synth.c - Motor DDS Polifonic cu ADSR pentru ATmega328P
 *
 * Timer1: Fast PWM 9-bit pe OC1A (PB1)
 *   WGM11=1, WGM12=1, no prescaler -> f_pwm = 16MHz / 512 = 31250 Hz
 *   ISR TIMER1_OVF: genereaza esantionul PWM la fiecare ciclu (4 voci)
 *
 * Timer2: CTC, prescaler 64, OCR2A=249 -> ISR la 1000 Hz (tick ADSR 1ms)
 *
 * DDS: acumulator de faza 16-bit per voce, tabel sinus 256 esantioane PROGMEM
 * ADSR: fixed-point Q8.8 (env_level >> 8 = nivel real 0..255)
 * Mixare: suma 4 voci * volum >> 9 -> OCR1A 9-bit centrat la 255
 *
 * Fara virgula mobila - optimizat pentru AVR fara FPU.
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include "synth.h"

/* -----------------------------------------------------------------------
 * Tabel sinus: 256 esantioane uint8_t, centrat la 128
 * sin(2*pi*i/256)*127 + 128, i=0..255
 * Stocat in Flash pentru a economisi SRAM.
 * ----------------------------------------------------------------------- */
static const uint8_t PROGMEM sine_table[256] = {
    128,131,134,137,140,143,146,149,152,155,158,162,165,167,170,173,
    176,179,182,185,188,190,193,196,198,201,203,206,208,211,213,215,
    218,220,222,224,226,228,230,232,234,235,237,238,240,241,243,244,
    245,246,248,249,250,250,251,252,253,253,254,254,254,255,255,255,
    255,255,255,255,254,254,254,253,253,252,251,250,250,249,248,246,
    245,244,243,241,240,238,237,235,234,232,230,228,226,224,222,220,
    218,215,213,211,208,206,203,201,198,196,193,190,188,185,182,179,
    176,173,170,167,165,162,158,155,152,149,146,143,140,137,134,131,
    128,125,122,119,116,113,110,107,104,101, 98, 94, 91, 89, 86, 83,
     80, 77, 74, 71, 68, 66, 63, 60, 58, 55, 53, 50, 48, 45, 43, 41,
     38, 36, 34, 32, 30, 28, 26, 24, 22, 21, 19, 18, 16, 15, 13, 12,
     11, 10,  8,  7,  6,  6,  5,  4,  3,  3,  2,  2,  2,  1,  1,  1,
      1,  1,  1,  1,  2,  2,  2,  3,  3,  4,  5,  6,  6,  7,  8, 10,
     11, 12, 13, 15, 16, 18, 19, 21, 22, 24, 26, 28, 30, 32, 34, 36,
     38, 41, 43, 45, 48, 50, 53, 55, 58, 60, 63, 66, 68, 71, 74, 77,
     80, 83, 86, 89, 91, 94, 98,101,104,107,110,113,116,119,122,125
};

/* Incrementele de faza precalculate pentru cele 7 note (PROGMEM) */
static const uint16_t PROGMEM note_increments[NUM_NOTES] = {
    NOTE_C4_INC, NOTE_D4_INC, NOTE_E4_INC, NOTE_F4_INC,
    NOTE_G4_INC, NOTE_A4_INC, NOTE_B4_INC
};

/* Variabila globala a sintetizatorului - accesata din ISR si main */
volatile Synth g_synth;

/* -----------------------------------------------------------------------
 * Calcul rata ADSR in format Q8.8 fixed-point
 * Nivel complet = 255, stocat ca 0xFF00 in Q8.8
 * Rate = 0xFF00 / timp_ms = 65280 / timp_ms
 * ----------------------------------------------------------------------- */
static uint16_t calc_rate(uint16_t time_ms) {
    if (time_ms == 0) return 0xFFFFu;   /* instant */
    uint32_t r = 65280UL / (uint32_t)time_ms;
    if (r > 0xFFFFu) r = 0xFFFFu;
    if (r == 0) r = 1;                  /* minim 1 - sa nu ramana blocat */
    return (uint16_t)r;
}

/* -----------------------------------------------------------------------
 * synth_init - configureaza Timer1 (PWM audio 9-bit) si Timer2 (tick ADSR)
 * ----------------------------------------------------------------------- */
void synth_init(void) {
    /* PB1 ca iesire (OC1A) */
    DDRB |= (1 << DDB1);

    /* Timer1: Fast PWM 9-bit, non-inverting pe OC1A, no prescaler
     *
     * WGM13:10 = 0110 -> Fast PWM 9-bit (TOP = 0x1FF = 511)
     *   WGM11=1 (in TCCR1A), WGM12=1 (in TCCR1B)
     *   WGM10=0, WGM13=0
     *
     * COM1A1=1, COM1A0=0 -> OC1A non-inverting
     * CS10=1 -> no prescaler (f_clk = 16 MHz)
     *
     * f_pwm = 16MHz / 512 = 31250 Hz
     *
     * PWM mereu pornit: IDLE cu OCR1A=255 = 50% duty = ~2.5V medie = VREF
     * -> zero curent DC prin condensatorul de cuplaj -> zero poc
     */
    TCCR1A = (1 << COM1A1) | (1 << WGM11);
    TCCR1B = (1 << WGM12)  | (1 << CS10);
    OCR1A  = PWM_CENTER;    /* porneste la mijloc = 50% duty = 0V audio */
    TIMSK1 = (1 << TOIE1);  /* interrupt la overflow */

    /* Timer2: CTC, prescaler=64, OCR2A=249 -> 1000 Hz (1ms tick ADSR)
     * f_tick = 16MHz / (64 * 250) = 1000 Hz */
    TCCR2A = (1 << WGM21);
    TCCR2B = (1 << CS22);       /* prescaler 64 */
    OCR2A  = 249;
    TIMSK2 = (1 << OCIE2A);

    /* Initializare voci - toate IDLE */
    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        g_synth.voices[v].phase_acc = 0;
        g_synth.voices[v].phase_inc = 0;
        g_synth.voices[v].env_state = ENV_IDLE;
        g_synth.voices[v].env_level = 0;
        g_synth.voices[v].note_idx  = NOTE_NONE;
        g_synth.voices[v].age       = 0;
    }

    /* Parametri ADSR default - sunet placut tip "music box" */
    g_synth.attack_rate   = calc_rate(15);
    g_synth.decay_rate    = calc_rate(200);
    g_synth.sustain_level = 180;
    g_synth.release_rate  = calc_rate(300);
    g_synth.volume        = 200;
    g_synth.age_counter   = 0;
}

/* -----------------------------------------------------------------------
 * synth_note_on - porneste nota si intra in faza ATTACK
 *
 * Strategie de alocare:
 *   1. Daca nota este deja activa pe o voce, re-trigger (reset ATTACK)
 *   2. Cauta prima voce IDLE (libera)
 *   3. Daca toate sunt ocupate, fura vocea cu cea mai mare varsta
 * ----------------------------------------------------------------------- */
void synth_note_on(uint8_t note_idx) {
    if (note_idx >= NUM_NOTES) return;

    uint16_t inc = pgm_read_word(&note_increments[note_idx]);
    volatile Voice *target = (volatile Voice *)0;    /* NULL */

    cli();

    /* 1. Verifica daca nota e deja activa -> re-trigger */
    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        if (g_synth.voices[v].note_idx == note_idx &&
            g_synth.voices[v].env_state != ENV_IDLE) {
            target = &g_synth.voices[v];
            break;
        }
    }

    /* 2. Cauta voce libera (IDLE) */
    if (!target) {
        for (uint8_t v = 0; v < MAX_VOICES; v++) {
            if (g_synth.voices[v].env_state == ENV_IDLE) {
                target = &g_synth.voices[v];
                break;
            }
        }
    }

    /* 3. Voice stealing: fura cea mai veche voce */
    if (!target) {
        uint8_t oldest_age = 0;
        uint8_t oldest_idx = 0;
        for (uint8_t v = 0; v < MAX_VOICES; v++) {
            /* Varsta relativa: cat de mult in urma e fata de counter-ul curent
             * Folosim scadere modulara uint8_t pentru wrap-around corect */
            uint8_t rel_age = g_synth.age_counter - g_synth.voices[v].age;
            if (rel_age >= oldest_age) {
                oldest_age = rel_age;
                oldest_idx = v;
            }
        }
        target = &g_synth.voices[oldest_idx];
    }

    /* Configureaza vocea */
    target->phase_acc = 0;          /* reset faza pentru atac curat */
    target->phase_inc = inc;
    target->env_state = ENV_ATTACK;
    /* NU resetam env_level la 0 daca vocea era deja activa
     * -> permite re-trigger fara poc (attack porneste din nivelul curent) */
    if (target->note_idx == NOTE_NONE || target->note_idx != note_idx) {
        target->env_level = 0;      /* nota noua -> porneste de la 0 */
    }
    target->note_idx  = note_idx;
    target->age       = g_synth.age_counter;
    g_synth.age_counter++;

    sei();
}

/* -----------------------------------------------------------------------
 * synth_note_off - trece vocea cu nota specificata in faza RELEASE
 * ----------------------------------------------------------------------- */
void synth_note_off(uint8_t note_idx) {
    if (note_idx >= NUM_NOTES) return;

    cli();
    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        if (g_synth.voices[v].note_idx == note_idx &&
            g_synth.voices[v].env_state != ENV_IDLE) {
            g_synth.voices[v].env_state = ENV_RELEASE;
            break;  /* o singura voce per nota */
        }
    }
    sei();
}

/* -----------------------------------------------------------------------
 * synth_update_adsr - recalculeaza ratele din valorile ADC (0..1023)
 * ----------------------------------------------------------------------- */
void synth_update_adsr(uint16_t adc_attack, uint16_t adc_decay,
                       uint16_t adc_sustain, uint16_t adc_release) {
    /* Mapare ADC 0..1023 -> timp 0..MAX_ms */
    uint16_t t_atk = (uint16_t)((uint32_t)adc_attack  * ATTACK_MAX_MS  / 1023u);
    uint16_t t_dcy = (uint16_t)((uint32_t)adc_decay   * DECAY_MAX_MS   / 1023u);
    uint16_t t_rel = (uint16_t)((uint32_t)adc_release * RELEASE_MAX_MS / 1023u);

    /* Sustain: mapare ADC -> nivel 10..255 */
    uint8_t  s_lvl = (uint8_t)(SUSTAIN_MIN +
        (uint16_t)((uint32_t)adc_sustain * (SUSTAIN_MAX - SUSTAIN_MIN) / 1023u));

    cli();
    g_synth.attack_rate   = calc_rate(t_atk);
    g_synth.decay_rate    = calc_rate(t_dcy);
    g_synth.sustain_level = s_lvl;
    g_synth.release_rate  = calc_rate(t_rel);
    sei();
}

/* -----------------------------------------------------------------------
 * synth_update_volume - actualizeaza volumul din ADC (0..1023 -> 0..255)
 * ----------------------------------------------------------------------- */
void synth_update_volume(uint16_t adc_vol) {
    g_synth.volume = (uint8_t)(adc_vol >> 2);
}

/* -----------------------------------------------------------------------
 * synth_get_active_notes - returneaza bitmask cu notele active
 * Bit 0 = DO (C4), Bit 1 = RE (D4), ... Bit 6 = SI (B4)
 * ----------------------------------------------------------------------- */
uint8_t synth_get_active_notes(void) {
    uint8_t mask = 0;
    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        uint8_t idx = g_synth.voices[v].note_idx;
        if (idx < NUM_NOTES && g_synth.voices[v].env_state != ENV_IDLE) {
            mask |= (uint8_t)(1u << idx);
        }
    }
    return mask;
}

/* -----------------------------------------------------------------------
 * adsr_tick_voice - avanseaza ADSR pentru o singura voce
 * Apelata din ISR Timer2 la fiecare 1ms.
 * ----------------------------------------------------------------------- */
static void adsr_tick_voice(volatile Voice *vp) {
    switch (vp->env_state) {

    case ENV_ATTACK:
        if ((uint32_t)vp->env_level + g_synth.attack_rate >= 0xFF00u) {
            vp->env_level = 0xFF00u;        /* nivel maxim atins */
            vp->env_state = ENV_DECAY;
        } else {
            vp->env_level += g_synth.attack_rate;
        }
        break;

    case ENV_DECAY: {
        uint16_t sustain_fp = (uint16_t)g_synth.sustain_level << 8;
        if (vp->env_level <= sustain_fp + g_synth.decay_rate) {
            vp->env_level = sustain_fp;
            vp->env_state = ENV_SUSTAIN;
        } else {
            vp->env_level -= g_synth.decay_rate;
        }
        break;
    }

    case ENV_SUSTAIN:
        /* Mentine nivelul sustain - se schimba doar daca potentiometrul se misca */
        vp->env_level = (uint16_t)g_synth.sustain_level << 8;
        break;

    case ENV_RELEASE:
        if (vp->env_level <= g_synth.release_rate) {
            vp->env_level = 0;
            vp->env_state = ENV_IDLE;
            vp->phase_inc = 0;
            vp->note_idx  = NOTE_NONE;
        } else {
            vp->env_level -= g_synth.release_rate;
        }
        break;

    case ENV_IDLE:
    default:
        break;
    }
}

/* -----------------------------------------------------------------------
 * ISR Timer1 Overflow - SAMPLE RATE ISR la 31250 Hz
 *
 * Genereaza un esantion PWM 9-bit per ciclu:
 *   1. Itereaza cele 4 voci
 *   2. Per voce: avanseaza faza, citeste sinus, aplica envelope
 *   3. Sumeaza toate vocile
 *   4. Aplica volumul global
 *   5. Clamp la ±255 si centreaza la 255
 *   6. Scrie OCR1A (9-bit: 0..511)
 *
 * Buget: ~200 cicluri din 512 disponibile (39%)
 * ----------------------------------------------------------------------- */
ISR(TIMER1_OVF_vect) {
    int16_t mix = 0;

    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        volatile Voice *vp = &g_synth.voices[v];

        if (vp->env_state == ENV_IDLE) continue;

        /* Avanseaza acumulatorul de faza DDS */
        vp->phase_acc += vp->phase_inc;

        /* Citeste esantionul sinus din Flash (MSB = index in tabel 256) */
        uint8_t idx    = (uint8_t)(vp->phase_acc >> 8);
        uint8_t sample = pgm_read_byte(&sine_table[idx]);

        /* Extrage nivelul envelope (MSB din Q8.8) */
        uint8_t env = (uint8_t)(vp->env_level >> 8);

        /* Centram sinusoida la 0 si aplicam envelope:
         * centered: [-128, +127]
         * dupa envelope: [-128, +127] (scalat proportional) */
        int16_t centered = (int16_t)sample - 128;
        int16_t voice_out = (centered * (int16_t)env) >> 8;

        mix += voice_out;
    }

    /* mix range: [-512, +508] (4 voci * [-128,+127])
     *
     * Aplicam volumul global si scalam la domeniul 9-bit:
     * (mix * volume) >> 9 combina:
     *   - atenuare per voce (÷4 pentru 4 voci)
     *   - scalare volum (÷256 din inmultirea cu 0..255)
     *   => ÷512 total = >> 9
     * Rezultat: [-255, +253] -> incape in ±255 */
    int16_t vol = (int16_t)g_synth.volume;
    int16_t out = ((int32_t)mix * vol) >> 9;

    /* Clamp la domeniul 9-bit centrat */
    if (out > 255)  out = 255;
    if (out < -255) out = -255;

    /* Scrie OCR1A: centru (255) + semnal audio
     * Range: [0, 510] ⊂ [0, 511] (TOP 9-bit) */
    OCR1A = (uint16_t)(PWM_CENTER + out);
}

/* -----------------------------------------------------------------------
 * ISR Timer2 Compare Match A - ADSR TICK la 1000 Hz
 * Avanseaza envelope-ul pentru fiecare voce activa.
 * ----------------------------------------------------------------------- */
ISR(TIMER2_COMPA_vect) {
    for (uint8_t v = 0; v < MAX_VOICES; v++) {
        if (g_synth.voices[v].env_state != ENV_IDLE) {
            adsr_tick_voice(&g_synth.voices[v]);
        }
    }
}
