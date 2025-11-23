/*
 * snake_game.h
 *
 *  Created on: Nov 20, 2025
 *      Author: admin
 */

#ifndef INC_SNAKE_GAME_H_
#define INC_SNAKE_GAME_H_
#include "main.h" // để có định nghĩa kiểu uint8_t và hàm lcd, touch, buzzer, at24c nếu cần

void snake_init(void);
void snake_tick(void);               // gọi mỗi 50ms từ timer task (flag_timer2)
void snake_on_touch(uint16_t x, uint16_t y); // gọi khi touch detected
void snake_draw_full(void);          // vẽ lại toàn bộ giao diện



#endif /* INC_SNAKE_GAME_H_ */
