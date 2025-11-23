#include "snake_game.h"
#include "lcd.h"
#include "touch.h"
#include "buzzer.h"
#include "at24c.h"
#include <stdlib.h>
#include <string.h>

/* Layout and grid */
#define SCREEN_W 240
#define SCREEN_H 320

/* Play area: x 0..239, y 60..299 (height 240) */
#define PLAY_X 0
#define PLAY_Y 60
#define PLAY_SIZE 240

#define CELL 10
#define GRID_N (PLAY_SIZE / CELL) // 24

/* Controls area: đặt trong vùng an toàn của màn hình */
#undef CTRL_Y
#define CTRL_Y (SCREEN_H - 40)  // vùng control bắt đầu tại y = 280 (an toàn)

#define BTN_H 30
#define BTN_TOP (CTRL_Y + 6)
#define BTN_BOTTOM (BTN_TOP + BTN_H - 1)

/* Colors */
#define COLOR_BG BLACK
#define COLOR_PLAY_BG BLACK
#define COLOR_SNAKE GREEN
#define COLOR_FOOD RED
#define COLOR_GRID 0x1F // dark blue-ish
#define COLOR_UI GBLUE


/* Game parameters */
#define MAX_SEGMENTS (GRID_N * GRID_N)
#define EEPROM_ADDR_HIGH_SCORE 0x0000

typedef enum { S_MENU=0, S_PLAYING, S_PAUSE, S_GAMEOVER } game_state_t;

typedef struct {
    uint8_t x;
    uint8_t y;
} cell_t;

/* Globals */
static uint8_t flag_show_clear = 0;
static game_state_t gstate;
static cell_t segments[MAX_SEGMENTS];
static int head_idx;   // index of head in segments
static int tail_idx;   // index of tail in segments
static int length;     // current length
static cell_t food;
static int dir_x, dir_y; // direction: (-1,0),(1,0),(0,-1),(0,1)
static uint32_t ticks_move; // count ticks (50ms)
static uint32_t tick_move_threshold; // move every N ticks
static uint32_t score;
static uint32_t high_score;

/* forward */
static void spawn_food(void);
static uint8_t occupied_at(uint8_t x, uint8_t y);
static void move_step(void);
static void draw_cell(uint8_t gx, uint8_t gy, uint16_t color);
static void draw_play_area(void);
static void draw_controls(void);
static void play_eat_sound(void);
static void play_gameover_sound(void);
static void save_high_score(void);
static void load_high_score(void);
static void draw_score(void);
static void start_new_game(void);
static void game_over(void);

void snake_init(void){
    // initial ui
    //lcd_Clear(COLOR_BG);
    load_high_score();
    gstate = S_MENU;
    tick_move_threshold = 6; // 6 * 50ms = 300ms
    ticks_move = 0;

    // draw static UI (play area only)
    draw_play_area();
    // draw_controls();  // **BỎ** - chỉ vẽ controls khi bắt đầu game

    // show menu (Start)
    lcd_Fill(60, 15, 180, 55, GBLUE);
    lcd_ShowStr(90, 22, "START", WHITE, GBLUE, 16, 0);

    // show high score
    char buf[32];
    if(buf[0]==0xFF && buf[1]==0xFF && buf[2]==0xFF && buf[3]==0xFF){
           high_score = 0;
    }
;
}


void snake_draw_full(void){
    draw_play_area();
    draw_controls();
    draw_score();
}

static void draw_play_area(void){
    // play area border + background
    lcd_Fill(PLAY_X, PLAY_Y, PLAY_X + PLAY_SIZE - 1, PLAY_Y + PLAY_SIZE - 1, COLOR_PLAY_BG);
    // optional grid lines
    for(int i=0;i<=GRID_N;i++){
        int x = PLAY_X + i*CELL;
        lcd_DrawLine(x, PLAY_Y, x, PLAY_Y + PLAY_SIZE - 1, COLOR_GRID);
        int y = PLAY_Y + i*CELL;
        lcd_DrawLine(PLAY_X, y, PLAY_X + PLAY_SIZE - 1, y, COLOR_GRID);
    }
}

