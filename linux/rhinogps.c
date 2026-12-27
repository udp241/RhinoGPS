#include <errno.h>
#include <gtk/gtk.h>
#include <locale.h>
#include <math.h>
#include <string.h>
#include "rhinogps.h"

#define GEOCLUE    "org.freedesktop.GeoClue2"
#define MANAGER    "/org/freedesktop/GeoClue2/Manager"
#define PROPERTIES "org.freedesktop.DBus.Properties"

static const struct { const char *city, *lat, *lon; } presets[] = {
    {"Atlanta, GA",       "33.748997",  "-84.387985"},
    {"Berlin, DE",        "52.520008",  "13.404954"},
    {"Chicago, IL",       "41.878113",  "-87.629799"},
    {"Dallas, TX",        "32.776665",  "-96.796989"},
    {"Denver, CO",        "39.739235",  "-104.990250"},
    {"London, UK",        "51.507351",  "-0.127758"},
    {"Los Angeles, CA",   "34.052235",  "-118.243683"},
    {"Miami, FL",         "25.761700",  "-80.191800"},
    {"New York, NY",      "40.712776",  "-74.005974"},
    {"Paris, FR",         "48.856613",  "2.352222"},
    {"San Francisco, CA", "37.774929",  "-122.419418"},
    {"Seattle, WA",       "47.606209",  "-122.332069"},
    {"Sydney, AU",        "-33.868820", "151.209290"},
    {"Tokyo, JP",         "35.689487",  "139.691711"},
};

static const char css[] =
    "window { background-color: #1e1e23; }"
    "label { color: white; font: 11px 'Segoe UI', 'Noto Sans', Cantarell, 'DejaVu Sans', sans-serif; }"
    ".title { color: #64b4ff; font-size: 24px; font-weight: bold; }"
    ".heading { font-size: 13px; font-weight: bold; }"
    ".current { color: #96c896; font: 12px Consolas, 'DejaVu Sans Mono', monospace; }"
    "button { background: #32323c; border: 1px solid #505064; border-radius: 0; box-shadow: none; min-width: 0; min-height: 0; padding: 0; }"
    "button:hover { background: #41414d; }"
    "button:focus { outline: none; box-shadow: none; }"
    ".apply, .on { background: #3c78c8; border-color: white; }"
    ".apply:hover, .on:hover { background: #4d88d6; }"
    ".random { background: #783cb4; border-color: white; }"
    ".random:hover { background: #894dc5; }"
    ".verify { background: #3c9650; border-color: white; }"
    ".verify:hover { background: #4da761; }"
    "entry { background: #2d2d37; color: white; caret-color: white; border: 1px solid #646464; border-radius: 0; box-shadow: none; min-height: 0; padding: 0 3px;"
    "  font: 11px 'Segoe UI', 'Noto Sans', Cantarell, 'DejaVu Sans', sans-serif; }"
    "entry:focus { border-color: #3c78c8; }"
    ".log { border: 1px solid #646464; }"
    ".log textview, .log text { background: #141419; color: #96dc96; font: 12px Consolas, 'DejaVu Sans Mono', monospace; }"
    ".log scrollbar { background: #1e1e23; border: none; }"
    ".log slider { background: #505064; border: 2px solid transparent; min-width: 8px; min-height: 30px; }";

static GtkWidget *current_label, *lat_box, *lon_box, *speed_box, *log_box;
static GtkWidget *mode_buttons[3], *gpsd_button, *block_button;

static void write_log(const char *fmt, ...) {
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(log_box));
    GDateTime *now = g_date_time_new_now_local();
    char *time = g_date_time_format(now, "[%H:%M:%S] "), *msg;
    GtkTextIter end;
    va_list ap;

    va_start(ap, fmt);
    msg = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    gtk_text_buffer_get_end_iter(buffer, &end);
    gtk_text_buffer_insert(buffer, &end, time, -1);
    gtk_text_buffer_insert(buffer, &end, msg, -1);
    gtk_text_buffer_insert(buffer, &end, "\n", 1);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(log_box), gtk_text_buffer_get_insert(buffer));
    g_date_time_unref(now);
    g_free(time);
    g_free(msg);
}

