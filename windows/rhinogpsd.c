#define _WIN32_WINNT 0x0A00
#define NOGDI
#include <winsock2.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <newdev.h>
#include <setupapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <time.h>
#include "../gps.h"

#define KEY         "SOFTWARE\\RhinoGPS"
#define NOW         KEY "\\Now"
#define RULES       "SOFTWARE\\Policies\\Microsoft\\Windows\\LocationAndSensors"
#define NO_LOOKUPS  "DisableWindowsLocationProvider"
#define RECEIVER    "Root\\gnssUmdf"
#define SERVICE     "RhinoGPS"
#define SET_MODE    128
#define GPSD_PORT   2947
#define NMEA_PORT   10110
#define HOSTS       "C:\\Windows\\System32\\drivers\\etc\\hosts"
#define HOSTS_SAVED HOSTS ".rhinogps"
#define BLOCK_START "# === RhinoGPS Location Blocking ===\r\n"
#define BLOCK_END   "# === End RhinoGPS Location Blocking ===\r\n"
#define MAX_APPS    16

#ifndef CM_DISABLE_PERSIST
#define CM_DISABLE_PERSIST 8
#endif

static char dir[MAX_PATH];
static struct { SOCKET s; int nmea, watching; } apps[MAX_APPS];
static SOCKET ports[2] = {INVALID_SOCKET, INVALID_SOCKET};
static HANDLE wake;
static int stopping;

static char *in_dir(const char *name) {
    static char path[MAX_PATH + 32];

    snprintf(path, sizeof path, "%s\\%s", dir, name);
    return path;
}

