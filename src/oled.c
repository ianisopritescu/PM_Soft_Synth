#include "oled.h"

void oled_command(uint8_t cmd) {
    i2c_start();
    i2c_write(OLED_ADDR);
    i2c_write(0x00); // Co = 0, D/C# = 0 -> Urmează o comandă
    i2c_write(cmd);
    i2c_stop();
}

void oled_init(void) {
    _delay_ms(200); // Așteptare lungă pentru stabilizare tensiune

    oled_command(0xAE); // Display OFF

    // --- Secvența specifică SH1106 pentru Charge Pump ---
    oled_command(0x8D); // Charge Pump pentru SSD1306
    oled_command(0x14); // Enable

    oled_command(0xA1); // Segment Re-map (Horizontal flip)
    oled_command(0xC8); // COM Output Scan Direction (Vertical flip)
    
    oled_command(0xA8); // Set Multiplex Ratio
    oled_command(0x3F); // 1/64 duty

    oled_command(0xD3); // Set Display Offset
    oled_command(0x00);

    oled_command(0xD5); // Set Display Clock Divide Ratio
    oled_command(0x80);

    oled_command(0xD9); // Set Pre-charge Period
    oled_command(0x22);

    oled_command(0xDA); // Set COM Pins Hardware Configuration
    oled_command(0x12);

    oled_command(0xDB); // Set VCOMH Deselect Level
    oled_command(0x40);

    oled_command(0x81); // Set Contrast
    oled_command(0xCF); // Contrast ridicat

    oled_command(0xA6); // Normal Display mode (nu inversat)
    oled_command(0xA4); // Resume to RAM content (NU 0xA5 care bloca ecranul)

    oled_command(0xAF); // Display ON
    _delay_ms(100);
}

const uint8_t font5x7[95][5] = {
    ['0'-32] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
    ['1'-32] = {0x00, 0x42, 0x7F, 0x40, 0x00},
    ['2'-32] = {0x42, 0x61, 0x51, 0x49, 0x46},
    ['3'-32] = {0x21, 0x41, 0x45, 0x4B, 0x31},
    ['4'-32] = {0x18, 0x14, 0x12, 0x7F, 0x10},
    ['5'-32] = {0x27, 0x45, 0x45, 0x45, 0x39},
    ['6'-32] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
    ['7'-32] = {0x01, 0x71, 0x09, 0x05, 0x03},
    ['8'-32] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9'-32] = {0x06, 0x49, 0x49, 0x29, 0x1E},
    ['P'-32] = {0x7F, 0x09, 0x09, 0x09, 0x06},
    ['T'-32] = {0x01, 0x01, 0x7F, 0x01, 0x01},
    ['O'-32] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['V'-32] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
    [':'-32] = {0x00, 0x36, 0x36, 0x00, 0x00},
    ['S'-32] = {0x46, 0x49, 0x49, 0x49, 0x31},
    ['A'-32] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
    ['X'-32] = {0x63, 0x14, 0x08, 0x14, 0x63},
    ['F'-32] = {0x7F, 0x09, 0x09, 0x09, 0x01},
    ['N'-32] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['B'-32] = {0x7F, 0x49, 0x49, 0x49, 0x36},
    ['C'-32] = {0x3E, 0x41, 0x41, 0x41, 0x22},
    ['D'-32] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
    ['E'-32] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['G'-32] = {0x3E, 0x41, 0x49, 0x49, 0x3A},
    ['H'-32] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I'-32] = {0x00, 0x41, 0x7F, 0x41, 0x00},
    ['L'-32] = {0x7F, 0x40, 0x40, 0x40, 0x40},
    ['M'-32] = {0x7F, 0x02, 0x04, 0x02, 0x7F},
    ['R'-32] = {0x7F, 0x09, 0x19, 0x29, 0x46},
    ['z'-32] = {0x43, 0x61, 0x51, 0x49, 0x47},
    [' '-32] = {0x00, 0x00, 0x00, 0x00, 0x00},
    ['!'-32] = {0x00, 0x00, 0x5F, 0x00, 0x00}
};


void oled_clear(void) {
    for (uint8_t page = 0; page < 8; page++) {
        oled_command(0xB0 + page); // Seteaza pagina
        oled_command(0x02);        // Coloana Low (offset 2px pt SH1106)
        oled_command(0x10);        // Coloana High
        
        for (uint8_t i = 0; i < 132; i++) {
            i2c_start();
            i2c_write(OLED_ADDR);
            i2c_write(0x40); // Mod Date
            i2c_write(0x00); // Stingem toti pixelii
            i2c_stop();
        }
    }
}


void oled_putchar(char c, uint8_t page, uint8_t col) {
    if (c < 32 || c > 126) return; // Ignorăm caracterele pe care nu le avem în font

    // Pentru SH1106, adăugăm un offset de 2 pixeli ca să centrăm imaginea
    uint8_t actual_col = col + 2; 

    // 1. Setăm Pagina (Rândul)
    oled_command(0xB0 + page);

    // 2. Setăm coloana (partea de jos - Low Nibble)
    // Masca 0x0F extrage ultimii 4 biți
    oled_command(0x00 + (actual_col & 0x0F));

    // 3. Setăm coloana (partea de sus - High Nibble)
    // Masca 0xF0 extrage primii 4 biți, apoi îi mutăm la dreapta
    oled_command(0x10 + (actual_col >> 4));

    // 4. Trimitem datele grafice (cele 5 coloane de pixeli ale literei)
    i2c_start();
    i2c_write(OLED_ADDR);
    i2c_write(0x40); // Mod Date
    
    for (uint8_t i = 0; i < 5; i++) {
        i2c_write(font5x7[c - 32][i]);
    }
    
    i2c_write(0x00); // Spațiu de 1 pixel între litere ca să nu se lipească
    i2c_stop();
}

void oled_print(const char *str, uint8_t page, uint8_t column) {
    uint8_t current_col = column;
    while (*str) {
        oled_putchar(*str++, page, current_col);
        current_col += 6; // Avansăm fix 6 pixeli (5 litera + 1 spațiu)
        
        // Siguranță: să nu ieșim din ecran (128 pixeli)
        if (current_col > 122) break; 
    }
}