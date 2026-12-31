/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FTM4_PROTOCOL_H
#define FTM4_PROTOCOL_H

#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT8  u8_t;
typedef UINT16 u16_t;
typedef UINT32 u32_t;
#else
#include <stdint.h>
typedef uint8_t  u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
#endif

/* Hardware / Bus constants for Switch V2 (Iowa) */
#define FTM4_I2C_ADDR                   0x49u
#define FTM4_CHIP_ID_EXPECTED           0x3670u
#define FTM4_GPIO_PX1                   185u
#define FTM4_EVENT_SIZE                 8u
#define FTM4_MAX_CONTACTS               10u
#define FTM4_MAX_BATCH_EVENTS           16u

/* Native Portrait Display Bounds (matches SimpleFbDxe 720x1280) */
#define IOWA_TOUCH_LOGICAL_MAX_X        719u
#define IOWA_TOUCH_LOGICAL_MAX_Y        1279u

/* Commands */
#define FTM4_CMD_READ_ONE_EVENT         0x85u
#define FTM4_CMD_SLEEP_IN               0x90u
#define FTM4_CMD_SLEEP_OUT              0x91u
#define FTM4_CMD_MS_MT_SENSE_OFF        0x92u
#define FTM4_CMD_MS_MT_SENSE_ON         0x93u
#define FTM4_CMD_CLEAR_EVENT_STACK      0xA1u
#define FTM4_CMD_HW_REG_READ            0xB6u
#define FTM4_CMD_SWITCH_SENSE_MODE      0xC3u

#define FTM4_HW_REG_CHIP_ID_LO          0x04u
#define FTM4_HW_REG_EVENT_COUNT_LO      0x23u
#define FTM4_SENSE_MODE_FINGER          0x01u

/* Event IDs (low nibble of ev[0], but CONTROLLER_READY is the whole byte) */
#define FTM4_EV_NO_EVENT                0x00u
#define FTM4_EV_MULTI_TOUCH_ENTER       0x03u
#define FTM4_EV_MULTI_TOUCH_LEAVE       0x04u
#define FTM4_EV_MULTI_TOUCH_MOTION      0x05u
#define FTM4_EV_ERROR                   0x0Fu
#define FTM4_EV_CONTROLLER_READY        0x10u

#define FTM4_REPORT_ID_TOUCH            0x01u
#define FTM4_REPORT_ID_MAX_COUNT        0x02u
#define FTM4_REPORT_ID_THQA             0x03u

typedef struct _FTM4_DECODED_EVENT {
    u8_t  EventId;
    u8_t  Slot;
    u16_t RawX;
    u16_t RawY;
    u16_t PortraitX;
    u16_t PortraitY;
    int   TipSwitch;
} FTM4_DECODED_EVENT;

static __inline void Ftm4DecodeEvent(const u8_t Raw[FTM4_EVENT_SIZE], FTM4_DECODED_EVENT *Out)
{
    u16_t lx, ly;
    Out->EventId = (u8_t)(Raw[0] & 0x0Fu);
    Out->Slot    = (u8_t)((Raw[0] >> 4) & 0x0Fu);
    lx = (u16_t)(((u16_t)Raw[1] << 4) | ((Raw[3] >> 4) & 0x0Fu));
    ly = (u16_t)(((u16_t)Raw[2] << 4) | (Raw[3] & 0x0Fu));
    if (lx > IOWA_TOUCH_LOGICAL_MAX_Y) lx = IOWA_TOUCH_LOGICAL_MAX_Y;
    if (ly > IOWA_TOUCH_LOGICAL_MAX_X) ly = IOWA_TOUCH_LOGICAL_MAX_X;
    Out->RawX = lx;
    Out->RawY = ly;
    /* Map 1280x720 landscape panel coordinates -> 720x1280 portrait linear FB (measured on HAD-001) */
    Out->PortraitX = ly;
    Out->PortraitY = (u16_t)(IOWA_TOUCH_LOGICAL_MAX_Y - lx);
    Out->TipSwitch = (Out->EventId == FTM4_EV_MULTI_TOUCH_ENTER ||
                      Out->EventId == FTM4_EV_MULTI_TOUCH_MOTION) ? 1 : 0;
}

