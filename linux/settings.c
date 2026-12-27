#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rhinogps.h"

const char *mode_names[] = {"Fixed", "Moving", "Off"};
static const char *switches[] = {"Off", "On", "Undo"};

static int find(const char *names[], const char *value) {
    for (int i = 0; i < 3; i++)
        if (!strcmp(names[i], value)) return i;
    return 0;
}

int load_settings(Settings *s) {
    char line[128], key[16], value[16];
    int coords = 0;
    FILE *f = fopen(CONF, "r");

    *s = (Settings){"25.761700", "-80.191800", 5, FIXED, 0, BLOCK_OFF};
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " %15[A-Za-z] = %15s", key, value) != 2) continue;
        if (!strcmp(key, "Latitude")) strcpy(s->lat, value), coords |= 1;
        else if (!strcmp(key, "Longitude")) strcpy(s->lon, value), coords |= 2;
        else if (!strcmp(key, "Speed")) s->speed = atof(value);
        else if (!strcmp(key, "Mode")) s->mode = find(mode_names, value);
        else if (!strcmp(key, "Gpsd")) s->gpsd = find(switches, value) == 1;
        else if (!strcmp(key, "Block")) s->block = find(switches, value);
    }
    fclose(f);
    return coords == 3;
}

int save_settings(const Settings *s) {
    FILE *f = fopen(CONF, "w");

    if (!f) return 0;
    fprintf(f, "Latitude=%s\nLongitude=%s\nMode=%s\nSpeed=%g\nGpsd=%s\nBlock=%s\n",
            s->lat, s->lon, mode_names[s->mode], s->speed, switches[s->gpsd], switches[s->block]);
    return fclose(f) == 0;
}