static void note(const char *fmt, ...) {
    va_list ap;
    FILE *f = fopen(in_dir("log.txt"), "a");

    if (!f) return;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static int get(const char *name, char *value, DWORD size) {
    return !RegGetValueA(HKEY_LOCAL_MACHINE, KEY, name, RRF_RT_REG_SZ, NULL, value, &size);
}

static int load_settings(Settings *s) {
    char value[16];

    *s = (Settings){"", "", 5, FIXED, 0, BLOCK_OFF};
    if (!get("Latitude", s->lat, sizeof s->lat) || !get("Longitude", s->lon, sizeof s->lon)) return 0;
    if (get("Speed", value, sizeof value)) s->speed = atof(value);
    if (get("Mode", value, sizeof value)) s->mode = find(mode_names, value);
    if (get("Gpsd", value, sizeof value)) s->gpsd = find(switches, value) == 1;
    if (get("Block", value, sizeof value)) s->block = find(switches, value);
    return 1;
}

static void write_state(void) {
    static char last[256];
    char text[256];

    state_text(text);
    if (!strcmp(text, last)) return;
    strcpy(last, text);
    RegSetKeyValueA(HKEY_LOCAL_MACHINE, NOW, "State", REG_SZ, text, strlen(text) + 1);
}

static DEVINST find_receiver(void) {
    static char ids[32768];
    char hardware[256];
    DEVINST dev;
    ULONG size;

    if (CM_Get_Device_ID_ListA("ROOT", ids, sizeof ids, CM_GETIDLIST_FILTER_ENUMERATOR)) return 0;
    for (char *id = ids; *id; id += strlen(id) + 1) {
        size = sizeof hardware;
        if (CM_Locate_DevNodeA(&dev, id, 0) || CM_Get_DevNode_Registry_PropertyA(dev, CM_DRP_HARDWAREID, NULL, hardware, &size, 0)) continue;
        if (!_stricmp(hardware, RECEIVER)) return dev;
    }
    return 0;
}

/* on: programs only get our receiver. off: it's unplugged and Windows looks for the location itself again */
static void use_receiver(int on) {
    DEVINST dev = find_receiver();
    DWORD rule = 0, size = sizeof rule, one = 1;
    ULONG state, problem = 0;
    SC_HANDLE manager, location;
    SERVICE_STATUS status;
    int failed;

    if (!dev) {
        note("The RhinoGPS driver isn't installed");
        return;
    }
    RegGetValueA(HKEY_LOCAL_MACHINE, RULES, NO_LOOKUPS, RRF_RT_REG_DWORD, NULL, &rule, &size);
    CM_Get_DevNode_Status(&state, &problem, dev, 0);
    if (on == (rule == 1) && on == (problem != CM_PROB_DISABLED)) return;
    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    location = OpenServiceA(manager, "lfsvc", SERVICE_STOP | SERVICE_START | SERVICE_QUERY_STATUS);
    ControlService(location, SERVICE_CONTROL_STOP, &status);
    for (int i = 0; i < 50 && QueryServiceStatus(location, &status) && status.dwCurrentState != SERVICE_STOPPED; i++) Sleep(100);
    if (on) RegSetKeyValueA(HKEY_LOCAL_MACHINE, RULES, NO_LOOKUPS, REG_DWORD, &one, sizeof one);
    else RegDeleteKeyValueA(HKEY_LOCAL_MACHINE, RULES, NO_LOOKUPS);
    failed = on ? CM_Enable_DevNode(dev, 0) : CM_Disable_DevNode(dev, CM_DISABLE_UI_NOT_OK | CM_DISABLE_PERSIST);
    if (failed) note("Could not turn the GPS receiver %s, error %d", on ? "on" : "off", failed);
    StartServiceA(location, 0, NULL);
    CloseServiceHandle(location);
    CloseServiceHandle(manager);
}

static char *read_file(const char *name) {
    FILE *f = fopen(name, "rb");
    char *text;
    long size;

    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    text = calloc(1, size + 1);
    if (text && fread(text, 1, size, f) != size) {
        free(text);
        text = NULL;
    }
    fclose(f);
    return text;
}

static int same_file(const char *a, const char *b) {
    char *x = read_file(a), *y = read_file(b);
    int same = x && y && !strcmp(x, y);

    free(x);
    free(y);
    return same;
}

/* a virus scanner may have it open for a moment */
static int replace(const char *file, const char *by) {
    for (int i = 0; i < 10; i++) {
        if (MoveFileExA(by, file, MOVEFILE_REPLACE_EXISTING)) return 1;
        Sleep(200);
    }
    return 0;
}

/* our part is between the two comment lines. older versions didn't write the second one,
   what they added counts as part of the file and stays */
static void block(int on) {
    char *text = read_file(HOSTS), *list = read_file(in_dir("blocklist.txt")), *end = text ? strstr(text, BLOCK_END) : NULL;
    char *start = NULL, *p = text, host[256];
    int count = 0, ok = 0;
    FILE *f;

    while (end && (p = strstr(p, BLOCK_START)) && p < end) start = p++;
    if (start) {
        end += strlen(BLOCK_END);
        memmove(start, end, strlen(end) + 1);
    }
    if (on || start) {
        f = text && list ? fopen(HOSTS ".new", "wb") : NULL;
        if (f) {
            fputs(text, f);
            if (on) {
                fprintf(f, "%s%s", *text && text[strlen(text) - 1] != '\n' ? "\r\n" : "", BLOCK_START);
                for (p = strtok(list, "\r\n"); p; p = strtok(NULL, "\r\n"))
                    if (sscanf(p, " %255[a-zA-Z0-9.-]", host) == 1) {
                        fprintf(f, "127.0.0.1 %s\r\n::1 %s\r\n", host, host);
                        count++;
                    }
                fputs(BLOCK_END, f);
            }
            ok = !ferror(f);
            ok &= !fclose(f);
        }
        if (ok && on && !start) ok = CopyFileA(HOSTS, HOSTS_SAVED, FALSE);
        if (ok && !same_file(HOSTS, HOSTS ".new")) ok = replace(HOSTS, HOSTS ".new");
        if (!ok) note("Could not change %s", HOSTS);
        else if (on) note("Blocking %d names in %s", count, HOSTS);
        else note("Block removed from %s", HOSTS);
        remove(HOSTS ".new");
    }
    free(text);
    free(list);
}

static void undo_block(void) {
    block(0);
    if (_access(HOSTS_SAVED, 0)) return;
    if (!same_file(HOSTS, HOSTS_SAVED) && CopyFileA(HOSTS, HOSTS ".before-undo", FALSE))
        note("%s had other changes too, they are in %s.before-undo", HOSTS, HOSTS);
    note(replace(HOSTS, HOSTS_SAVED) ? "%s is back to how it was" : "Could not change %s", HOSTS);
}

static SOCKET listen_on(int port) {
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);

    if (bind(s, (struct sockaddr *)&addr, sizeof addr) || listen(s, 4)) {
        note("Port %d is taken by another program", port);
        closesocket(s);
        return INVALID_SOCKET;
    }
    WSAEventSelect(s, wake, FD_ACCEPT);
    return s;
}

static void drop(int i) {
    closesocket(apps[i].s);
    apps[i].s = INVALID_SOCKET;
}

static void send_text(int i, const char *text) {
    if (send(apps[i].s, text, strlen(text), 0) < 0) drop(i);
}

