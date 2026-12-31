/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Compiled, not run, by build64.py with the AMD64 compiler: the structures
 * this repository declares itself against the kit's headers where they have
 * them, and against the public x64 offsets where they do not. A wrong
 * layout is an array of negative size. */
#include "../portinf_api.h"
#include "../toolhelp64.h"
#include "../setupx64.h"
#include <wintrust.h>
#include <cfgmgr32.h>

#define SAME(name, condition) typedef char name[(condition) ? 1 : -1]
#define AT(type, member) FIELD_OFFSET(type, member)

SAME(pointer_width, sizeof(void *) == 8 && sizeof(long) == 4 && sizeof(WCHAR) == 2);

SAME(node_size, sizeof(INF_DRIVER_NODE) == sizeof(SP_DRVINFO_DATA_V2_A));
SAME(node_type, AT(INF_DRIVER_NODE, type) == AT(SP_DRVINFO_DATA_V2_A, DriverType));
SAME(node_reserved, AT(INF_DRIVER_NODE, reserved) == AT(SP_DRVINFO_DATA_V2_A, Reserved));
SAME(node_text, AT(INF_DRIVER_NODE, description) == AT(SP_DRVINFO_DATA_V2_A, Description));
SAME(node_provider, AT(INF_DRIVER_NODE, provider) == AT(SP_DRVINFO_DATA_V2_A, ProviderName));
SAME(node_date, AT(INF_DRIVER_NODE, date) == AT(SP_DRVINFO_DATA_V2_A, DriverDate));
SAME(node_version, AT(INF_DRIVER_NODE, version_low) == AT(SP_DRVINFO_DATA_V2_A, DriverVersion));
SAME(wide_size, sizeof(INF_DRIVER_NODE_W) == sizeof(SP_DRVINFO_DATA_V2_W));
SAME(wide_reserved, AT(INF_DRIVER_NODE_W, reserved) == AT(SP_DRVINFO_DATA_V2_W, Reserved));
SAME(wide_text, AT(INF_DRIVER_NODE_W, description) == AT(SP_DRVINFO_DATA_V2_W, Description));
SAME(wide_version, AT(INF_DRIVER_NODE_W, version_low) == AT(SP_DRVINFO_DATA_V2_W, DriverVersion));

/* dwUIContext follows dwProvFlags inside the x64 size and stays zero. */
SAME(trust_size, sizeof(INF_TRUST_DATA) == 80 && sizeof(WINTRUST_DATA) >= 80);
SAME(trust_policy, AT(INF_TRUST_DATA, policy) == AT(WINTRUST_DATA, pPolicyCallbackData));
SAME(trust_ui, AT(INF_TRUST_DATA, ui) == AT(WINTRUST_DATA, dwUIChoice));
SAME(trust_catalog, AT(INF_TRUST_DATA, catalog) == AT(WINTRUST_DATA, pCatalog));
SAME(trust_state, AT(INF_TRUST_DATA, state) == AT(WINTRUST_DATA, hWVTStateData));
SAME(trust_flags, AT(INF_TRUST_DATA, provider_flags) == AT(WINTRUST_DATA, dwProvFlags));
SAME(member_catalog, AT(INF_TRUST_CATALOG, catalog) == AT(WINTRUST_CATALOG_INFO, pcwszCatalogFilePath));
SAME(member_file, AT(INF_TRUST_CATALOG, member_file) == AT(WINTRUST_CATALOG_INFO, hMemberFile));
SAME(member_hash, AT(INF_TRUST_CATALOG, hash_size) == AT(WINTRUST_CATALOG_INFO, cbCalculatedFileHash));
SAME(member_context, AT(INF_TRUST_CATALOG, catalog_context) == AT(WINTRUST_CATALOG_INFO, pcCatalogContext));

/* The kit has no mscat.h or softpub.h: CATALOG_INFO, CRYPTCATMEMBER,
 * SIP_INDIRECT_DATA and DRIVER_VER_INFO. */
SAME(catalog_info, sizeof(INF_CATALOG_INFO) == 4 + 2 * MAX_PATH);
SAME(cat_member_tag, AT(INF_CAT_MEMBER, tag) == 8 && AT(INF_CAT_MEMBER, file) == 16);
SAME(cat_member_subject, AT(INF_CAT_MEMBER, subject) == 24 && AT(INF_CAT_MEMBER, flags) == 40);
SAME(cat_member_indirect, AT(INF_CAT_MEMBER, indirect) == 48 && AT(INF_CAT_MEMBER, reserved_handle) == 64);
SAME(indirect_algorithm, AT(INF_INDIRECT, algorithm) == 24 && AT(INF_INDIRECT, digest) == 48);
SAME(driver_version, AT(INF_DRIVER_VER_INFO, reserved1) == 8 && AT(INF_DRIVER_VER_INFO, platform) == 24 &&
                     AT(INF_DRIVER_VER_INFO, version_text) == 32 &&
                     AT(INF_DRIVER_VER_INFO, signer) == 32 + 4 * MAX_PATH);

/* The kit has no tlhelp32.h. */
SAME(process_entry, AT(PROCESSENTRY32, th32DefaultHeapID) == 16 && AT(PROCESSENTRY32, szExeFile) == 44 &&
                    sizeof(PROCESSENTRY32) == 304);
SAME(module_entry, AT(MODULEENTRY32, modBaseAddr) == 24 && AT(MODULEENTRY32, hModule) == 40 &&
                   AT(MODULEENTRY32, szModule) == 48 && sizeof(MODULEENTRY32) == 568);

/* Both ends of the session: 32-bit fields, then byte arrays. The other
 * end asserts the same sizes in test/tx64_launch.c. */
SAME(request_size, sizeof(struct setup_x64_request) == 21 * 4 + SETUP_SERIAL_CHOICE + SETUP_ROOT + SETUP_FOLDER + 48);
SAME(reply_size, sizeof(struct setup_x64_reply) == 19 * 4 + 80);
