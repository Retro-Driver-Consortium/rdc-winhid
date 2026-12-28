/*
 * padif.h - NT 3.1-4.0 pad hand-off contract (record 0004, section 5.3).
 */
#ifndef PADIF_H
#define PADIF_H

#include "platimg.h"
#include "smbtp.h"

#define PAD_IF_VERSION 1
#define PAD_PS2_NAME L"\\Device\\RdcPs2Pad"
#define PAD_SMB_NAME L"\\Device\\RdcSmbPad"

/* All callbacks run at PASSIVE_LEVEL. Each open table holds a file reference
   until NtPadClose. The images never unload and provider reference counts
   are bookkeeping only.
   Version is a major number. Appending fields keeps the same Version and
   uses Size to advertise the available prefix. */
typedef struct _PAD_IF_HEADER {
    ULONG Size;
    ULONG Version;
    void (*Reference)(void);
    void (*Dereference)(void);
} PAD_IF_HEADER;

typedef struct _PAD_PS2_IF {
    PAD_IF_HEADER Header;
    const SMB_PS2_IO *(*PadIo)(void);  /* NULL when RDCPS2 is not driving an aux device */
    BOOLEAN (*HandOver)(SMB_PS2_TAKE_OVER TakeOver);
    SMB_PS2_GIVE_BACK GiveBack;
} PAD_PS2_IF;

typedef struct _PAD_SMB_IF {
    PAD_IF_HEADER Header;
    void (*Notify)(void);
    /* TakeOver is called back only on the SMBus worker's hand-over stack.
       GiveBack returns the currently transferred pad on that same worker. */
    SMB_PS2_TAKE_OVER TakeOver;
    SMB_PS2_GIVE_BACK GiveBack;
} PAD_SMB_IF;

typedef enum _PAD_STATE {
    PAD_PS2, PAD_HANDING, PAD_SMBUS, PAD_RETURNING, PAD_STATE_COUNT
} PAD_STATE;

typedef enum _PAD_EVENT {
    PAD_BEGIN, PAD_TAKEN, PAD_REFUSED, PAD_RETURN, PAD_RETURNED, PAD_EVENT_COUNT
} PAD_EVENT;

/* The PS/2 image serializes this state with its passive module calls.
   Failed give-back stays RETURNING until the same callback succeeds. */
BOOLEAN NtPadTransition(PAD_STATE *State, PAD_EVENT Event);
BOOLEAN NtPadValid(const PAD_IF_HEADER *Header, ULONG Returned, ULONG Required);

#ifndef USB_HARNESS
NTSTATUS NtPadQuery(PIRP Irp, const PAD_IF_HEADER *Table);
BOOLEAN NtPadOpen(const WCHAR *Name, PAD_IF_HEADER *Table, ULONG Size, PFILE_OBJECT *File);
void NtPadClose(const PAD_IF_HEADER *Table, PFILE_OBJECT File);
#endif

#endif
