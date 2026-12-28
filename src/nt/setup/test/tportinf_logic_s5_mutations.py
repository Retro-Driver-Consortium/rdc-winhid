# SPDX-License-Identifier: GPL-2.0-or-later
"""Planted faults of the pure prompt, policy and catalog rules, for run_s5.py."""

L = "portinf_logic.c"
MUTATIONS = (
    # Ignore Group Policy.
    (L, "if (group > policy)",
     "if (0)", "logic_policy"),
    # Default to Ignore.
    (L, "INF_ABSENT ? INF_WARN",
     "INF_ABSENT ? INF_IGNORE", "logic_policy"),
    # Discard unreadable policy.
    (L, "default:\n        return INF_WARN;",
     "default:\n        return INF_ABSENT;", "logic_policy"),
    # No SHA-1 members.
    (L, "catalog->exact_sha1_members",
     "1", "logic_catalog"),
    # No SHA-1 signature.
    (L, "catalog->sha1_signature",
     "1", "logic_catalog"),
    # Trust across OS rows.
    (L, "catalog->verified_on == row",
     "1", "logic_catalog"),
    # Publisher equated with WHQL.
    (L, "evidence->whql ||\n",
     "evidence->trusted_publisher ||\n", "logic_prompt"),
    # Unattended publisher prompt.
    (L, "if (!unattended && evidence->publisher_prompt)",
     "if (evidence->publisher_prompt)", "logic_prompt"),
    # Allow Vista finish actions.
    (L, "row == INF_VISTA && evidence->finish_install",
     "row == INF_7 && evidence->finish_install", "logic_prompt"),
    # An unattended run under Ignore from XP on.
    (L, "(!unattended || row == INF_2000)",
     "1", "logic_prompt"),
    # No qualified cancel path.
    (L, "!evidence->quiet_path || !evidence->cancel_path",
     "!evidence->quiet_path", "logic_prompt"),
    # A row of its own for Server 2003.
    (L, "minor <= 2",
     "minor <= 1", "logic_rows"),
    # Vista as 7.
    (L, "return INF_VISTA;",
     "return INF_7;", "logic_rows"),
)
