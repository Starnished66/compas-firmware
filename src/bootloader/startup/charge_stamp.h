#ifndef CHARGE_STAMP_H
#define CHARGE_STAMP_H
#include <stdbool.h>
/* False means this boot must continue normally. */
bool charge_stamp_matches(void);
#endif
