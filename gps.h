enum { FIXED, MOVING, OFF };
enum { BLOCK_OFF, BLOCK_ON, BLOCK_UNDO };

typedef struct {
    char lat[16], lon[16];
    double speed;
    int mode, gpsd, block;
} Settings;

extern const char *mode_names[], *switches[];
extern Settings set;
extern double lat, lon, heading;

int find(const char *names[], const char *value);
int use_settings(const Settings *s);
void move(void);
int nmea(char *out);
int nmea_lost(char *out);
void state_text(char *out);

/* browser.c, the last four are different on Windows and Linux */
int browser(void);
int read_state(char *out, int size);
int wait_for_command(void);
void open_panel(void);
int change_mode(int mode);