/* same as "0.######" on Windows */
static void format_coord(char *out, double value) {
    char *p;

    sprintf(out, "%.6f", value);
    for (p = out + strlen(out) - 1; *p == '0'; p--) *p = 0;
    if (*p == '.') *p = 0;
    if (!strcmp(out, "-0")) strcpy(out, "0");
}

static gboolean convert_coord(const char *text, double max, char *out) {
    char *s = g_strstrip(g_strdup(text)), *end;
    double value;

    if (!strchr(s, '.')) g_strdelimit(s, ",", '.');
    value = g_ascii_strtod(s, &end);
    if (end == s || *end || strspn(s, "0123456789+-.eE") != strlen(s) || !(fabs(value) <= max)) {
        g_free(s);
        return FALSE;
    }
    format_coord(out, value);
    g_free(s);
    return TRUE;
}

static void show_current(const char *city) {
    char *text = g_strdup_printf(city ? "Current: %s, %s (%s)" : "Current: %s, %s", set.lat, set.lon, city);
    gtk_label_set_text(GTK_LABEL(current_label), text);
    g_free(text);
}

static void show_switches(void) {
    for (int i = 0; i < 3; i++) {
        GtkStyleContext *style = gtk_widget_get_style_context(mode_buttons[i]);
        if (i == set.mode) gtk_style_context_add_class(style, "on");
        else gtk_style_context_remove_class(style, "on");
    }
    gtk_button_set_label(GTK_BUTTON(gpsd_button), set.gpsd ? "gpsd Feed: On" : "gpsd Feed: Off");
    gtk_button_set_label(GTK_BUTTON(block_button), set.block == BLOCK_ON ? "Block Lookups: On" : "Block Lookups: Off");
}

static gboolean save(const char *what) {
    if (save_settings(&set)) return TRUE;
    write_log("Could not save %s: %s", what, g_strerror(errno));
    load_settings(&set);
    return FALSE;
}

static gboolean set_coords(const char *lat, const char *lon) {
    strcpy(set.lat, lat);
    strcpy(set.lon, lon);
    if (!save("coordinates")) return FALSE;
    write_log("Set coordinates: %s, %s", lat, lon);
    if (set.mode == OFF) write_log("The mode is off, pick Fixed or Moving GPS to use them");
    return TRUE;
}

static void preset_click(GtkButton *button, gpointer i) {
    int n = GPOINTER_TO_INT(i);
    if (set_coords(presets[n].lat, presets[n].lon)) show_current(NULL);
}

static void apply_click(void) {
    char lat[16], lon[16];

    if (!convert_coord(gtk_entry_get_text(GTK_ENTRY(lat_box)), 90, lat)) {
        write_log("Latitude must be a number between -90 and 90");
        return;
    }
    if (!convert_coord(gtk_entry_get_text(GTK_ENTRY(lon_box)), 180, lon)) {
        write_log("Longitude must be a number between -180 and 180");
        return;
    }
    if (set_coords(lat, lon)) {
        gtk_entry_set_text(GTK_ENTRY(lat_box), lat);
        gtk_entry_set_text(GTK_ENTRY(lon_box), lon);
        show_current(NULL);
    }
}

static void random_click(void) {
    int n = g_random_int_range(0, G_N_ELEMENTS(presets));
    char lat[16], lon[16];

    format_coord(lat, atof(presets[n].lat) + g_random_int_range(-100, 100) / 10000.0);
    format_coord(lon, atof(presets[n].lon) + g_random_int_range(-100, 100) / 10000.0);
    if (set_coords(lat, lon)) {
        gtk_entry_set_text(GTK_ENTRY(lat_box), lat);
        gtk_entry_set_text(GTK_ENTRY(lon_box), lon);
        show_current(presets[n].city);
        write_log("Randomized to %s", presets[n].city);
    }
}