static void draw_controls(void){
    // clear control area
    lcd_Fill(0, CTRL_Y, SCREEN_W-1, SCREEN_H-1, BLACK);

    // layout params
    const int margin = 10;
    const int btn_w = 50;
    const int spacing = 10;
    const int btn_h = BTN_H; // 30
    const int top = BTN_TOP; // CTRL_Y + 6
    const uint16_t btn_bg = COLOR_UI;
    const uint16_t arrow_color = WHITE;

    // Left button
    int left_x1 = margin;
    int left_x2 = left_x1 + btn_w;
    lcd_Fill(left_x1, top, left_x2, top + btn_h - 1, btn_bg);
    // center arrow in button
    lcd_ShowStr(left_x1 + 12, BTN_TOP + 4, "<", WHITE, COLOR_UI, 16, 0);

    // Up button
    int up_x1 = left_x2 + spacing;
    int up_x2 = up_x1 + btn_w;
    lcd_Fill(up_x1, top, up_x2, top + btn_h - 1, btn_bg);
    lcd_ShowStr(up_x1 + 18, BTN_TOP + 5, "^", WHITE, COLOR_UI, 16, 0);

    // Right button
    int right_x1 = up_x2 + spacing;
    int right_x2 = right_x1 + btn_w;
    lcd_Fill(right_x1, top, right_x2, top + btn_h - 1, btn_bg);
    lcd_ShowStr(right_x1 + 18, BTN_TOP + 4, ">", WHITE, COLOR_UI, 16, 0);

    // Down button
    int down_x1 = right_x2 + spacing;
    int down_x2 = SCREEN_W - margin;
    lcd_Fill(down_x1, top, down_x2, top + btn_h - 1, btn_bg);
    lcd_ShowStr(down_x1 + 18, BTN_TOP + 4, "V", WHITE, COLOR_UI, 16, 0);

}


static void draw_cell(uint8_t gx, uint8_t gy, uint16_t color){
    int x = PLAY_X + gx * CELL;
    int y = PLAY_Y + gy * CELL;
    lcd_Fill(x+1, y+1, x + CELL - 2, y + CELL - 2, color);
}

static void spawn_food(void){
    // naive spawn: random free cell
    int tries = 0;
    while(tries < 1000){
        uint8_t fx = rand() % GRID_N;
        uint8_t fy = rand() % GRID_N;
        if(!occupied_at(fx, fy)){
            food.x = fx; food.y = fy;
            draw_cell(food.x, food.y, COLOR_FOOD);
            return;
        }
        tries++;
    }
}

static uint8_t occupied_at(uint8_t x, uint8_t y){
    for(int i=0, idx=tail_idx; i<length; i++){
        if(segments[idx].x == x && segments[idx].y == y) return 1;
        idx++; if(idx >= MAX_SEGMENTS) idx = 0;
    }
    return 0;
}

static void start_new_game(void){
    // clear play area
    lcd_Fill(PLAY_X, PLAY_Y, PLAY_X + PLAY_SIZE - 1, PLAY_Y + PLAY_SIZE - 1, COLOR_PLAY_BG);
    // reset snake: center 3 cells horizontally
    length = 3;
    tail_idx = 0;
    head_idx = length - 1;
    int cx = GRID_N/2;
    int cy = GRID_N/2;
    for(int i=0;i<length;i++){
        segments[i].x = cx - (length-1) + i;
        segments[i].y = cy;
    }
    dir_x = 1; dir_y = 0;
    score = 0;
    tick_move_threshold = 6; // reset speed
    spawn_food();

    // draw snake & food
    int idx = tail_idx;
    for(int i=0;i<length;i++){
        draw_cell(segments[idx].x, segments[idx].y, COLOR_SNAKE);
        idx++; if(idx>=MAX_SEGMENTS) idx=0;
    }
    draw_score();
    gstate = S_PLAYING;
    draw_controls();
}