/* the same sentences gpsd gets on Linux, or the reports it makes from them */
static void send_position(int i, int lost) {
    char text[512], now[32];
    time_t t = time(NULL);

    if (apps[i].s == INVALID_SOCKET || !apps[i].watching) return;
    strftime(now, sizeof now, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&t));
    if (apps[i].nmea) (lost ? nmea_lost : nmea)(text);
    else if (lost) sprintf(text, "{\"class\":\"TPV\",\"device\":\"RhinoGPS\",\"mode\":1,\"time\":\"%s\"}\r\n", now);
    else sprintf(text, "{\"class\":\"TPV\",\"device\":\"RhinoGPS\",\"mode\":3,\"time\":\"%s\",\"lat\":%.6f,\"lon\":%.6f,\"alt\":0.0,\"track\":%.1f,\"speed\":%.3f}\r\n",
                 now, lat, lon, heading * 180 / M_PI, set.mode == MOVING ? set.speed / 3.6 : 0);
    send_text(i, text);
}

static void feed(int on) {
    int i;

    if (on) {
        ports[0] = listen_on(GPSD_PORT);
        ports[1] = listen_on(NMEA_PORT);
        if (ports[0] != INVALID_SOCKET) note("Navigation programs get the position from port %d like with gpsd, or as NMEA from port %d", GPSD_PORT, NMEA_PORT);
        return;
    }
    for (i = 0; i < 2; i++) {
        closesocket(ports[i]);
        ports[i] = INVALID_SOCKET;
    }
    for (i = 0; i < MAX_APPS; i++) {
        send_position(i, 1);
        drop(i);
    }
}

static void serve_apps(void) {
    char in[512];
    SOCKET s;
    int i, n;

    for (int port = 0; port < 2; port++)
        while (ports[port] != INVALID_SOCKET && (s = accept(ports[port], NULL, NULL)) != INVALID_SOCKET) {
            for (i = 0; i < MAX_APPS && apps[i].s != INVALID_SOCKET; i++);
            if (i == MAX_APPS) {
                closesocket(s);
                continue;
            }
            apps[i].s = s;
            apps[i].nmea = apps[i].watching = port;
            WSAEventSelect(s, wake, FD_READ | FD_CLOSE);
            if (!port) send_text(i, "{\"class\":\"VERSION\",\"release\":\"3.25\",\"rev\":\"RhinoGPS\",\"proto_major\":3,\"proto_minor\":15}\r\n");
        }
    for (i = 0; i < MAX_APPS; i++) {
        if (apps[i].s == INVALID_SOCKET) continue;
        n = recv(apps[i].s, in, sizeof in - 1, 0);
        if (n == 0 || (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) drop(i);
        if (n <= 0) continue;
        in[n] = 0;
        if (!strstr(in, "?WATCH=")) continue;
        apps[i].nmea = strstr(in, "\"nmea\":true") != NULL;
        apps[i].watching = !strstr(in, "\"enable\":false");
        send_text(i, "{\"class\":\"DEVICES\",\"devices\":[{\"class\":\"DEVICE\",\"path\":\"RhinoGPS\",\"driver\":\"NMEA0183\"}]}\r\n");
        send_text(i, apps[i].watching ? "{\"class\":\"WATCH\",\"enable\":true}\r\n" : "{\"class\":\"WATCH\",\"enable\":false}\r\n");
    }
}

static void apply(void) {
    static int started;
    Settings now, old = set;

    if (!load_settings(&now) || !use_settings(&now)) return;
    if (!started || (set.mode == OFF) != (old.mode == OFF)) use_receiver(set.mode != OFF);
    if (!started || set.block != old.block) {
        if (set.block == BLOCK_UNDO) undo_block();
        else block(set.block);
    }
    if (set.gpsd != old.gpsd) feed(set.gpsd);
    started = 1;
}

static void run(void) {
    time_t last = 0, now;
    SYSTEMTIME t;
    WSADATA wsa;
    HKEY key;

    srand(time(NULL));
    WSAStartup(MAKEWORD(2, 2), &wsa);
    wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    remove(in_dir("log.txt"));
    for (int i = 0; i < MAX_APPS; i++) apps[i].s = INVALID_SOCKET;
    /* the driver takes the position from here while it moves, a restart of Windows clears it */
    if (!RegCreateKeyExA(HKEY_LOCAL_MACHINE, NOW, 0, NULL, REG_OPTION_VOLATILE, KEY_WRITE, NULL, &key, NULL)) RegCloseKey(key);
    while (!stopping) {
        apply();
        if ((now = time(NULL)) != last) {
            last = now;
            if (set.mode == MOVING) move();
            for (int i = 0; i < MAX_APPS; i++) send_position(i, set.mode == OFF);
        }
        write_state();
        serve_apps();
        GetSystemTime(&t);
        WaitForSingleObject(wake, 1000 - t.wMilliseconds);
    }
    feed(0);
    RegDeleteKeyA(HKEY_LOCAL_MACHINE, NOW);
}

static DWORD WINAPI control(DWORD code, DWORD type, void *data, void *context) {
    if (code == SERVICE_CONTROL_INTERROGATE) return NO_ERROR;
    if (code >= SET_MODE && code <= SET_MODE + OFF) {
        const char *mode = mode_names[code - SET_MODE];
        RegSetKeyValueA(HKEY_LOCAL_MACHINE, KEY, "Mode", REG_SZ, mode, strlen(mode) + 1);
    } else if (code == SERVICE_CONTROL_STOP) {
        stopping = 1;
    } else {
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    SetEvent(wake);
    return NO_ERROR;
}

static void WINAPI service_main(DWORD argc, char **argv) {
    SERVICE_STATUS status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING, SERVICE_ACCEPT_STOP};
    SERVICE_STATUS_HANDLE service = RegisterServiceCtrlHandlerExA(SERVICE, control, NULL);

    SetServiceStatus(service, &status);
    run();
    status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(service, &status);
}

int read_state(char *out, int size) {
    DWORD n = size;

    return !RegGetValueA(HKEY_LOCAL_MACHINE, NOW, "State", RRF_RT_REG_SZ, NULL, out, &n);
}

int wait_for_command(void) {
    DWORD n;

    for (int i = 0; i < 5; i++) {
        if (!PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), NULL, 0, NULL, &n, NULL) || n) return 1;
        Sleep(100);
    }
    return 0;
}

