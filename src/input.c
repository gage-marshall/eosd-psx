#include "input.h"

u16 input_held, input_pressed;
u16 input_pad_held, input_pad_pressed;
u32 input_frame;
int input_mode = INPUT_MENU;
u16 input_keys[KEYS] = { PAD_CROSS, PAD_SQUARE, PAD_R1 | PAD_L1, PAD_START, PAD_SELECT };

void input_keys_default(u16 *keys)
{
    keys[KEY_SHOOT] = PAD_CROSS;
    keys[KEY_BOMB] = PAD_SQUARE;
    keys[KEY_FOCUS] = PAD_R1 | PAD_L1;
    keys[KEY_MENU] = PAD_START;
    keys[KEY_SKIP] = PAD_SELECT;
}

static u16 script[2 * 512];
static int script_n, script_i;
static u16 script_held, script_prev;

void input_init(void)
{
    int n;

    pad_init();
    n = host_load("test/pad.bin", script, sizeof script);
    script_n = n > 0 ? n / 4 : 0;
    if (script_n)
        printf("input: pad script, %d steps\n", script_n);
}

static u16 map(u16 pad)
{
    u16 b = 0;

    if (input_mode == INPUT_PLAY) {
        if (pad & input_keys[KEY_SHOOT])
            b |= BTN_SHOOT;
        if (pad & input_keys[KEY_BOMB])
            b |= BTN_BOMB;
        if (pad & input_keys[KEY_FOCUS])
            b |= BTN_FOCUS;
        if (pad & input_keys[KEY_MENU])
            b |= BTN_MENU;
        if (pad & input_keys[KEY_SKIP])
            b |= BTN_SKIP;
    } else {
        if (pad & PAD_CROSS)
            b |= BTN_SHOOT;
        if (pad & PAD_CIRCLE)
            b |= BTN_BOMB;
        if (pad & PAD_START)
            b |= BTN_ENTER;
    }
    if (pad & PAD_UP)
        b |= BTN_UP;
    if (pad & PAD_DOWN)
        b |= BTN_DOWN;
    if (pad & PAD_LEFT)
        b |= BTN_LEFT;
    if (pad & PAD_RIGHT)
        b |= BTN_RIGHT;
    return b;
}

int input_poll(void)
{
    u16 held, pressed;

    pad_poll();
    held = pad_held;
    pressed = pad_pressed;
    if (script_n) {
        while (script_i < script_n && script[2 * script_i] <= input_frame)
            script_held = script[2 * script_i++ + 1];
        if (script_held == 0xFFFF)
            return 1;
        held |= script_held;
        pressed |= script_held & ~script_prev;
        script_prev = script_held;
    }
    input_frame++;
    input_pad_held = held;
    input_pad_pressed = pressed;
    input_held = map(held);
    input_pressed = map(pressed);
    return 0;
}
