// What the button test asks for, and what has to arrive in Windows then. tools/test_joycon_driver.c checks it with the driver.
// SL and SR cannot be pressed while the Joy-Con is on the rail.
#ifndef BUTTONS_H
#define BUTTONS_H

typedef struct { const char *side, *name; unsigned short buttons; signed char x, y; } PROMPT; // y -1 is up, as in every HID gamepad

#define BUTTON(side, name, bits) { side, name, bits, 0, 0 }
#define STICK(side, name, x, y) { side, name, 0, x, y }
static const PROMPT prompts[] = {
    BUTTON("Left", "Arrow UP", 0x0200), BUTTON("Left", "Arrow DOWN", 0x0100), BUTTON("Left", "Arrow LEFT", 0x0800), BUTTON("Left", "Arrow RIGHT", 0x0400),
    BUTTON("Left", "L", 0x4000), BUTTON("Left", "ZL", 0x8000), BUTTON("Left", "MINUS", 0x0001), BUTTON("Left", "CAPTURE", 0x0020),
    BUTTON("Left", "Click the STICK", 0x0008), STICK("Left", "Stick UP", 0, -1), STICK("Left", "Stick DOWN", 0, 1),
    STICK("Left", "Stick LEFT", -1, 0), STICK("Left", "Stick RIGHT", 1, 0),
    BUTTON("Right", "X", 0x0002), BUTTON("Right", "B", 0x0004), BUTTON("Right", "Y", 0x0001), BUTTON("Right", "A", 0x0008),
    BUTTON("Right", "R", 0x0040), BUTTON("Right", "ZR", 0x0080), BUTTON("Right", "PLUS", 0x0200), BUTTON("Right", "HOME", 0x1000),
    BUTTON("Right", "Click the STICK", 0x0400), STICK("Right", "Stick UP", 0, -1), STICK("Right", "Stick DOWN", 0, 1),
    STICK("Right", "Stick LEFT", -1, 0), STICK("Right", "Stick RIGHT", 1, 0),
};
#define PROMPTS (int)(sizeof prompts / sizeof *prompts)

// Exactly this button, or the stick at least half way and clearly in this direction.
static inline int prompt_done(const PROMPT *p, unsigned short buttons, int x, int y) {
    int along = p->x ? x * p->x : y * p->y, across = p->x ? y : x;
    if (p->buttons) return buttons == p->buttons;
    return along >= 16000 && (across < 0 ? -across : across) * 2 <= along;
}

// Seconds for the next prompt: the time that is left shared equally, but at most 5.
static inline double prompt_time(double left, int prompts_left) {
    double each = left / prompts_left;
    return each > 5 ? 5 : each;
}
#endif
