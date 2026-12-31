#ifndef MT5867_BOOT_H
#define MT5867_BOOT_H

int mt5867_rtpm_load_and_start(void);
int mt5867_bootcheck(const char *override_part, int dry_run);

#endif /* MT5867_BOOT_H */
