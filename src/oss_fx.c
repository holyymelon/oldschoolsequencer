/* SPDX-License-Identifier: GPL-3.0-only */
/* OLDSCHOOL's shared effects (to come): for now the sends go nowhere. */
#include "oss_eng.h"

void fx_block(float *l, float *r, const float *d, const float *rv, const float *ch, uint32_t n)
{
    (void)l; (void)r; (void)d; (void)rv; (void)ch; (void)n;
}
uint32_t fx_idle(void) { return 1; }
void fx_init(void) {}
