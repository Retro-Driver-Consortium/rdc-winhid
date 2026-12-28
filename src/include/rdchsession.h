/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHSESSION_H
#define RDCHSESSION_H

/* WDK 7.1 wdm.h, IoSessionStateNotification. The type declarations in
 * older build headers stop short of this interface.
 */
typedef struct {
    ULONG Size, Flags;
    PVOID IoObject;
    ULONG EventMask;
    PVOID Context;
} RDC_SESSION_NOTIFICATION;

typedef struct {
    ULONG SessionId, State;
    BOOLEAN LocalSession;
} RDC_SESSION_INFORMATION;

typedef struct {
    ULONG SessionId;
    BOOLEAN LocalSession;
} RDC_SESSION_CONNECT;

#define RDC_SESSION_CONNECTED 3
#define RDC_SESSION_DISCONNECTED 4
#define RDC_SESSION_CONNECT_MASK 0x04
#define RDC_SESSION_DISCONNECT_MASK 0x08

typedef NTSTATUS (NTAPI *RDC_SESSION_CALLBACK)(PVOID, PVOID, ULONG, PVOID, PVOID, ULONG);
typedef NTSTATUS (NTAPI *RDC_SESSION_REGISTER)(ULONG, RDC_SESSION_CALLBACK, PVOID, ULONG, PVOID);
typedef VOID (NTAPI *RDC_SESSION_UNREGISTER)(PVOID);
typedef NTSTATUS (NTAPI *RDC_SESSION_QUERY)(ULONG, PVOID, PVOID, ULONG);

static PVOID SessionRegistration;
static RDC_SESSION_UNREGISTER SessionUnregister;
static RDC_SESSION_QUERY SessionQuery;

static ULONG NextConsoleEpoch(ULONG Epoch)
{
    return ++Epoch ? Epoch : 1;
}

static BOOLEAN SessionAffectsConsole(PVOID Session, ULONG Event, PVOID Payload, ULONG Length,
                                     ULONG Console)
{
    RDC_SESSION_INFORMATION info;

    if (Event == RDC_SESSION_CONNECTED)
        return (BOOLEAN)(Length < sizeof(RDC_SESSION_CONNECT) || !Payload ||
                         ((const RDC_SESSION_CONNECT *)Payload)->LocalSession);
    if (Event != RDC_SESSION_DISCONNECTED) return FALSE;

    /* Disconnect has no connect payload. The next ID sample also detects
     * a transition if the console ID has already changed.
     */
    if (!NT_SUCCESS(SessionQuery(0, Session, &info, sizeof(info)))) return TRUE;
    return (BOOLEAN)(info.LocalSession || info.SessionId == Console);
}

static BOOLEAN RegisterSessionNotifications(PDRIVER_OBJECT Driver, RDC_SESSION_CALLBACK Callback)
{
    RDC_SESSION_REGISTER reg;
    RDC_SESSION_NOTIFICATION request = {0};
    UNICODE_STRING name;
    PVOID registration = NULL;

    if (SessionRegistration) return TRUE;
    RtlInitUnicodeString(&name, L"IoRegisterContainerNotification");
    reg = (RDC_SESSION_REGISTER)MmGetSystemRoutineAddress(&name);
    if (!reg) return FALSE;
    RtlInitUnicodeString(&name, L"IoUnregisterContainerNotification");
    SessionUnregister = (RDC_SESSION_UNREGISTER)MmGetSystemRoutineAddress(&name);
    RtlInitUnicodeString(&name, L"IoGetContainerInformation");
    SessionQuery = (RDC_SESSION_QUERY)MmGetSystemRoutineAddress(&name);
    if (!SessionUnregister || !SessionQuery) return FALSE;

    request.Size = sizeof(request);
    request.IoObject = Driver;
    request.EventMask = RDC_SESSION_CONNECT_MASK | RDC_SESSION_DISCONNECT_MASK;
    if (NT_SUCCESS(reg(0, Callback, &request, sizeof(request), &registration)))
        SessionRegistration = registration;
    return SessionRegistration != NULL;
}

static void UnregisterSessionNotifications(void)
{
    if (SessionRegistration) {
        /* IoUnregisterContainerNotification waits for in-flight callbacks.
         * Call at PASSIVE_LEVEL without the callback's console lock.
         */
        SessionUnregister(SessionRegistration);
        SessionRegistration = NULL;
    }
}

#endif