static gboolean log_and_free(gpointer msg) {
    write_log("%s", (char *)msg);
    g_free(msg);
    return FALSE;
}

static GVariant *ask(const char *path, const char *iface, const char *method, GVariant *args, GError **err) {
    static GDBusConnection *bus;

    if (!bus && !(bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, err))) return NULL;
    return g_dbus_connection_call_sync(bus, GEOCLUE, path, iface, method, args, NULL, 0, 5000, NULL, err);
}

static gboolean tell(const char *path, const char *iface, const char *method, GVariant *args, GError **err) {
    GVariant *reply = ask(path, iface, method, args, err);

    if (reply) g_variant_unref(reply);
    return reply != NULL;
}

static gboolean set_property(const char *client, const char *name, GVariant *value, GError **err) {
    return tell(client, PROPERTIES, "Set", g_variant_new("(ssv)", GEOCLUE ".Client", name, value), err);
}

static GVariant *get_property(const char *path, const char *iface, const char *name, GError **err) {
    GVariant *reply = ask(path, PROPERTIES, "Get", g_variant_new("(ss)", iface, name), err), *value = NULL;

    if (reply) {
        g_variant_get(reply, "(v)", &value);
        g_variant_unref(reply);
    }
    return value;
}

static double get_number(const char *path, const char *name) {
    GVariant *value = get_property(path, GEOCLUE ".Location", name, NULL);
    double number = value ? g_variant_get_double(value) : 0;

    if (value) g_variant_unref(value);
    return number;
}

/* asks GeoClue the way any other program would */
static gpointer verify(gpointer unused) {
    char *client = NULL, *place = NULL, lat[32], lon[32], *msg;
    GError *err = NULL;
    GVariant *r = ask(MANAGER, GEOCLUE ".Manager", "CreateClient", NULL, &err);

    if (r) {
        g_variant_get(r, "(o)", &client);
        g_variant_unref(r);
    }
    if (client && set_property(client, "DesktopId", g_variant_new_string("rhinogps"), &err) &&
        set_property(client, "RequestedAccuracyLevel", g_variant_new_uint32(8), &err) &&
        tell(client, GEOCLUE ".Client", "Start", NULL, &err)) {
        g_usleep(2000000);
        for (int i = 0; i < 25 && !place && (r = get_property(client, GEOCLUE ".Client", "Location", &err)); i++) {
            if (strcmp(g_variant_get_string(r, NULL), "/")) place = g_variant_dup_string(r, NULL);
            else g_usleep(200000);
            g_variant_unref(r);
        }
    }
    if (place) {
        format_coord(lat, get_number(place, "Latitude"));
        format_coord(lon, get_number(place, "Longitude"));
        msg = g_strdup_printf("Reported: Lat=%s Lon=%s Acc=%gm", lat, lon, get_number(place, "Accuracy"));
    } else {
        msg = g_strdup_printf("Verify failed: %s", err ? err->message : "GeoClue has no location");
    }
    if (client) tell(MANAGER, GEOCLUE ".Manager", "DeleteClient", g_variant_new("(o)", client), NULL);
    g_idle_add(log_and_free, msg);
    g_clear_error(&err);
    g_free(client);
    g_free(place);
    return NULL;
}

static void verify_click(void) {
    g_thread_unref(g_thread_new("verify", verify, NULL));
}

static void mode_click(GtkButton *button, gpointer mode) {
    double speed = g_ascii_strtod(gtk_entry_get_text(GTK_ENTRY(speed_box)), NULL);
    gboolean was_off = set.mode == OFF;
    char text[16];

    set.mode = GPOINTER_TO_INT(mode);
    set.speed = CLAMP(speed, 0, 2000);
    sprintf(text, "%g", set.speed);
    gtk_entry_set_text(GTK_ENTRY(speed_box), text);
    if (save("mode")) {
        if (set.mode == FIXED) write_log("Mode: fixed location");
        else if (set.mode == MOVING) write_log("Mode: moving GPS receiver, %g km/h", set.speed);
        else write_log("Mode: off, programs get the normal location again");
        if (was_off && set.mode != OFF) write_log("Reload pages and reopen programs that were open while it was off");
        show_current(NULL);
    }
    show_switches();
}

