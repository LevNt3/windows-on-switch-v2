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
    // A failed read may have lost a lift: a finger without further events is lifted after 30 polls, once.
    assert(!Ftm4LiftDoubtful(slots));
    Ftm4ReadFailed(slots); // no finger down
    for (int i = 0; i < 100; i++) assert(!Ftm4LiftDoubtful(slots));
    assert(event(3, 2, 100, 100) && event(3, 4, 200, 200) && event(3, 5, 300, 300) && r.ContactCount == 3);
    Ftm4ReadFailed(slots);
    assert(event(5, 4, 210, 200) && event(4, 5, 0, 0)); // these two did send something
    for (int i = 1; i < 30; i++) {
        assert(!Ftm4LiftDoubtful(slots));
        Ftm4ReadFailed(slots); // failing again and again does not put it off
        assert(event(5, 4, 210 + i, 200)); // finger 4 keeps moving
    }
    assert(Ftm4LiftDoubtful(slots));
    Ftm4BuildReport(slots, &r);
    assert(r.ContactCount == 2 && r.Contacts[0].ContactId == 2 && !r.Contacts[0].Flags && r.Contacts[1].Flags == 3);
    for (int i = 0; i < 100; i++) assert(!Ftm4LiftDoubtful(slots));
    // It was still there after all: the next movement brings it back.
    assert(event(5, 2, 100, 110) && r.ContactCount == 2 && r.Contacts[0].Flags == 3);
    // The bus stays dead: every finger is lifted.
    int lifted = 0;
    for (int i = 0; i < 31; i++) { lifted += Ftm4LiftDoubtful(slots); Ftm4ReadFailed(slots); }
    Ftm4BuildReport(slots, &r);
    assert(lifted == 1 && r.ContactCount == 2 && !r.Contacts[0].Flags && !r.Contacts[1].Flags);
    puts("Touch reports: PASS");
}
