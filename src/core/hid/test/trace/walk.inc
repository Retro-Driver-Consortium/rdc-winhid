/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Included at the end of the temporary walker translation unit. */
static void TraceItem(void *ctx, const HP_ITEM *item)
{
    ULONG i;

    (void)ctx;
    printf("item app=%08lx collection=%08lx logical=%u page=%lx id=%u bit=%lu size=%lu count=%lu log=%ld,%ld",
           item->AppUsage, item->CollUsage, item->LogicalNo, item->G->UsagePage,
           item->G->ReportId, item->BitOff, item->Size, item->Count, item->G->LogMin, item->G->LogMax);
    for (i = 0; i < item->NUsages; i++) printf(" usage=%08lx", item->Usages[i]);
    if (item->HasRange) printf(" range=%08lx..%08lx", item->UMin, item->UMax);
    putchar('\n');
}

void TraceWalk(const UCHAR *desc, ULONG len)
{
    HP_REPORT reports[MAX_IDS];
    UCHAR ids;
    int i, count, rc;

    rc = HidWalk(desc, len, TraceItem, NULL, reports, &count, &ids);
    printf("walk rc=%d ids=%u slots=%d\n", rc, ids, count);
    for (i = 0; i < count; i++) {
        printf("report-size id=%u input=%u output=%u feature=%u\n",
               reports[i].Id, reports[i].Bits[0], reports[i].Bits[1], reports[i].Bits[2]);
    }
}