static void game_over(void){
    char buf[32];

    // 0) Tắt trạng thái chơi tạm thời để tránh race với tick/other draws
    //    (không đổi gstate ngay — đặt cuối cùng)
    // 1) Xóa vùng control để tránh vẽ đè lên hộp Game Over
    lcd_Fill(0, CTRL_Y, SCREEN_W-1, SCREEN_H-1, BLACK);

    // 2) Vẽ nền hộp Game Over
    lcd_Fill(30, 95, 210, 150, GBLUE);

    // 3) Vẽ "GAME OVER" (dùng font vừa phải — nếu kích thước 20 bị lỗi, đổi về 16)
    lcd_ShowStr(70, 105, (uint8_t*)"GAME OVER", WHITE, GBLUE, 16, 0);

    // 4) Vẽ điểm ở ngay phía dưới (dùng sprintf an toàn)
    sprintf(buf, "Score: %lu", (unsigned long)score);
    lcd_ShowStr(70, 125, (uint8_t*)buf, WHITE, GBLUE, 16, 0);


    // 6) Nút RESTART (chắc chắn nằm ngoài vùng hộp)
    lcd_Fill(85, 175, 155, 205, GREEN);
	lcd_ShowStr(89, 183, (uint8_t*)"RESTART", WHITE, GREEN, 16, 0);
	lcd_Fill(85, 215, 155, 245, GREEN);
	lcd_ShowStr(91, 223, (uint8_t*)"CLEAR", WHITE, GREEN, 16, 0);
    // 7) Lưu điểm cao nếu cần
    if(score > high_score){
        high_score = score;
        save_high_score();
    }


    // 9) Đặt trạng thái GAMEOVER cuối cùng
    gstate = S_GAMEOVER;
    flag_show_clear = 1;
}
uint8_t snake_is_gameover(){
    return flag_show_clear;
}

static void play_eat_sound(void){
    buzzer_SetVolume(400);
    HAL_Delay(40);
    buzzer_SetVolume(0);
}

static void play_gameover_sound(void){
    buzzer_SetVolume(800);
    HAL_Delay(150);
    buzzer_SetVolume(0);
}

static void save_high_score(void){
    // store 4-byte high score in at24c
    uint8_t buf[4];
    buf[0] = (high_score >> 24) & 0xFF;
    buf[1] = (high_score >> 16) & 0xFF;
    buf[2] = (high_score >> 8) & 0xFF;
    buf[3] = (high_score) & 0xFF;
    at24c_Write(EEPROM_ADDR_HIGH_SCORE, buf, 4);
}

static void load_high_score(void){
    uint8_t buf[4];
    at24c_Read(EEPROM_ADDR_HIGH_SCORE, buf, 4);

    // Nếu EEPROM chưa ghi gì (tất cả 0xFF) thì coi high_score = 0
    if(buf[0]==0xFF && buf[1]==0xFF && buf[2]==0xFF && buf[3]==0xFF){
        high_score = 0;
    } else {
        high_score = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
                     ((uint32_t)buf[2] << 8) | buf[3];
    }
}

static void draw_score(void){
    char buf[32];
    sprintf(buf, "Score: %lu", (unsigned long)score);
    // clear a small area at top-left
    lcd_Fill(5, 30, 120, 52, BLACK);
    lcd_ShowStr(5, 30, (uint8_t*)buf, WHITE, BLACK, 16, 1);
}

