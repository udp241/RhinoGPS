#define CONF       "/etc/rhinogps.conf"
#define STATE      "/run/rhinogps/state"
#define DRIVER_LOG "/run/rhinogps/log"

enum { FIXED, MOVING, OFF };
enum { BLOCK_OFF, BLOCK_ON, BLOCK_UNDO };

typedef struct {
    char lat[16], lon[16];
    double speed;
    int mode, gpsd, block;
} Settings;

extern const char *mode_names[];

int load_settings(Settings *s);
int save_settings(const Settings *s);
