#pragma once
#include <helpers/KeyValueStore.h>

namespace olimexEth {
void configure(KeyValueStore* prefs);
void loop();
bool command(const char* command, char* reply);
}