/* Switch V2 6.2" (77.0 x 137.0 mm) 10-contact parallel HID Multitouch Descriptor */
#define FTM4_HID_CONTACT_COLLECTION \
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,                                     /* Finger collection */ \
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, /* Tip Switch (1b) */ \
    0x09, 0x32, 0x81, 0x02,                                                 /* In Range (1b) */ \
    0x75, 0x01, 0x95, 0x06, 0x81, 0x03,                                     /* Pad (6b) */ \
    0x09, 0x51, 0x25, 0x0F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,             /* Contact ID (8b) */ \
    0x05, 0x01, 0x55, 0x0E, 0x65, 0x11, 0x75, 0x10, 0x95, 0x01,             /* Unit cm * 10^-2 */ \
    0x09, 0x30, 0x26, 0xCF, 0x02, 0x46, 0x02, 0x03, 0x81, 0x02,             /* X: 0..719, Phys 77.0mm */ \
    0x09, 0x31, 0x26, 0xFF, 0x04, 0x46, 0x5A, 0x05, 0x81, 0x02,             /* Y: 0..1279, Phys 137.0mm */ \
    0x45, 0x00, 0x55, 0x00, 0x65, 0x00,                                     /* Reset Phys/Unit */ \
    0xC0

static const u8_t gIowaFtm4ReportDescriptor[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01,                         /* Digitizer / Touch Screen */
    0x85, FTM4_REPORT_ID_TOUCH,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    FTM4_HID_CONTACT_COLLECTION,
    0x05, 0x0D, 0x09, 0x54, 0x15, 0x00, 0x25, FTM4_MAX_CONTACTS,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,                         /* Actual Contact Count */
    0x85, FTM4_REPORT_ID_MAX_COUNT,
    0x09, 0x55, 0x25, FTM4_MAX_CONTACTS, 0xB1, 0x02,            /* Feature: Contact Count Max */
    0x85, FTM4_REPORT_ID_THQA,
    0x06, 0x00, 0xFF, 0x09, 0xC5, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x96, 0x00, 0x01, 0xB1, 0x02,                   /* Feature: 256B THQA Cert */
    0xC0
};

#pragma pack(push, 1)
typedef struct _FTM4_HID_CONTACT {
    u8_t  Flags;
    u8_t  ContactId;
    u16_t X;
    u16_t Y;
} FTM4_HID_CONTACT;

typedef struct _FTM4_HID_TOUCH_REPORT {
    u8_t             ReportId;
    FTM4_HID_CONTACT Contacts[FTM4_MAX_CONTACTS];
    u8_t             ContactCount;
} FTM4_HID_TOUCH_REPORT;
#pragma pack(pop)

typedef struct _FTM4_SLOT {
    int   Active;
    int   Lifted;   /* reported once with TipSwitch 0 */
    int   Doubt;    /* polls until it is lifted if no event comes, 0 = no doubt */
    u16_t X;
    u16_t Y;
} FTM4_SLOT;

/* Returns nonzero if the event changed a contact and needs its own report. */
static __inline int Ftm4ApplyEvent(FTM4_SLOT Slots[FTM4_MAX_CONTACTS], const FTM4_DECODED_EVENT *Ev)
{
    FTM4_SLOT *slot;
    if (Ev->Slot >= FTM4_MAX_CONTACTS) return 0;
    slot = &Slots[Ev->Slot];
    if (Ev->TipSwitch) {
        slot->Doubt = 0;
        slot->Active = 1;
        slot->Lifted = 0;
        slot->X = Ev->PortraitX;
        slot->Y = Ev->PortraitY;
        return 1;
    }
    if (Ev->EventId != FTM4_EV_MULTI_TOUCH_LEAVE || !slot->Active) return 0;
    slot->Doubt = 0;
    slot->Active = 0;
    slot->Lifted = 1;
    return 1;
}

/* The chip restarted by itself. It scans nothing until Ftm4Start. */
static __inline int Ftm4ChipRestarted(const u8_t Raw[FTM4_EVENT_SIZE])
{
    return Raw[0] == FTM4_EV_CONTROLLER_READY && Raw[1] == 0u;
}

#define FTM4_DOUBT_POLLS                30 /* 0.3 s */

/* After a failed read, a sleep or a restart of the chip, the event that a finger was lifted can be missing, and Windows
   would hold it down until the next touch. */
static __inline void Ftm4EventsLost(FTM4_SLOT Slots[FTM4_MAX_CONTACTS])
{
    u8_t id;
    for (id = 0; id < FTM4_MAX_CONTACTS; ++id)
        if (Slots[id].Active && !Slots[id].Doubt) Slots[id].Doubt = FTM4_DOUBT_POLLS;
}

/* Once per poll. Returns nonzero if a finger was lifted and needs a report. One that moves again comes back. */
static __inline int Ftm4LiftDoubtful(FTM4_SLOT Slots[FTM4_MAX_CONTACTS])
{
    u8_t id;
    int lifted = 0;
    for (id = 0; id < FTM4_MAX_CONTACTS; ++id) {
        if (!Slots[id].Doubt || --Slots[id].Doubt) continue;
        Slots[id].Active = 0;
        Slots[id].Lifted = lifted = 1;
    }
    return lifted;
}

