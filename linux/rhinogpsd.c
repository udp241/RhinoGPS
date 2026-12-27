#define _GNU_SOURCE
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "rhinogps.h"

#ifndef DATADIR
#define DATADIR "/usr/local/share/rhinogps"
#endif
#ifndef PANEL
#define PANEL "/usr/local/bin/rhinogps"
#endif

#define RUN_DIR      "/run/rhinogps"
#define NMEA_SOCKET  RUN_DIR "/nmea.sock"
#define NMEA_PORT    10110
#define GPSD_SOCKET  "/run/gpsd.sock"
#define GEOLOCATION  "/etc/geolocation"
#define GEOCLUE_CONF "/etc/geoclue/conf.d/90-rhinogps.conf"
#define HOSTS        "/etc/hosts"
#define HOSTS_SAVED  "/etc/hosts.rhinogps"
#define BLOCKLIST    DATADIR "/blocklist.txt"
#define BLOCK_START  "# === RhinoGPS Location Blocking ===\n"
#define BLOCK_END    "# === End RhinoGPS Location Blocking ===\n"
#define MAX_APPS     8

/* GeoClue 2.8 can hang at startup if the static source and its own lookups are both on */
static const char geoclue_on[] =
    "[static-source]\nenable=true\n"
    "[network-nmea]\nenable=true\nnmea-socket=" NMEA_SOCKET "\n"
    "[wifi]\nenable=false\n"
    "[3g]\nenable=false\n"
    "[cdma]\nenable=false\n"
    "[modem-gps]\nenable=false\n"
    "[ip]\nenable=false\n";
static const char geoclue_off[] =
    "[static-source]\nenable=false\n"
    "[network-nmea]\nenable=true\nnmea-socket=" NMEA_SOCKET "\n";

static struct { int fd, live; } apps[MAX_APPS];
static int gpsd_ok, restart_later;

static void note(const char *fmt, ...) {
    char text[256];
    FILE *f = fopen(DRIVER_LOG, "a");
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    puts(text);
    if (!f) return;
    fprintf(f, "%s\n", text);
    fclose(f);
}

static void write_state(void) {
    char text[256];
    FILE *f = fopen(STATE ".new", "w");

    if (!f) return;
    state_text(text);
    fprintf(f, "%s\n", text);
    fclose(f);
    rename(STATE ".new", STATE);
}

static void restart_geoclue(void) {
    restart_later = 0;
    if (system("systemctl try-restart geoclue.service")) note("Could not restart GeoClue");
}

static int write_geoclue_conf(const char *text) {
    char old[512] = "";
    FILE *f = fopen(GEOCLUE_CONF, "r");

    if (f) {
        old[fread(old, 1, sizeof old - 1, f)] = 0;
        fclose(f);
        if (!strcmp(old, text)) return 0;
    }
    if (!(f = fopen(GEOCLUE_CONF, "w"))) {
        note("Could not write %s: %m", GEOCLUE_CONF);
        return 0;
    }
    fputs(text, f);
    fclose(f);
    return 1;
}

/* an /etc/geolocation that was there before is put aside while RhinoGPS is on */
static void static_location(void) {
    char line[16] = "";
    FILE *f = fopen(GEOLOCATION, "r");

    if (f) {
        if (!fgets(line, sizeof line, f)) line[0] = 0;
        fclose(f);
        if (!strncmp(line, "# RhinoGPS", 10)) {
            if (set.mode != FIXED) unlink(GEOLOCATION);
        } else if (set.mode != OFF) {
            rename(GEOLOCATION, GEOLOCATION ".saved");
        }
    }
    if (set.mode == OFF && access(GEOLOCATION, F_OK)) rename(GEOLOCATION ".saved", GEOLOCATION);
    if (set.mode != FIXED) return;
    if (!(f = fopen(GEOLOCATION, "w"))) {
        note("Could not write %s: %m", GEOLOCATION);
        return;
    }
    fprintf(f, "# RhinoGPS\n%.6f\n%.6f\n0\n10\n", lat, lon);
    fclose(f);
}

