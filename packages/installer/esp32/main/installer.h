#ifndef INSTALLER_H
#define INSTALLER_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
void installer_run(void);
bool installer_udp_run(void);
void installer_set_stages(const char *value);
void installer_loaderjs_run(void);
void installer_udp_rx(const uint8_t *data, size_t len);
void installer_console_log_start(void);
#endif
