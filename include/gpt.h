#ifndef MT5867_GPT_H
#define MT5867_GPT_H

#include <stdint.h>

int gpt_write_default(void);
int gpt_inspect(void);
int gpt_find_part(const char *name, uint32_t *start_lba, uint32_t *num_lbas);

#endif /* MT5867_GPT_H */