static void block(int on) {
    char line[1024], host[256];
    int found = 0, ours = 0, count = 0, newline = 1, failed;
    FILE *in = fopen(HOSTS, "r"), *out = fopen(HOSTS ".new", "w"), *list = on ? fopen(BLOCKLIST, "r") : NULL;

    if (!in || !out || (on && !list)) {
        note("Could not change %s: %m", HOSTS);
        if (in) fclose(in);
        if (out) fclose(out);
        if (list) fclose(list);
        unlink(HOSTS ".new");
        return;
    }
    while (fgets(line, sizeof line, in)) {
        if (!strcmp(line, BLOCK_START)) {
            found = ours = 1;
            continue;
        }
        if (ours && (!strncmp(line, "127.0.0.1 ", 10) || !strncmp(line, "::1 ", 4))) continue;
        if (ours && !strcmp(line, BLOCK_END)) {
            ours = 0;
            continue;
        }
        ours = 0;
        fputs(line, out);
        newline = line[strlen(line) - 1] == '\n';
    }
    if (on) {
        fprintf(out, "%s%s", newline ? "" : "\n", BLOCK_START);
        while (fgets(line, sizeof line, list))
            if (sscanf(line, " %255[a-zA-Z0-9.-]", host) == 1) {
                fprintf(out, "127.0.0.1 %s\n::1 %s\n", host, host);
                count++;
            }
        fputs(BLOCK_END, out);
    }
    failed = ferror(in) || ferror(out) || fflush(out) || fsync(fileno(out));
    fclose(in);
    fclose(out);
    if (list) fclose(list);
    if (!failed && on && !found) failed = system("cp -p " HOSTS " " HOSTS_SAVED);
    if (!failed && (on || found)) failed = rename(HOSTS ".new", HOSTS);
    unlink(HOSTS ".new");
    if (failed) note("Could not change %s", HOSTS);
    else if (on) note("Blocking %d names in %s", count, HOSTS);
    else if (found) note("Block removed from %s", HOSTS);
}

static void undo_block(void) {
    block(0);
    if (access(HOSTS_SAVED, F_OK)) return;
    if (system("cmp -s " HOSTS " " HOSTS_SAVED) && !system("cp -p " HOSTS " " HOSTS ".before-undo"))
        note("%s had other changes too, they are in %s.before-undo", HOSTS, HOSTS);
    rename(HOSTS_SAVED, HOSTS);
    note("%s is back to how it was", HOSTS);
}

/* gpsd reads the same sentences over udp, + adds that source and - takes it away */
static int gpsd_source(char op) {
    struct sockaddr_un addr = {AF_UNIX, GPSD_SOCKET};
    struct timeval wait = {2, 0};
    char reply[32];
    int n = 0, fd = socket(AF_UNIX, SOCK_STREAM, 0);

    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    if (!connect(fd, (struct sockaddr *)&addr, sizeof addr)) {
        dprintf(fd, "%cudp://127.0.0.1:%d\r\n", op, NMEA_PORT);
        n = read(fd, reply, sizeof reply);
    }
    close(fd);
    return n > 0;
}

static void feed_gpsd(const char *text, int n) {
    static int fd = -1;
    struct sockaddr_in to = {AF_INET, htons(NMEA_PORT), {htonl(INADDR_LOOPBACK)}};

    if (fd < 0) fd = socket(AF_INET, SOCK_DGRAM, 0);
    sendto(fd, text, n, 0, (struct sockaddr *)&to, sizeof to);
}

static void gpsd(int on) {
    char text[256];

    if (!on) {
        if (!gpsd_ok) return;
        feed_gpsd(text, nmea_lost(text));
        usleep(300000);
        gpsd_source('-');
        gpsd_ok = 0;
        return;
    }
    gpsd_ok = gpsd_source('+') || (!system("systemctl start gpsd.socket") && gpsd_source('+'));
    if (gpsd_ok) note("gpsd has the position on port 2947");
    else note("gpsd doesn't answer, is it installed?");
}

static int apps_open(void) {
    int n = 0;

    for (int i = 0; i < MAX_APPS; i++) n += apps[i].fd >= 0;
    return n;
}

static void drop(int i) {
    close(apps[i].fd);
    apps[i].fd = -1;
    apps[i].live = 0;
    if (restart_later && !apps_open()) restart_geoclue();
}

static void send_fix(int i) {
    char text[512];
    int n = nmea(text);

    apps[i].live = 1;
    if (send(apps[i].fd, text, n, MSG_DONTWAIT) < 0) drop(i);
}

/* an open app is switched over with fixes from the receiver, those come first in GeoClue,
   and GeoClue is only restarted when nobody uses it anymore */
static void switch_geoclue(int on, int starting) {
    if (!write_geoclue_conf(on ? geoclue_on : geoclue_off) && !(on && starting)) return;
    if (!on || !apps_open()) {
        restart_geoclue();
        return;
    }
    restart_later = 1;
    for (int i = 0; i < MAX_APPS; i++)
        if (apps[i].fd >= 0) send_fix(i);
}

