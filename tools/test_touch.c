// gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa tools/test_touch.c -o /tmp/test_touch && /tmp/test_touch
#include <assert.h>
#include <stdio.h>
#include "SwitchTouchFtm4/Ftm4Protocol.h"

static FTM4_SLOT slots[FTM4_MAX_CONTACTS];
static FTM4_HID_TOUCH_REPORT r;

static int event(int id, int slot, int x, int y) {
    u8_t raw[8] = { (u8_t)(slot << 4 | id), (u8_t)(x >> 4), (u8_t)(y >> 4), (u8_t)((x & 15) << 4 | (y & 15)) };
    FTM4_DECODED_EVENT ev;
    Ftm4DecodeEvent(raw, &ev);
    int changed = Ftm4ApplyEvent(slots, &ev);
    if (changed) Ftm4BuildReport(slots, &r);
    return changed;
}

int main(void) {
    assert(sizeof r == 62); // must match the HID descriptor
    assert(event(3, 0, 0, 0) && r.ReportId == 1 && r.ContactCount == 1 && r.Contacts[0].Flags == 3);
    assert(r.Contacts[0].X == 0 && r.Contacts[0].Y == 1279);
    assert(event(3, 9, 4095, 4095) && r.ContactCount == 2);
    assert(r.Contacts[1].ContactId == 9 && r.Contacts[1].X == 719 && r.Contacts[1].Y == 0);
    // A lifted finger is reported once, at its last position, then disappears.
    assert(event(4, 0, 0, 0) && r.ContactCount == 2 && !r.Contacts[0].Flags && r.Contacts[0].Y == 1279);
    assert(event(5, 9, 100, 200) && r.ContactCount == 1 && r.Contacts[0].ContactId == 9);
    assert(event(4, 9, 0, 0) && r.ContactCount == 1 && !r.Contacts[0].Flags);
    // A real tap on a target at 110,160 of the portrait screen.
    assert(event(3, 1, 1105, 115) && r.Contacts[0].X == 115 && r.Contacts[0].Y == 174);
    assert(event(4, 1, 0, 0));
    // Ignored: a second lift, bad slots, other events.
    assert(!event(4, 9, 0, 0) && !event(3, 10, 5, 5) && !event(0, 0, 0, 0) && !event(15, 0, 0, 0));
    puts("Touch reports: PASS");
}
