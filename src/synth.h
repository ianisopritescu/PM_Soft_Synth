/**
 * synth.h - Sintetizator DDS Polifonic cu ADSR pentru ATmega328P
 *
 * Arhitectura:
 *  - DDS (Direct Digital Synthesis) cu tabel sinus de 256 esantioane (uint8_t)
 *  - 4 voci simultane (MAX_VOICES) cu voice stealing
 *  - Timer1 in Fast PWM 9-bit pe OC1A (PB1), frecventa samplingului = 31250 Hz
 *    TOP=511, f_pwm = 16MHz / 512 = 31250 Hz
 *    Avantaje fata de 8-bit: +6dB SNR, 512 cicluri CPU per esantion
 *  - Timer2 pentru tickuri ADSR (1ms)
 *  - Modulatia amplitudinii ADSR prin aritmetica fixed-point (fara float)
 *
 * Mapare pini:
 *  PB1 (OC1A)  -> iesire audio PWM 9-bit
 *  PC0 (ADC0)  -> Attack   (potentiometru)
 *  PC1 (ADC1)  -> Decay    (potentiometru)
 *  PC2 (ADC2)  -> Sustain  (potentiometru)
 *  PC4 (ADC4)  -> Release  (potentiometru)
 *  PC5 (ADC5)  -> Volume   (potentiometru)
 */

#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>

/* -----------------------------------------------------------------------
 * Parametri DDS (9-bit Fast PWM)
 * f_sample = F_CPU / (TOP+1) = 16MHz / 512 = 31250 Hz
 * Acumulatorul de faza este pe 16 biti.
 * phase_increment = round(f_nota * 65536 / f_sample)
 * ----------------------------------------------------------------------- */
#define SAMPLE_RATE   31250UL
#define PHASE_BITS    16
#define PHASE_MAX     65536UL

/* Centrul PWM 9-bit: 50% duty = tensiune medie = VREF PAM8403 */
#define PWM_CENTER    255u

/* -----------------------------------------------------------------------
 * Polifonie: 4 voci simultane
 * La 31250 Hz avem 512 cicluri CPU per esantion.
 * 4 voci * ~40 cicluri = ~160 cicluri + overhead = ~200 cicluri (39%)
 * ----------------------------------------------------------------------- */
#define MAX_VOICES    4u

/* -----------------------------------------------------------------------
 * 7 note (DO RE MI FA SOL LA SI) = C4..B4
 * phase_increment = round(f * 65536 / 31250)
 *
 * C4=261.63 Hz -> 261.63 * 65536 / 31250 = 548.06 -> 548
 * D4=293.66 Hz -> 293.66 * 65536 / 31250 = 615.29 -> 615
 * E4=329.63 Hz -> 329.63 * 65536 / 31250 = 690.65 -> 691
 * F4=349.23 Hz -> 349.23 * 65536 / 31250 = 731.70 -> 732
 * G4=392.00 Hz -> 392.00 * 65536 / 31250 = 821.87 -> 822
 * A4=440.00 Hz -> 440.00 * 65536 / 31250 = 922.94 -> 923
 * B4=493.88 Hz -> 493.88 * 65536 / 31250 = 1035.89 -> 1036
 * ----------------------------------------------------------------------- */
#define NOTE_C4_INC   548u
#define NOTE_D4_INC   615u
#define NOTE_E4_INC   691u
#define NOTE_F4_INC   732u
#define NOTE_G4_INC   822u
#define NOTE_A4_INC   923u
#define NOTE_B4_INC   1036u

#define NUM_NOTES     7u
#define NOTE_NONE     0xFFu   /* nicio nota asignata */

/* -----------------------------------------------------------------------
 * ADSR - timpi maximi (in ms)
 * Potentiometrul 0 -> 0ms, 1023 -> MAX_ms
 * ----------------------------------------------------------------------- */
#define ATTACK_MAX_MS   2000u
#define DECAY_MAX_MS    2000u
#define RELEASE_MAX_MS  3000u

/* Sustain e nivel (0..255) nu timp */
#define SUSTAIN_MIN      10u
#define SUSTAIN_MAX     255u

/* -----------------------------------------------------------------------
 * Stari ADSR
 * ----------------------------------------------------------------------- */
typedef enum {
    ENV_IDLE = 0,
    ENV_ATTACK,
    ENV_DECAY,
    ENV_SUSTAIN,
    ENV_RELEASE
} EnvState;

/* -----------------------------------------------------------------------
 * Structura unei voci individuale
 * ----------------------------------------------------------------------- */
typedef struct {
    uint16_t phase_acc;       /* acumulator de faza DDS 16-bit */
    uint16_t phase_inc;       /* incrementul de faza (determina nota) */
    EnvState env_state;       /* starea ADSR curenta */
    uint16_t env_level;       /* nivel envelope Q8.8 fixed-point */
    uint8_t  note_idx;        /* indexul notei (0-6), NOTE_NONE = liber */
    uint8_t  age;             /* varsta vocii pentru voice stealing */
} Voice;

/* -----------------------------------------------------------------------
 * Structura globala a sintetizatorului
 * ----------------------------------------------------------------------- */
typedef struct {
    /* Cele 4 voci polifonice */
    Voice voices[MAX_VOICES];

    /* Parametri ADSR comuni tuturor vocilor */
    uint16_t attack_rate;     /* crestere /ms in Q8.8 fixed-point */
    uint16_t decay_rate;      /* scadere /ms in Q8.8 fixed-point */
    uint8_t  sustain_level;   /* nivel sustain 0..255 */
    uint16_t release_rate;    /* scadere /ms in Q8.8 fixed-point */

    /* Volume global (0..255) */
    uint8_t  volume;

    /* Counter global de varsta (incrementat la fiecare note_on) */
    uint8_t  age_counter;
} Synth;

/* Variabila globala - accesata din ISR si main */
extern volatile Synth g_synth;

/* -----------------------------------------------------------------------
 * API public
 * ----------------------------------------------------------------------- */
void synth_init(void);

/* Porneste nota note_idx (0=DO .. 6=SI). Aloca o voce libera sau fura
 * cea mai veche daca toate sunt ocupate. */
void synth_note_on(uint8_t note_idx);

/* Opreste nota note_idx (0=DO .. 6=SI). Pune vocea care canta acea nota
 * in faza RELEASE. Daca nota nu e activa, nu face nimic. */
void synth_note_off(uint8_t note_idx);

/* Actualizeaza parametrii ADSR din valorile ADC (0..1023) */
void synth_update_adsr(uint16_t adc_attack, uint16_t adc_decay,
                       uint16_t adc_sustain, uint16_t adc_release);

/* Actualizeaza volumul global din ADC (0..1023) */
void synth_update_volume(uint16_t adc_vol);

/* Returneaza un bitmask cu notele active (bit 0 = DO, bit 6 = SI) */
uint8_t synth_get_active_notes(void);

#endif /* SYNTH_H */
