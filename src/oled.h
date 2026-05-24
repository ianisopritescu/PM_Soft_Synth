#ifndef OLED_H_
#define OLED_H_

#include <util.h>

#define OLED_ADDR (0x3C << 1)

void oled_command(uint8_t cmd);
void oled_init(void);
void oled_clear(void);
void oled_putchar(char c, uint8_t page, uint8_t col);
void oled_print(const char *str, uint8_t page, uint8_t column);

#endif // OLED_H_