static void move_step(void){
    // compute new head coordinate
    cell_t newh;
    cell_t head = segments[head_idx];
    int nx = (int)head.x + dir_x;
    int ny = (int)head.y + dir_y;

    // collision with wall
    if(nx < 0 || nx >= GRID_N || ny < 0 || ny >= GRID_N){
        game_over();
        return;
    }
    // collision with self
    if(occupied_at((uint8_t)nx, (uint8_t)ny)){
        game_over();
        return;
    }

    newh.x = (uint8_t)nx;
    newh.y = (uint8_t)ny;

    // add new head
    head_idx++;
    if(head_idx >= MAX_SEGMENTS) head_idx = 0;
    segments[head_idx] = newh;
    length++;

    // draw new head
    draw_cell(newh.x, newh.y, COLOR_SNAKE);

    // check food
    if(newh.x == food.x && newh.y == food.y){
        score += 10;
        play_eat_sound();
        // speed up a bit, but cap
        if(tick_move_threshold > 2) tick_move_threshold--;
        spawn_food();
        draw_score();
    } else {
        // remove tail
        cell_t tail = segments[tail_idx];
        draw_cell(tail.x, tail.y, COLOR_PLAY_BG);
        tail_idx++;
        if(tail_idx >= MAX_SEGMENTS) tail_idx = 0;
        length--;
    }
}

void snake_tick(void){
    // Called every 50 ms
    if(gstate == S_PLAYING){
        ticks_move++;
        if(ticks_move >= tick_move_threshold){
            ticks_move = 0;
            move_step();
        }
    }
}

void snake_on_touch(uint16_t x, uint16_t y){
    // If in menu and Start touched -> start game
    if(gstate == S_MENU){
        if(x > 60 && x < 180 && y > 15 && y < 55){
        	lcd_Clear(BLACK);
            start_new_game();
            return;
        }
    }
    else if(gstate == S_GAMEOVER){
        char buf[32]; // dùng cho sprintf

        // Nếu nhấn RESTART
        if(x > 84 && x < 176 && y > 170 && y < 200){
            // 1) Cập nhật high score nếu cần
            if(score > high_score){
                high_score = score;
                save_high_score(); // lưu vào EEPROM để giữ khi tắt nguồn
            }

            // 2) Xóa hộp Game Over
            lcd_Fill(40, 100, 200, 200, BLACK);

            // 3) Hiển thị điểm

            sprintf(buf, "Score: %lu", (unsigned long)score);
            lcd_ShowStr(5, 30, (uint8_t*)buf, WHITE, BLACK, 16, 1);

            // 4) Khởi tạo game mới
            start_new_game();
            return;
        }

        // Nút CLEAR (xóa high score)
        if(x > 86 && x < 176 && y > 215 && y < 245){
            score = 0;
            high_score = 0;
            uint8_t buf0[4] = {0,0,0,0};
            at24c_Write(EEPROM_ADDR_HIGH_SCORE, buf0, 4);
            flag_show_clear = 0;

            // Xóa màn hình
            lcd_Fill(PLAY_X, PLAY_Y, PLAY_X + PLAY_SIZE - 1, PLAY_Y + PLAY_SIZE - 1, COLOR_PLAY_BG);
            lcd_Fill(0, 0, SCREEN_W-1, CTRL_Y-1, COLOR_BG);


            sprintf(buf, "Score: %lu", (unsigned long)score);
            lcd_ShowStr(5, 30, (uint8_t*)buf, WHITE, BLACK, 16, 1);

            start_new_game();
            return;
        }


    } else if(gstate == S_PLAYING || gstate == S_PAUSE){
        // Control buttons - dùng BTN_TOP/BOTTOM cho chắc
        if(y >= BTN_TOP && y <= BTN_BOTTOM){
            // left (10-60)
            if(x >= 10 && x <= 60){
                if(!(dir_x==1 && dir_y==0)){ dir_x = -1; dir_y = 0; }
                return;
            }
            // up (70-120)
            if(x >= 70 && x <= 120){
                if(!(dir_x==0 && dir_y==1)){ dir_x = 0; dir_y = -1; }
                return;
            }
            // right (130-180)
            if(x >= 130 && x <= 180){
                if(!(dir_x==-1 && dir_y==0)){ dir_x = 1; dir_y = 0; }
                return;
            }
            // down (190-230)
            if(x >= 190 && x <= 230){
                if(!(dir_x==0 && dir_y==-1)){ dir_x = 0; dir_y = 1; }
                return;
            }
        }
    }
}
