rem SPDX-License-Identifier: GPL-2.0-or-later
@echo off
rem Chain so the shared phase script can exit the OSR2 command interpreter.
rem E0STEP.BAT runs the shared b4 uptime gate, HOME and bounded HOLD retry.
%1:\E0STEP.BAT %1
