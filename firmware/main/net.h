#pragma once

#include <stdbool.h>

void net_start(void);
bool net_ready(void);
void net_publish(const char *topic, const char *payload, bool retain);
