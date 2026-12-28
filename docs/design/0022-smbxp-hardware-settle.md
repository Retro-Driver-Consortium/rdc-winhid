<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# SMBus XP hardware settle

The XP base was installed on pc hardware. On the q35 leg, XP can finish
installing devices after reaching the desktop and put its restart question
over Run. The test then cannot safely send the setup command.

Boot the same disposable overlay with the same emulated devices before
setup. Use the shared XP wizard cancellation for the unbound controller.
Identify the active System Settings Change question from captured pixels and
accept its restart. Let XP finish shutdown before starting setup on the
same overlay. If no restart is required, shut down from the settled
desktop. Require a clean desktop before the setup input gate.

Setup, install, override and discover retain their successive cold boots
on the one overlay. The base and the test medium policy are unchanged.
Keep the restart and desktop evidence. Test prompt matching against a
mutated caption or question, check paused launches and staging, and probe
a new q35 overlay through the first and next boot to the Run dialog.
