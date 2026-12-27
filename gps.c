/* the made-up receiver, the same on Windows and Linux */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gps.h"

const char *mode_names[] = {"Fixed", "Moving", "Off"};
const char *switches[] = {"Off", "On", "Undo"};

Settings set;
double lat, lon, heading;
static double start_lat, start_lon, north, east;
static int last_mode;

int find(const char *names[], const char *value) {
    for (int i = 0; i < 3; i++)
        if (!strcmp(names[i], value)) return i;
    return 0;
}

static int coordinate(const char *text, double max, double *out) {
    char *end;

    *out = strtod(text, &end);
    return end != text && !*end && fabs(*out) <= max;
}

int use_settings(const Settings *s) {
    double new_lat, new_lon;

    if (!coordinate(s->lat, 90, &new_lat) || !coordinate(s->lon, 180, &new_lon)) return 0;
    if (new_lat != start_lat || new_lon != start_lon || s->mode != set.mode) {
        lat = start_lat = new_lat;
        lon = start_lon = new_lon;
        north = east = 0;
    }
    set = *s;
    set.speed = fmax(0, fmin(2000, set.speed));
    if (set.mode != OFF) last_mode = set.mode;
    return 1;
}

void move(void) {
    double step = set.speed / 3.6, radius = fmax(300, step * 120), turn = (rand() / (double)RAND_MAX - 0.5) * 0.6;

    if (hypot(north, east) > radius) turn = fmax(-0.35, fmin(0.35, remainder(atan2(-east, -north) - heading, 2 * M_PI)));
    heading = fmod(heading + turn + 2 * M_PI, 2 * M_PI);
    north += cos(heading) * step;
    east += sin(heading) * step;
    lat = fmax(-90, fmin(90, start_lat + north / 111320));
    lon = remainder(start_lon + east / (111320 * fmax(0.01, cos(start_lat * M_PI / 180))), 360);
}

static int add_sentence(char *out, const char *fmt, ...) {
    char s[128];
    unsigned char sum = 0;
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    for (char *p = s; *p; p++) sum ^= *p;
    return sprintf(out, "$%s*%02X\r\n", s, sum);
}

static void angle(char *out, double value, int digits) {
    long m = lround(fabs(value) * 6000000);

    sprintf(out, "%0*ld%02ld.%05ld", digits, m / 6000000, m / 100000 % 60, m % 100000);
}

int nmea(char *out) {
    char la[24], lo[24], hms[16], date[8], ns = lat < 0 ? 'S' : 'N', ew = lon < 0 ? 'W' : 'E';
    double knots = set.mode == MOVING ? set.speed / 1.852 : 0;
    time_t now = time(NULL);
    struct tm *t = gmtime(&now);
    int n;

    angle(la, lat, 2);
    angle(lo, lon, 3);
    strftime(hms, sizeof hms, "%H%M%S.00", t);
    strftime(date, sizeof date, "%d%m%y", t);
    n = add_sentence(out, "GPGGA,%s,%s,%c,%s,%c,1,08,2.1,0.0,M,0.0,M,,", hms, la, ns, lo, ew);
    n += add_sentence(out + n, "GPGSA,A,3,02,05,07,12,15,21,25,29,,,,,3.0,2.1,2.1");
    n += add_sentence(out + n, "GPGSV,2,1,08,02,41,118,42,05,63,204,45,07,22,061,37,12,35,311,40");
    n += add_sentence(out + n, "GPGSV,2,2,08,15,18,165,35,21,52,282,43,25,28,035,38,29,12,240,33");
    n += add_sentence(out + n, "GPRMC,%s,A,%s,%c,%s,%c,%.2f,%.1f,%s,,,A", hms, la, ns, lo, ew, knots, heading * 180 / M_PI, date);
    return n;
}

/* without this programs keep showing the last position */
int nmea_lost(char *out) {
    int n = add_sentence(out, "GPGSA,A,1,,,,,,,,,,,,,,,");

    n += add_sentence(out + n, "GPGSV,1,1,00");
    return n + add_sentence(out + n, "GPRMC,,V,,,,,,,,,,N");
}

void state_text(char *out) {
    int moving = set.mode == MOVING;

    sprintf(out, "{\"mode\":\"%s\",\"lat\":%.6f,\"lon\":%.6f,\"accuracy\":%d,\"speed\":%.2f,\"heading\":%.1f,\"last\":\"%s\"}",
            mode_names[set.mode], lat, lon, moving ? 3 : 10, moving ? set.speed / 3.6 : 0, heading * 180 / M_PI, mode_names[last_mode]);
}
