/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the root SETUP.EXE decides, apart from the calls into Windows. */
#ifndef RDC_LAUNCH_PICK_H
#define RDC_LAUNCH_PICK_H

enum launch_platform { LAUNCH_WIN32S, LAUNCH_9X, LAUNCH_NT };
enum launch_arch { LAUNCH_X86, LAUNCH_AMD64, LAUNCH_ARCH_OTHER };

/* The package folder of this system's Setup, or NULL where none serves it. */
const char *launch_folder(enum launch_platform platform, unsigned major, unsigned minor,
                          enum launch_arch arch);
/* seen, or LAUNCH_ARCH_OTHER where the processor's machine type, as
   IsWow64Process2 names it, is neither x86 nor x64. */
enum launch_arch launch_machine(unsigned machine, enum launch_arch seen);
/* The command line behind the program's own name, byte for byte. */
const char *launch_tail(const char *line);
/* The same as the NT Setup splits its line. */
const char *launch_tail_nt(const char *line);
/* Whether the program's name is empty or its quote left open, which the NT
 * Setup refuses. */
int launch_unnamed(const char *line);
/* Whether the command line, its program name included, has switches that the
   windowed SETUP.EXE of Windows NT refuses, so RDCHCMD.EXE has to take them. */
int launch_console(const char *line);
/* "<directory><folder>\<image>" <tail> into out; the path alone into path.
   directory ends in a backslash. Returns 0 where the path does not fit, 2
   where only the line does not, else 1. */
int launch_command(const char *directory, const char *folder, const char *image,
                   const char *tail, char *path, unsigned path_size,
                   char *out, unsigned out_size);
#endif
