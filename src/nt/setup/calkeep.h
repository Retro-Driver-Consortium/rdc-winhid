/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_CALKEEP_H
#define RDC_CALKEEP_H
/* NT 3.x and 4.0: what the calibration program saves below a driver's
 * Parameters key is not part of Setup's record. It is moved aside before the
 * driver is removed and put back when the driver is there again or the
 * removal fails. root is HKEY_LOCAL_MACHINE; drivers is a mask of CMP_
 * values. */
/* 0 when a copy could not be made: nothing of it was deleted, and the driver
 * must not be removed. */
int calkeep_set_aside(HKEY root, unsigned drivers);
/* forget: the change is done, so the copy goes. Until then a rollback can
 * delete the service again, and the copy stays. */
void calkeep_put_back(HKEY root, unsigned drivers, int forget);
void calkeep_purge(HKEY root, unsigned drivers);
#endif
