# SPDX-License-Identifier: GPL-2.0-or-later
"""Mutants of the folder to install in (portdir.c, record 0050)."""
MUTATIONS = (
    ("portdir.c", "    case LOOK_HELD:\n        return FOLDER_HELD;", "    case LOOK_HELD:\n        break;", "folder_rules"),
    ("portdir.c", "        if (attributes & ATTRIBUTE_LINK)\n            return LOOK_LINK;", "        ;", "folder_rules"),
    ("portdir.c", "    if (setup_folder_holds(r->system_root, folder) || setup_folder_holds(system32, folder))\n"
                  "        return FOLDER_WINDOWS;", "    ;", "folder_rules"),
    ("portdir.c", "    if (r->folder_named < 0 || there < 0)\n        return FOLDER_GONE;", "    ;", "folder_found"),
    ("portdir.c", "        return lstrcmpiA(folder, r->install_dir) ? FOLDER_MOVE : FOLDER_TAKEN;",
     "        return FOLDER_TAKEN;", "folder_found"),
    ("portdir.c", "    if (!present || !acl)\n        return 1;", "    if (!present || !acl)\n        return 0;", "folder_exposure"),
)
