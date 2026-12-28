/* SYSTEM.INI mouse edits for Windows 95/98/ME, also used by the host test. */

#if !defined(UNINST) || defined(WINFIX_TEST)
static void vmouse_save(TEXT *t)
{
    char cur[VMAX];
    const char *p;

    if (ini_find(t, "386Enh", "mouse", cur) < 0)
        return;
    for (p = cur; *p && strnicmp(p, "msmouse", sizeof("msmouse") - 1); p++)
        ;
    if (!*p)
        return;
    if (ini_find(t, SAVESEC, "Old386Mouse", NULL) == -1)
        ini_set(t, SAVESEC, "Old386Mouse", cur);
    ini_set(t, "386Enh", "mouse", "*vmd");
    printf("  [386Enh] mouse=*vmd\n");
}

static void w9x_mouse_install(TEXT *t, const char *unused)
{
    if (no_ps2) {
        ps2_disable(t, unused);
        return;
    }
    /* Keep the two mouse settings consistent before Windows starts. */
    vmouse_save(t);
    sys_install(t, unused);
}
#endif

#if defined(UNINST) || defined(WINFIX_TEST)
/* Restore Windows' PS/2 mouse driver (VMOUSE with MSMOUSE.VXD). */
static void vmouse_remove(TEXT *t, const char *unused)
{
    char cur[VMAX], old[VMAX];
    int current, saved;
    (void)unused;

    current = ini_find(t, "386Enh", "mouse", cur);
    if (current == -2 || (current >= 0 && strstr(strlwr(cur), "msmouse")))
        return;
    saved = ini_find(t, SAVESEC, "Old386Mouse", old);
    if (saved == -2)
        return;
    if (saved == -1 || !old[0]) {
        if (current < 0 || stricmp(cur, "*vmd") ||
            ini_find(t, "boot", "mouse.drv", old) < 0 || stricmp(old, "platmou.drv"))
            return;
        strcpy(old, "*vmouse, msmouse.vxd");
    }
    ini_set(t, "386Enh", "mouse", old);
    printf("  [386Enh] mouse=%s\n", old);
}
#endif
