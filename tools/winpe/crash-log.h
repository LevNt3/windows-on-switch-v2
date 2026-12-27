// The parts of crash-log.c that tools/test_drivers.c can test.
#ifndef CRASH_LOG_H
#define CRASH_LOG_H

#define CRASH_LOG_MAX   0x20000u
#define CRASH_LOG_SPARE 0x4000u // only for a crash, so that long test output cannot push it out
#define CRASH_MODULES   400

typedef struct {
    volatile unsigned char *Text;
    volatile unsigned int *Bytes;
    unsigned int Limit;
} CRASH_LOG;

typedef struct {
    unsigned long long Base;
    unsigned int Size;
    char Name[28];
} CRASH_MODULE;

static inline void CrashLogBytes(CRASH_LOG *Log, const char *Text, unsigned long long Length)
{
    unsigned int used = *Log->Bytes;
    while (Length-- && used < Log->Limit) Log->Text[used++] = (unsigned char)*Text++;
    *Log->Bytes = used;
}

static inline void CrashLogText(CRASH_LOG *Log, const char *Text)
{
    unsigned long long length = 0;
    while (Text[length]) length++;
    CrashLogBytes(Log, Text, length);
}

static inline void CrashLogHex(CRASH_LOG *Log, unsigned long long Value)
{
    char text[16];
    int i = 16;
    do text[--i] = "0123456789abcdef"[Value & 15]; while (Value >>= 4);
    CrashLogBytes(Log, text + i, 16 - i);
}

// Copies the file name at the end of a path.
static inline void CrashModuleSet(CRASH_MODULE *Module, unsigned long long Base, unsigned int Size,
                                  const char *Path, unsigned int Length)
{
    unsigned int start = Length, i = 0;
    while (start && Path[start - 1] != '\\') start--;
    while (start < Length && Path[start] && i < sizeof(Module->Name) - 1) Module->Name[i++] = Path[start++];
    Module->Name[i] = 0;
    Module->Size = Size;
    Module->Base = Base;
}

// Writes " name+offset" and returns 1 if the address is inside a module. The newest module wins,
// because a driver that was unloaded stays in the list.
static inline int CrashLogAddress(CRASH_LOG *Log, const CRASH_MODULE *Modules, int Count, unsigned long long Address)
{
    while (Count-- > 0) {
        const CRASH_MODULE *m = &Modules[Count];
        if (Address < m->Base || Address - m->Base >= m->Size) continue;
        CrashLogText(Log, " ");
        CrashLogText(Log, m->Name);
        CrashLogText(Log, "+");
        CrashLogHex(Log, Address - m->Base);
        return 1;
    }
    return 0;
}

#endif
