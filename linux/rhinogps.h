#include "../gps.h"

#define CONF       "/etc/rhinogps.conf"
#define STATE      "/run/rhinogps/state"
#define DRIVER_LOG "/run/rhinogps/log"

int load_settings(Settings *s);
int save_settings(const Settings *s);
