/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The bridge's driver side (record 0037, section 3), in the legacy image
 * alone: built with XP_WITH_BRIDGE. Empty without it.
 */
#ifndef RDCUPBRK_H
#define RDCUPBRK_H

#ifdef XP_WITH_BRIDGE
/* DriverEntry, after HidRegisterMinidriver: the control device's requests
 * are taken ahead of the class driver's dispatch table, and on NT a start
 * goes to the class driver on a thread of its own. */
VOID XpBrDriver(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath);
/* The settings under the driver's own key (record 0037, section 3), or NULL.
 * The caller closes the handle. */
HANDLE XpBrSettings(VOID);
/* AddDevice and REMOVE_DEVICE, which Plug and Play serialises. */
VOID XpBrDeviceAdded(PDRIVER_OBJECT driver);
VOID XpBrDeviceRemoved(VOID);
/* A channel's pad changed (any IRQL up to DISPATCH_LEVEL). */
VOID XpBrPublish(XP_DEV *dev, XP_CHAN *chan);
/* The device stopped: its channels give their slots back. */
VOID XpBrDrop(XP_DEV *dev);
#else
#define XpBrDriver(driver, registryPath) ((void)0)
#define XpBrSettings() ((HANDLE)NULL)
#define XpBrDeviceAdded(driver) ((void)0)
#define XpBrDeviceRemoved() ((void)0)
#define XpBrPublish(dev, chan) ((void)0)
#define XpBrDrop(dev) ((void)0)
#endif

#endif