/* Before Ftm4ApplyEvent. Returns nonzero if this is a new finger with the number of one whose lift was lost. That one needs
   its own report first, or Windows sees one finger that jumps, which draws a line or drags something. */
static __inline int Ftm4LiftReplaced(FTM4_SLOT Slots[FTM4_MAX_CONTACTS], const FTM4_DECODED_EVENT *Ev)
{
    if (Ev->EventId != FTM4_EV_MULTI_TOUCH_ENTER || Ev->Slot >= FTM4_MAX_CONTACTS || !Slots[Ev->Slot].Doubt) return 0;
    Slots[Ev->Slot].Doubt = Slots[Ev->Slot].Active = 0;
    return Slots[Ev->Slot].Lifted = 1;
}

static __inline int Ftm4AnyActive(const FTM4_SLOT Slots[FTM4_MAX_CONTACTS])
{
    u8_t id;
    for (id = 0; id < FTM4_MAX_CONTACTS; ++id)
        if (Slots[id].Active) return 1;
    return 0;
}

static __inline void Ftm4BuildReport(FTM4_SLOT Slots[FTM4_MAX_CONTACTS], FTM4_HID_TOUCH_REPORT *Report)
{
    FTM4_HID_CONTACT *contact;
    u8_t id;
    for (id = 0; id < sizeof(*Report); ++id) ((u8_t *)Report)[id] = 0;
    Report->ReportId = FTM4_REPORT_ID_TOUCH;
    for (id = 0; id < FTM4_MAX_CONTACTS; ++id) {
        if (!Slots[id].Active && !Slots[id].Lifted) continue;
        contact = &Report->Contacts[Report->ContactCount++];
        contact->Flags     = Slots[id].Active ? 0x03u : 0u; /* TipSwitch | InRange */
        contact->ContactId = id;
        contact->X         = Slots[id].X;
        contact->Y         = Slots[id].Y;
        Slots[id].Lifted   = 0;
    }
}

#define FTM4_TRIES                      3
#define FTM4_OTHER_CHIP                 1
#define FTM4_MODE_NOT_SENT              1

/* Provided by the driver: writes, then reads if RxLen is not 0. Negative (its NTSTATUS) on failure. */
int Ftm4Transfer(void *Ctx, const u8_t *Tx, u32_t TxLen, u8_t *Rx, u32_t RxLen);

static __inline int Ftm4TransferRetry(void *Ctx, const u8_t *Tx, u32_t TxLen, u8_t *Rx, u32_t RxLen)
{
    int i, status = -1;
    for (i = 0; i < FTM4_TRIES && status < 0; ++i) status = Ftm4Transfer(Ctx, Tx, TxLen, Rx, RxLen);
    return status;
}

/* 0 when touches are reported, FTM4_OTHER_CHIP, or the last error. Every command here can be sent twice.
   The start goes on without finger mode, so ModeStatus tells: 0, FTM4_MODE_NOT_SENT, or the last error. */
static __inline int Ftm4Start(void *Ctx, int *ModeStatus)
{
    static const u8_t readChip[] = { FTM4_CMD_HW_REG_READ, 0x00u, FTM4_HW_REG_CHIP_ID_LO };
    static const u8_t clear[]    = { FTM4_CMD_CLEAR_EVENT_STACK };
    static const u8_t mode[]     = { FTM4_CMD_SWITCH_SENSE_MODE, FTM4_SENSE_MODE_FINGER };
    static const u8_t senseOn[]  = { FTM4_CMD_MS_MT_SENSE_ON };
    u8_t chip[7] = { 0 };
    int status;
    *ModeStatus = FTM4_MODE_NOT_SENT;
    status = Ftm4TransferRetry(Ctx, readChip, sizeof(readChip), chip, sizeof(chip));
    if (status < 0) return status;
    if ((((u32_t)chip[1] << 8) | chip[2]) != FTM4_CHIP_ID_EXPECTED) return FTM4_OTHER_CHIP;

    (void)Ftm4TransferRetry(Ctx, clear, sizeof(clear), 0, 0u);
    status = Ftm4TransferRetry(Ctx, mode, sizeof(mode), 0, 0u);
    *ModeStatus = status < 0 ? status : 0;
    status = Ftm4TransferRetry(Ctx, senseOn, sizeof(senseOn), 0, 0u);
    return status < 0 ? status : 0;
}

#endif /* FTM4_PROTOCOL_H */
