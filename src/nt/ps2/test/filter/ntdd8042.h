/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The i8042prt hook interface as the fixture tfltgate.c needs it. The state
   names and their order are those of the public interface. */
#ifndef FIXTURE_NTDD8042_H
#define FIXTURE_NTDD8042_H

typedef enum { MouseIdle, XMovement, YMovement, ZMovement, MouseExpectingACK, MouseResetting } MOUSE_STATE,
    *PMOUSE_STATE;
typedef enum { ExpectingReset, ExpectingResetId, ExpectingGetDeviceIdACK } MOUSE_RESET_SUBSTATE,
    *PMOUSE_RESET_SUBSTATE;
typedef struct { unsigned short UnitId, Flags, ButtonFlags, ButtonData; ULONG RawButtons; LONG LastX, LastY;
    ULONG ExtraInformation; } MOUSE_INPUT_DATA, *PMOUSE_INPUT_DATA;
typedef struct { unsigned short MouseIdentifier, NumberOfButtons, SampleRate; ULONG InputDataQueueLength; }
    MOUSE_ATTRIBUTES, *PMOUSE_ATTRIBUTES;
typedef void *POUTPUT_PACKET;
typedef struct { PDEVICE_OBJECT ClassDeviceObject; PVOID ClassService; } CONNECT_DATA, *PCONNECT_DATA;
typedef BOOLEAN (*PI8042_MOUSE_ISR)(PVOID, PMOUSE_INPUT_DATA, POUTPUT_PACKET, UCHAR, PUCHAR, PBOOLEAN,
                                    PMOUSE_STATE, PMOUSE_RESET_SUBSTATE);
typedef struct { PVOID Context; PI8042_MOUSE_ISR IsrRoutine; } INTERNAL_I8042_HOOK_MOUSE, *PINTERNAL_I8042_HOOK_MOUSE;
typedef struct { ULONG Size; PKINTERRUPT InterruptObject; ULONG Reserved[8]; } INTERNAL_I8042_START_INFORMATION,
    *PINTERNAL_I8042_START_INFORMATION;
#define MOUSE_MOVE_RELATIVE 0
#define MOUSE_MOVE_ABSOLUTE 1
#define WHEELMOUSE_I8042_HARDWARE 0x20
#define IOCTL_INTERNAL_MOUSE_CONNECT 0x103
#define IOCTL_INTERNAL_I8042_HOOK_MOUSE 0x203
#define IOCTL_INTERNAL_I8042_MOUSE_START_INFORMATION 0x303
#define IOCTL_MOUSE_QUERY_ATTRIBUTES 0x400

#endif
