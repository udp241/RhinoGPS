/* started by the browser for the extension, passes on every change */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "gps.h"

static void tell_browser(const char *text) {
    uint32_t len = strlen(text);

    fwrite(&len, 4, 1, stdout);
    fwrite(text, 1, len, stdout);
    fflush(stdout);
}

/* only the extension's menu sends these, websites can't reach it */
static int menu_command(void) {
    char text[64], change[32];
    uint32_t len;

    if (read(0, &len, 4) != 4 || len >= sizeof text || read(0, text, len) != len) return 0;
    text[len] = 0;
    if (!strcmp(text, "{\"panel\":true}")) open_panel();
    for (int i = 0; i < 3; i++) {
        sprintf(change, "{\"mode\":\"%s\"}", mode_names[i]);
        if (!strcmp(text, change) && !change_mode(i)) tell_browser("{\"error\":\"Could not save the settings\"}");
    }
    return 1;
}

int browser(void) {
    char state[256], last[256] = "";

    for (;;) {
        if (!read_state(state, sizeof state)) strcpy(state, "{\"mode\":\"Off\"}");
        if (strcmp(state, last)) {
            strcpy(last, state);
            tell_browser(state);
        }
        if (wait_for_command() && !menu_command()) return 0;
    }
}
