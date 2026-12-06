#ifndef BOXOS_SHELL_SHELL_H
#define BOXOS_SHELL_SHELL_H

#define SH_OK 0
#define SH_ERR 1
#define SH_HALT 2

int shell_exec(const char *line);
__attribute__((noreturn)) void shell_run(void);

#endif
