#ifndef MT5867_SHELL_H
#define MT5867_SHELL_H

typedef struct {
    const char *name;
    int (*handler)(int argc, const char *const argv[]);
    const char *usage;
} shell_cmd_t;

int  shell_run_line(const char *line);
void shell_main_loop(void);

#endif /* MT5867_SHELL_H */