static void speed_enter(void) {
    if (set.mode == MOVING) mode_click(NULL, GINT_TO_POINTER(MOVING));
}

static void gpsd_click(void) {
    set.gpsd = !set.gpsd;
    if (save("gpsd feed")) write_log(set.gpsd ? "Turning the gpsd feed on" : "gpsd feed is off");
    show_switches();
}

static void block_click(void) {
    set.block = set.block == BLOCK_ON ? BLOCK_OFF : BLOCK_ON;
    if (save("block")) write_log(set.block == BLOCK_ON ? "Turning the block on" : "Turning the block off");
    show_switches();
}

static void undo_click(void) {
    set.block = BLOCK_UNDO;
    if (save("block")) write_log("Undoing the block");
    show_switches();
}

/* the browser menu can change the mode too */
static void check_settings(void) {
    Settings now;

    if (!load_settings(&now)) return;
    if (now.mode == set.mode && now.gpsd == set.gpsd && now.block == set.block && !strcmp(now.lat, set.lat) && !strcmp(now.lon, set.lon)) return;
    set = now;
    show_switches();
    show_current(NULL);
    write_log("Settings changed outside the panel");
}

/* the driver's own messages, and the position while it moves */
static gboolean poll_driver(gpointer unused) {
    static long seen = -1;
    char line[256];
    double lat, lon;
    FILE *f = fopen(DRIVER_LOG, "r");

    if (f) {
        fseek(f, seen < 0 ? 0 : seen, seen < 0 ? SEEK_END : SEEK_SET);
        while (fgets(line, sizeof line, f)) write_log("%s", g_strchomp(line));
        seen = ftell(f);
        fclose(f);
    } else {
        seen = 0;
    }
    check_settings();
    if (set.mode == MOVING && (f = fopen(STATE, "r"))) {
        if (fscanf(f, "{\"mode\":\"Moving\",\"lat\":%lf,\"lon\":%lf", &lat, &lon) == 2) {
            sprintf(line, "Current: %.6f, %.6f (moving, %g km/h)", lat, lon, set.speed);
            gtk_label_set_text(GTK_LABEL(current_label), line);
        }
        fclose(f);
    }
    return TRUE;
}

static GtkWidget *add_label(GtkWidget *form, const char *text, const char *class, int x, int y) {
    GtkWidget *w = gtk_label_new(text);

    if (class) gtk_style_context_add_class(gtk_widget_get_style_context(w), class);
    gtk_fixed_put(GTK_FIXED(form), w, x, y);
    return w;
}

static GtkWidget *add_box(GtkWidget *form, const char *text, int x, int y, int width, GCallback enter) {
    GtkWidget *w = gtk_entry_new();

    gtk_entry_set_text(GTK_ENTRY(w), text);
    gtk_entry_set_width_chars(GTK_ENTRY(w), 1);
    gtk_widget_set_size_request(w, width, 22);
    g_signal_connect(w, "activate", enter, NULL);
    gtk_fixed_put(GTK_FIXED(form), w, x, y);
    return w;
}

static GtkWidget *add_button(GtkWidget *form, const char *text, const char *class, int x, int y, int width, GCallback click, int data) {
    GtkWidget *w = gtk_button_new_with_label(text);

    if (class) gtk_style_context_add_class(gtk_widget_get_style_context(w), class);
    gtk_widget_set_size_request(w, width, 30);
    g_signal_connect(w, "clicked", click, GINT_TO_POINTER(data));
    gtk_fixed_put(GTK_FIXED(form), w, x, y);
    return w;
}