static void apply(void) {
    static struct timespec seen;
    static int started;
    Settings now, old = set;
    struct stat st;
    int feed;

    if (stat(CONF, &st) || !memcmp(&st.st_mtim, &seen, sizeof seen) || !load_settings(&now) || !use_settings(&now)) return;
    seen = st.st_mtim;
    static_location();
    if (!started || (set.mode == OFF) != (old.mode == OFF)) switch_geoclue(set.mode != OFF, !started);
    if (!started || set.block != old.block) {
        if (set.block == BLOCK_UNDO) undo_block();
        else block(set.block);
    }
    feed = set.gpsd && set.mode != OFF;
    if (feed != (old.gpsd && old.mode != OFF)) gpsd(feed);
    started = 1;
    write_state();
}

static void tick(void) {
    char text[512];

    apply();
    if (set.mode == OFF) return;
    if (set.mode == MOVING) {
        move();
        write_state();
    }
    /* an app that already got moving fixes keeps getting them after a switch to fixed,
       GeoClue ignores the static location for 30 seconds after the last one */
    for (int i = 0; i < MAX_APPS; i++)
        if (apps[i].fd >= 0 && (set.mode == MOVING || apps[i].live)) send_fix(i);
    if (!gpsd_ok) return;
    if (time(NULL) % 10 == 0) gpsd_source('+');
    feed_gpsd(text, nmea(text));
}

void open_panel(void) {
    if (fork()) return;
    setsid();
    signal(SIGCHLD, SIG_DFL);
    if (freopen("/dev/null", "r", stdin) && freopen("/dev/null", "w", stdout)) execl(PANEL, PANEL, (char *)NULL);
    _exit(1);
}

int change_mode(int mode) {
    Settings s;

    if (!load_settings(&s)) return 0;
    s.mode = mode;
    return save_settings(&s);
}

int read_state(char *out, int size) {
    FILE *f = fopen(STATE, "r");
    int ok = f && fgets(out, size, f);

    if (f) fclose(f);
    return ok;
}

int wait_for_command(void) {
    struct pollfd p = {0, POLLIN, 0};

    return poll(&p, 1, 1000) > 0;
}

int main(int argc, char **argv) {
    struct sockaddr_un addr = {AF_UNIX, NMEA_SOCKET};
    struct pollfd p[MAX_APPS + 1];
    struct timespec now;
    time_t last = 0;
    char in[64];
    int fd, i;

    if (argc > 1 && !strncmp(argv[1], "chrome-extension:", 17)) {
        signal(SIGCHLD, SIG_IGN);
        return browser();
    }
    umask(022);
    setlinebuf(stdout);
    if (argc > 1 && !strcmp(argv[1], "--undo")) {
        set.mode = OFF;
        static_location();
        unlink(GEOCLUE_CONF);
        restart_geoclue();
        undo_block();
        gpsd_source('-');
        return 0;
    }
    signal(SIGPIPE, SIG_IGN);
    srand(time(NULL));
    for (i = 0; i < MAX_APPS; i++) apps[i].fd = -1;
    mkdir(RUN_DIR, 0755);
    unlink(NMEA_SOCKET);
    p[MAX_APPS] = (struct pollfd){socket(AF_UNIX, SOCK_STREAM, 0), POLLIN, 0};
    if (bind(p[MAX_APPS].fd, (struct sockaddr *)&addr, sizeof addr) || chmod(NMEA_SOCKET, 0666) || listen(p[MAX_APPS].fd, 4)) {
        perror(NMEA_SOCKET);
        return 1;
    }
    for (;;) {
        for (i = 0; i < MAX_APPS; i++) p[i] = (struct pollfd){apps[i].fd, POLLIN, 0};
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec != last) {
            last = now.tv_sec;
            tick();
            continue;
        }
        if (poll(p, MAX_APPS + 1, 1000 - now.tv_nsec / 1000000) <= 0) continue;
        for (i = 0; i < MAX_APPS; i++)
            if (p[i].revents && read(p[i].fd, in, sizeof in) <= 0) drop(i);
        if (p[MAX_APPS].revents && (fd = accept(p[MAX_APPS].fd, NULL, NULL)) >= 0) {
            for (i = 0; i < MAX_APPS && apps[i].fd >= 0; i++);
            if (i == MAX_APPS) {
                close(fd);
                continue;
            }
            apps[i].fd = fd;
            if (set.mode == MOVING) send_fix(i);
        }
    }
}
