/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PS2AUX_H
#define PS2AUX_H

void ps2_set_poll(unsigned enabled);
void ps2_aux_disarm(void);
int ps2_aux_pending(void);
void vxd_release_aux_buttons(void);

int kbc_command_active(void);
int ps2tp_poll_rate(void);

#endif