static void activate(GtkApplication *app) {
    static GtkWidget *window;
    GtkCssProvider *provider;
    GtkWidget *form, *scroll;
    char text[16];
    int i;

    if (window) {
        gtk_window_present(GTK_WINDOW(window));
        return;
    }
    setlocale(LC_NUMERIC, "C");
    provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_USER);
    load_settings(&set);

    window = gtk_application_window_new(app);
    form = gtk_fixed_new();
    gtk_window_set_title(GTK_WINDOW(window), "RhinoGPS Control Panel");
    gtk_window_set_icon_name(GTK_WINDOW(window), "rhinogps");
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_CENTER);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    gtk_widget_set_size_request(form, 584, 656);
    gtk_container_add(GTK_CONTAINER(window), form);

    add_label(form, "RhinoGPS", "title", 20, 15);
    current_label = add_label(form, "", "current", 20, 55);
    show_current(NULL);

    add_label(form, "Quick Presets:", "heading", 20, 85);
    for (i = 0; i < G_N_ELEMENTS(presets); i++)
        add_button(form, presets[i].city, NULL, 20 + i % 5 * 110, 110 + i / 5 * 35, 105, G_CALLBACK(preset_click), i);

    add_label(form, "Manual Entry:", "heading", 20, 220);
    add_label(form, "Latitude:", NULL, 20, 251);
    lat_box = add_box(form, set.lat, 95, 248, 150, G_CALLBACK(apply_click));
    add_label(form, "Longitude:", NULL, 260, 251);
    lon_box = add_box(form, set.lon, 335, 248, 150, G_CALLBACK(apply_click));
    add_button(form, "Apply Custom", "apply", 20, 285, 120, G_CALLBACK(apply_click), 0);
    add_button(form, "Randomize", "random", 150, 285, 120, G_CALLBACK(random_click), 0);
    add_button(form, "Verify Driver", "verify", 280, 285, 120, G_CALLBACK(verify_click), 0);

    add_label(form, "Mode:", "heading", 20, 330);
    mode_buttons[FIXED] = add_button(form, "Fixed", NULL, 20, 355, 120, G_CALLBACK(mode_click), FIXED);
    mode_buttons[MOVING] = add_button(form, "Moving GPS", NULL, 150, 355, 120, G_CALLBACK(mode_click), MOVING);
    mode_buttons[OFF] = add_button(form, "Off", NULL, 280, 355, 120, G_CALLBACK(mode_click), OFF);
    add_label(form, "Speed (km/h):", NULL, 415, 362);
    sprintf(text, "%g", set.speed);
    speed_box = add_box(form, text, 495, 359, 80, G_CALLBACK(speed_enter));
    gpsd_button = add_button(form, "", NULL, 20, 395, 120, G_CALLBACK(gpsd_click), 0);
    block_button = add_button(form, "", NULL, 150, 395, 120, G_CALLBACK(block_click), 0);
    add_button(form, "Undo Block", NULL, 280, 395, 120, G_CALLBACK(undo_click), 0);
    show_switches();

    add_label(form, "Log:", "heading", 20, 440);
    log_box = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(log_box), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(log_box), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(log_box), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(log_box), 4);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_ALWAYS);
    gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroll), FALSE);
    gtk_style_context_add_class(gtk_widget_get_style_context(scroll), "log");
    gtk_widget_set_size_request(scroll, 555, 170);
    gtk_container_add(GTK_CONTAINER(scroll), log_box);
    gtk_fixed_put(GTK_FIXED(form), scroll, 20, 465);

    write_log("RhinoGPS Control Panel loaded");
    write_log("Driver settings file: " CONF);
    if (!g_file_test(STATE, G_FILE_TEST_EXISTS)) write_log("The driver isn't running, start it with: sudo systemctl start rhinogps");

    g_timeout_add_seconds(1, poll_driver, NULL);
    gtk_widget_show_all(window);
}

int main(int argc, char **argv) {
    GtkApplication *app = gtk_application_new("com.udp241.rhinogps", 0);

    g_set_prgname("rhinogps");
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    return g_application_run(G_APPLICATION(app), argc, argv);
}