/* everyone may send a service a number, so the menu needs no rights to the settings themselves */
int change_mode(int mode) {
    SC_HANDLE manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE service = OpenServiceA(manager, SERVICE, SERVICE_USER_DEFINED_CONTROL);
    SERVICE_STATUS status;
    int ok = ControlService(service, SET_MODE + mode, &status);

    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return ok;
}

void open_panel(void) {
    HWND open = FindWindowA(NULL, "RhinoGPS Control Panel");

    if (open) SwitchToThisWindow(open, TRUE);
    else ShellExecuteA(GetForegroundWindow(), "open", in_dir("RhinoGPS.bat"), NULL, dir, SW_HIDE);
}

/* a receiver that isn't really there has to be added by hand once, then it stays */
static int add_receiver(const char *inf) {
    SP_DEVINFO_DATA dev = {sizeof dev};
    char name[MAX_CLASS_NAME_LEN];
    BOOL restart = FALSE;
    HDEVINFO list;
    GUID class;

    if (find_receiver()) return 0;
    if (!SetupDiGetINFClassA(inf, &class, name, sizeof name, NULL)) return 1;
    list = SetupDiCreateDeviceInfoList(&class, NULL);
    if (!SetupDiCreateDeviceInfoA(list, name, &class, NULL, NULL, DICD_GENERATE_ID, &dev) ||
        !SetupDiSetDeviceRegistryPropertyA(list, &dev, SPDRP_HARDWAREID, (BYTE *)RECEIVER "\0", sizeof RECEIVER + 1) ||
        !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, list, &dev)) return 1;
    if (UpdateDriverForPlugAndPlayDevicesA(NULL, RECEIVER, inf, INSTALLFLAG_FORCE, &restart)) return restart ? 2 : 0;
    SetupDiCallClassInstaller(DIF_REMOVE, list, &dev);
    return 1;
}

int main(int argc, char **argv) {
    SERVICE_TABLE_ENTRYA services[] = {{SERVICE, service_main}, {NULL, NULL}};

    GetModuleFileNameA(NULL, dir, sizeof dir);
    *strrchr(dir, '\\') = 0;
    if (argc > 1 && !strncmp(argv[1], "chrome-extension:", 17)) {
        _setmode(0, _O_BINARY);
        _setmode(1, _O_BINARY);
        return browser();
    }
    if (argc > 2 && !strcmp(argv[1], "--add-receiver")) return add_receiver(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "--undo")) {
        use_receiver(0);
        undo_block();
        return 0;
    }
    if (!StartServiceCtrlDispatcherA(services)) puts("This is started by Windows as a service, use install.bat");
    return 0;
}
