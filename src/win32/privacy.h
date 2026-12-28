/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_PRIVACY_H
#define CF_PRIVACY_H
#include "report.h"

struct cf_private_paths {
    const char *profile, *user, *computer, *domain, *windows, *system, *program;
};
struct _GUID;
int cf_class_guid_reference(const char *, unsigned, const struct _GUID *);
int cf_secret(const char *);
int cf_setting_value_name(struct cf_output *, const char *, unsigned,
                          const struct cf_private_paths *);
void cf_private_text(struct cf_output *, const char *, unsigned,
                     const struct cf_private_paths *);
void cf_private_version_text(struct cf_output *, const char *, unsigned,
                             const struct cf_private_paths *);
void cf_private_setup_text(struct cf_output *, const char *, unsigned,
                           const struct cf_private_paths *, int);
#endif
