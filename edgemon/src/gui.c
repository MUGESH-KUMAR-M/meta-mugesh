// SPDX-License-Identifier: MIT
/*
 * edgemon-gui - desktop view of system health for the Weston image.
 *
 * Samples /proc once per second with the same parsers as the edgemon daemon
 * (procstat.c) and shows stat tiles, live CPU and memory charts with the
 * warning threshold, an OK/WARNING badge, the edgemon.service state and a
 * table of recent samples. GTK 3 + cairo, dark theme, no other dependencies.
 */
#define _GNU_SOURCE

#include "procstat.h"

#include <gtk/gtk.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

#ifndef EDGEMON_VERSION
#define EDGEMON_VERSION "1.0.0"
#endif

#define HISTORY 120     /* samples kept per chart: 2 minutes at 1 Hz */
#define TABLE_ROWS 20   /* rows in the recent-samples table */
#define FONT "Cantarell"

/* Dark steps of the validated reference palette (chart surface #191919). */
#define SURFACE   0x191919
#define TEXT_1    0xefefef
#define TEXT_2    0x9c9c9c
#define GRID      0x2e2e2e
#define SERIES    0x338ced

struct series {
    double v[HISTORY];
    int len;            /* valid samples, newest at v[len - 1] */
    int hover;          /* index under the pointer, -1 if none */
};

struct app {
    const char *procdir;
    double cpu_warn, mem_warn;

    struct cpu_times prev_cpu;
    struct series cpu, mem;
    int warn;

    GtkWidget *cpu_value, *mem_value, *mem_detail, *load_value, *uptime_value;
    GtkWidget *badge, *service_label;
    GtkWidget *cpu_chart, *mem_chart;
    GtkWidget *cpu_now, *mem_now;
    GtkListStore *table;
};

static void set_source_hex(cairo_t *cr, unsigned rgb, double alpha)
{
    cairo_set_source_rgba(cr, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0,
                          (rgb & 0xff) / 255.0, alpha);
}

static void push(struct series *s, double v)
{
    if (s->len == HISTORY) {
        memmove(s->v, s->v + 1, sizeof s->v[0] * (HISTORY - 1));
        s->len--;
    }
    s->v[s->len++] = v;
}

/* ---- chart -------------------------------------------------------------- */

struct chart {
    struct series *s;
    const char *name;   /* "CPU" or "Memory" */
    double threshold;
};

/* Plot rectangle inside the widget: room on the left for the axis labels. */
static void plot_rect(GtkWidget *w, double *x, double *y, double *pw, double *ph)
{
    double width = gtk_widget_get_allocated_width(w);
    double height = gtk_widget_get_allocated_height(w);
    *x = 42;
    *y = 12;
    *pw = width - *x - 8;
    *ph = height - *y - 26;
}

static double px_x(double x0, double pw, int i)
{
    return x0 + pw * i / (double)(HISTORY - 1);
}

static double px_y(double y0, double ph, double v)
{
    return y0 + ph * (1.0 - v / 100.0);
}

static void draw_text(cairo_t *cr, double x, double y, const char *txt, unsigned rgb, int align_right)
{
    cairo_text_extents_t e;
    cairo_text_extents(cr, txt, &e);
    set_source_hex(cr, rgb, 1);
    cairo_move_to(cr, align_right ? x - e.x_advance : x, y);
    cairo_show_text(cr, txt);
}

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}

static gboolean on_chart_draw(GtkWidget *w, cairo_t *cr, gpointer data)
{
    struct chart *c = data;
    struct series *s = c->s;
    double x0, y0, pw, ph;
    plot_rect(w, &x0, &y0, &pw, &ph);

    set_source_hex(cr, SURFACE, 1);
    cairo_paint(cr);
    cairo_select_font_face(cr, FONT, CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);

    /* recessive grid and y labels: 0, 50, 100 % */
    cairo_set_line_width(cr, 1);
    for (int g = 0; g <= 100; g += 50) {
        double y = floor(px_y(y0, ph, g)) + 0.5;
        set_source_hex(cr, GRID, 1);
        cairo_move_to(cr, x0, y);
        cairo_line_to(cr, x0 + pw, y);
        cairo_stroke(cr);
        char lbl[8];
        snprintf(lbl, sizeof lbl, "%d%%", g);
        draw_text(cr, x0 - 8, y + 4, lbl, TEXT_2, 1);
    }
    draw_text(cr, x0, y0 + ph + 19, "2 min ago", TEXT_2, 0);
    draw_text(cr, x0 + pw, y0 + ph + 19, "now", TEXT_2, 1);

    /* warning threshold: dashed, labelled */
    double ty = floor(px_y(y0, ph, c->threshold)) + 0.5;
    double dash[] = {4, 4};
    cairo_set_dash(cr, dash, 2, 0);
    set_source_hex(cr, TEXT_2, 0.8);
    cairo_move_to(cr, x0, ty);
    cairo_line_to(cr, x0 + pw, ty);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    char tl[32];
    snprintf(tl, sizeof tl, "warn %.0f%%", c->threshold);
    draw_text(cr, x0 + pw, ty - 5, tl, TEXT_2, 1);

    if (s->len == 0)
        return FALSE;

    int off = HISTORY - s->len;

    /* soft area under the line, fading to the surface */
    cairo_pattern_t *fade = cairo_pattern_create_linear(0, y0, 0, y0 + ph);
    cairo_pattern_add_color_stop_rgba(fade, 0, 0x33 / 255.0, 0x8c / 255.0, 0xed / 255.0, 0.28);
    cairo_pattern_add_color_stop_rgba(fade, 1, 0x33 / 255.0, 0x8c / 255.0, 0xed / 255.0, 0.0);
    cairo_move_to(cr, px_x(x0, pw, off), y0 + ph);
    for (int i = 0; i < s->len; i++)
        cairo_line_to(cr, px_x(x0, pw, off + i), px_y(y0, ph, s->v[i]));
    cairo_line_to(cr, px_x(x0, pw, off + s->len - 1), y0 + ph);
    cairo_close_path(cr);
    cairo_set_source(cr, fade);
    cairo_fill(cr);
    cairo_pattern_destroy(fade);

    /* the series: 2 px line, newest sample at the right edge */
    cairo_set_line_width(cr, 2);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    set_source_hex(cr, SERIES, 1);
    for (int i = 0; i < s->len; i++) {
        double x = px_x(x0, pw, off + i), y = px_y(y0, ph, s->v[i]);
        if (i == 0)
            cairo_move_to(cr, x, y);
        else
            cairo_line_to(cr, x, y);
    }
    cairo_stroke(cr);

    /* hover crosshair + tooltip, otherwise a marker on the latest value */
    int idx = (s->hover >= 0 && s->hover < s->len) ? s->hover : s->len - 1;
    double mx = px_x(x0, pw, off + idx), my = px_y(y0, ph, s->v[idx]);
    if (s->hover >= 0) {
        cairo_set_line_width(cr, 1);
        set_source_hex(cr, TEXT_2, 0.6);
        cairo_move_to(cr, floor(mx) + 0.5, y0);
        cairo_line_to(cr, floor(mx) + 0.5, y0 + ph);
        cairo_stroke(cr);
    }
    set_source_hex(cr, SURFACE, 1); /* 2 px surface ring */
    cairo_arc(cr, mx, my, 6, 0, 2 * G_PI);
    cairo_fill(cr);
    set_source_hex(cr, SERIES, 1);
    cairo_arc(cr, mx, my, 4, 0, 2 * G_PI);
    cairo_fill(cr);

    if (s->hover >= 0) {
        char tip[64];
        int ago = s->len - 1 - idx;
        if (ago == 0)
            snprintf(tip, sizeof tip, "%s %.1f%% · now", c->name, s->v[idx]);
        else
            snprintf(tip, sizeof tip, "%s %.1f%% · %d s ago", c->name, s->v[idx], ago);
        cairo_set_font_size(cr, 12);
        cairo_text_extents_t e;
        cairo_text_extents(cr, tip, &e);
        double bw = e.x_advance + 18, bh = 26;
        double bx = mx + 10 + bw > x0 + pw ? mx - 10 - bw : mx + 10;
        double by = my - bh - 8 < y0 ? my + 8 : my - bh - 8;
        set_source_hex(cr, TEXT_1, 0.95);
        rounded_rect(cr, bx, by, bw, bh, 6);
        cairo_fill(cr);
        draw_text(cr, bx + 9, by + 17, tip, SURFACE, 0);
    }
    return FALSE;
}

static gboolean on_chart_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data)
{
    struct chart *c = data;
    double x0, y0, pw, ph;
    plot_rect(w, &x0, &y0, &pw, &ph);
    int i = (int)lround((ev->x - x0) / pw * (HISTORY - 1)) - (HISTORY - c->s->len);
    int hover = (c->s->len > 0 && i >= 0 && i < c->s->len) ? i : -1;
    if (hover != c->s->hover) {
        c->s->hover = hover;
        gtk_widget_queue_draw(w);
    }
    return FALSE;
}

static gboolean on_chart_leave(GtkWidget *w, GdkEventCrossing *ev, gpointer data)
{
    (void)ev;
    struct chart *c = data;
    c->s->hover = -1;
    gtk_widget_queue_draw(w);
    return FALSE;
}

static void add_class(GtkWidget *w, const char *cls)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(w), cls);
}

static GtkWidget *chart_new(struct series *s, const char *name, const char *title, double threshold,
                            GtkWidget **area_out, GtkWidget **now_out)
{
    struct chart *c = g_new0(struct chart, 1);
    c->s = s;
    c->name = name;
    c->threshold = threshold;
    s->hover = -1;

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    add_class(card, "card");

    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *lbl = gtk_label_new(title);
    add_class(lbl, "chart-title");
    gtk_widget_set_halign(lbl, GTK_ALIGN_START);
    *now_out = gtk_label_new("");
    add_class(*now_out, "chart-now");
    gtk_box_pack_start(GTK_BOX(head), lbl, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(head), *now_out, FALSE, FALSE, 0);

    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 600, 150);
    gtk_widget_add_events(area, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(on_chart_draw), c);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(on_chart_motion), c);
    g_signal_connect(area, "leave-notify-event", G_CALLBACK(on_chart_leave), c);

    gtk_box_pack_start(GTK_BOX(card), head, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), area, TRUE, TRUE, 0);
    *area_out = area;
    return card;
}

/* ---- tiles, badge, service state ------------------------------------------ */

static GtkWidget *tile_new(const char *caption, GtkWidget **value, GtkWidget **detail)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    add_class(box, "tile");
    GtkWidget *cap = gtk_label_new(caption);
    add_class(cap, "tile-caption");
    *value = gtk_label_new("–");
    add_class(*value, "tile-value");
    gtk_widget_set_halign(cap, GTK_ALIGN_START);
    gtk_widget_set_halign(*value, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), cap, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), *value, FALSE, FALSE, 0);
    GtkWidget *d = gtk_label_new(" ");
    add_class(d, "tile-detail");
    gtk_widget_set_halign(d, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), d, FALSE, FALSE, 0);
    if (detail)
        *detail = d;
    return box;
}

static void set_badge(struct app *a, int warn)
{
    GtkStyleContext *sc = gtk_widget_get_style_context(a->badge);
    /* status is never colour alone: icon + word */
    gtk_label_set_text(GTK_LABEL(a->badge), warn ? "▲  WARNING" : "●  HEALTHY");
    gtk_style_context_remove_class(sc, warn ? "badge-ok" : "badge-warn");
    gtk_style_context_add_class(sc, warn ? "badge-warn" : "badge-ok");
}

static gboolean update_service_state(gpointer data)
{
    struct app *a = data;
    gchar *out = NULL;
    gint status = 0;
    const char *state = "unknown";
    if (g_spawn_command_line_sync("systemctl is-active edgemon.service", &out, NULL, &status, NULL) && out)
        state = g_strstrip(out);
    gchar *txt = g_strdup_printf("edgemon.service  ·  %s  ·  sampling /proc every second",
                                 *state ? state : "unknown");
    gtk_label_set_text(GTK_LABEL(a->service_label), txt);
    g_free(txt);
    g_free(out);
    return G_SOURCE_CONTINUE;
}

static void format_uptime(double s, char *buf, size_t n)
{
    long t = (long)s;
    long d = t / 86400, h = (t % 86400) / 3600, m = (t % 3600) / 60, sec = t % 60;
    if (d > 0)
        snprintf(buf, n, "%ldd %ldh", d, h);
    else if (h > 0)
        snprintf(buf, n, "%ldh %ldm", h, m);
    else
        snprintf(buf, n, "%ldm %lds", m, sec);
}

/* ---- sampling --------------------------------------------------------------- */

static gboolean tick(gpointer data)
{
    struct app *a = data;
    struct cpu_times cpu;
    struct mem_info mem;
    double load[3], up;

    if (ps_read_cpu(a->procdir, &cpu) != 0 || ps_read_meminfo(a->procdir, &mem) != 0 ||
        ps_read_loadavg(a->procdir, load) != 0 || ps_read_uptime(a->procdir, &up) != 0) {
        gtk_label_set_text(GTK_LABEL(a->cpu_value), "n/a");
        return G_SOURCE_CONTINUE;
    }

    double cpu_pct = ps_cpu_percent(&a->prev_cpu, &cpu);
    double mem_pct = ps_mem_used_percent(&mem);
    a->prev_cpu = cpu;
    push(&a->cpu, cpu_pct);
    push(&a->mem, mem_pct);

    char buf[64];
    snprintf(buf, sizeof buf, "%.1f%%", cpu_pct);
    gtk_label_set_text(GTK_LABEL(a->cpu_value), buf);
    gtk_label_set_text(GTK_LABEL(a->cpu_now), buf);
    snprintf(buf, sizeof buf, "%.1f%%", mem_pct);
    gtk_label_set_text(GTK_LABEL(a->mem_value), buf);
    gtk_label_set_text(GTK_LABEL(a->mem_now), buf);
    snprintf(buf, sizeof buf, "%llu of %llu MiB",
             (unsigned long long)((mem.total_kb - mem.available_kb) / 1024),
             (unsigned long long)(mem.total_kb / 1024));
    gtk_label_set_text(GTK_LABEL(a->mem_detail), buf);
    snprintf(buf, sizeof buf, "%.2f", load[0]);
    gtk_label_set_text(GTK_LABEL(a->load_value), buf);
    format_uptime(up, buf, sizeof buf);
    gtk_label_set_text(GTK_LABEL(a->uptime_value), buf);

    int warn = cpu_pct >= a->cpu_warn || mem_pct >= a->mem_warn;
    if (warn != a->warn) {
        a->warn = warn;
        set_badge(a, warn);
    }

    /* table view: newest first, TABLE_ROWS rows */
    GDateTime *now = g_date_time_new_now_local();
    gchar *ts = g_date_time_format(now, "%H:%M:%S");
    char c_s[16], m_s[16], l_s[32];
    snprintf(c_s, sizeof c_s, "%.1f", cpu_pct);
    snprintf(m_s, sizeof m_s, "%.1f", mem_pct);
    snprintf(l_s, sizeof l_s, "%.2f  %.2f  %.2f", load[0], load[1], load[2]);
    GtkTreeIter it;
    gtk_list_store_insert_with_values(a->table, &it, 0, 0, ts, 1, c_s, 2, m_s, 3, l_s, -1);
    g_free(ts);
    g_date_time_unref(now);
    if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(a->table), &it, NULL, TABLE_ROWS))
        gtk_list_store_remove(a->table, &it);

    gtk_widget_queue_draw(a->cpu_chart);
    gtk_widget_queue_draw(a->mem_chart);
    return G_SOURCE_CONTINUE;
}

/* ---- window ----------------------------------------------------------------- */

static const char *CSS =
    "* { font-family: " FONT ", sans-serif; }"
    "window.edgemon { background-color: #0f0f0f; }"
    "headerbar { background-image: none; background-color: #141414; border-bottom: 1px solid #262626;"
    "            box-shadow: none; padding: 6px 12px; }"
    "headerbar .title { font-weight: 700; color: #efefef; }"
    "headerbar .subtitle { color: #9c9c9c; }"
    ".card, .tile { background-color: #191919; border: 1px solid #262626; border-radius: 14px; }"
    ".card { padding: 14px 16px 10px 16px; }"
    ".tile { padding: 12px 16px; }"
    ".tile-caption { color: #9c9c9c; font-size: 11px; font-weight: 700; letter-spacing: 1px; }"
    ".tile-value { color: #efefef; font-size: 26px; font-weight: 700; }"
    ".tile-detail { color: #9c9c9c; font-size: 11px; }"
    ".chart-title { color: #efefef; font-weight: 700; }"
    ".chart-now { color: #efefef; font-weight: 700; font-size: 15px; }"
    ".service { color: #9c9c9c; font-size: 11px; }"
    ".badge-ok, .badge-warn { color: #efefef; font-weight: 700; font-size: 11px; letter-spacing: 1px;"
    "                         border-radius: 999px; padding: 5px 14px; }"
    ".badge-ok { background-color: rgba(10, 172, 35, 0.16); border: 1px solid #0aac23; }"
    ".badge-warn { background-color: rgba(251, 179, 21, 0.18); border: 1px solid #fbb315; }"
    "expander title { color: #9c9c9c; }"
    "treeview { background-color: #191919; color: #efefef; }"
    "treeview header button { background-color: #141414; color: #9c9c9c; border-color: #262626; }";

static GtkWidget *table_view_new(struct app *a)
{
    a->table = gtk_list_store_new(4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    GtkWidget *view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(a->table));
    const char *cols[] = {"Time", "CPU %", "Memory %", "Load 1 / 5 / 15"};
    for (int i = 0; i < 4; i++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        if (i > 0)
            g_object_set(r, "xalign", 1.0, NULL);
        GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(cols[i], r, "text", i, NULL);
        gtk_tree_view_column_set_expand(col, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(view), col);
    }
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_size_request(scroll, -1, 150);
    gtk_container_add(GTK_CONTAINER(scroll), view);
    GtkWidget *exp = gtk_expander_new("Recent samples (table)");
    gtk_container_add(GTK_CONTAINER(exp), scroll);
    return exp;
}

static void build_window(struct app *a)
{
    GtkSettings *settings = gtk_settings_get_default();
    g_object_set(settings, "gtk-application-prefer-dark-theme", TRUE, "gtk-font-name", FONT " 11", NULL);

    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    add_class(win, "edgemon");
    gtk_window_set_default_size(GTK_WINDOW(win), 760, 720);
    gtk_window_set_icon_name(GTK_WINDOW(win), "utilities-system-monitor");
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    /* header bar: name, system line, status badge */
    struct utsname u;
    char sys[256] = "";
    if (uname(&u) == 0)
        snprintf(sys, sizeof sys, "%s  ·  Linux %s  ·  %s", u.nodename, u.release, u.machine);
    GtkWidget *hb = gtk_header_bar_new();
    gtk_header_bar_set_title(GTK_HEADER_BAR(hb), "edgemon  " EDGEMON_VERSION);
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(hb), sys);
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(hb), TRUE);
    a->badge = gtk_label_new("");
    gtk_widget_set_valign(a->badge, GTK_ALIGN_CENTER);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), a->badge);
    gtk_window_set_titlebar(GTK_WINDOW(win), hb);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_container_set_border_width(GTK_CONTAINER(root), 18);
    gtk_container_add(GTK_CONTAINER(win), root);

    /* stat tiles */
    GtkWidget *tiles = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(tiles), 12);
    gtk_grid_set_column_homogeneous(GTK_GRID(tiles), TRUE);
    gtk_grid_attach(GTK_GRID(tiles), tile_new("CPU", &a->cpu_value, NULL), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(tiles), tile_new("MEMORY", &a->mem_value, &a->mem_detail), 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(tiles), tile_new("LOAD (1 MIN)", &a->load_value, NULL), 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(tiles), tile_new("UPTIME", &a->uptime_value, NULL), 3, 0, 1, 1);
    gtk_box_pack_start(GTK_BOX(root), tiles, FALSE, FALSE, 0);

    /* charts, one card each */
    gtk_box_pack_start(GTK_BOX(root),
                       chart_new(&a->cpu, "CPU", "CPU usage (%), last 2 minutes", a->cpu_warn,
                                 &a->cpu_chart, &a->cpu_now),
                       TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(root),
                       chart_new(&a->mem, "Memory", "Memory used (%), last 2 minutes", a->mem_warn,
                                 &a->mem_chart, &a->mem_now),
                       TRUE, TRUE, 0);

    gtk_box_pack_start(GTK_BOX(root), table_view_new(a), FALSE, FALSE, 0);

    a->service_label = gtk_label_new("edgemon.service  ·  …");
    add_class(a->service_label, "service");
    gtk_widget_set_halign(a->service_label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(root), a->service_label, FALSE, FALSE, 0);

    gtk_widget_show_all(win);
}

static double parse_pct_arg(const char *s, double dflt)
{
    char *end;
    double v = strtod(s, &end);
    return (*end == '\0' && v > 0.0 && v <= 100.0) ? v : dflt;
}

int main(int argc, char **argv)
{
    struct app a;
    memset(&a, 0, sizeof a);
    a.procdir = "/proc";
    a.cpu_warn = 90.0;
    a.mem_warn = 90.0;

    /* options first, so -V and usage errors work without a display */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc)
            a.cpu_warn = parse_pct_arg(argv[++i], a.cpu_warn);
        else if (!strcmp(argv[i], "-m") && i + 1 < argc)
            a.mem_warn = parse_pct_arg(argv[++i], a.mem_warn);
        else if (!strcmp(argv[i], "-P") && i + 1 < argc)
            a.procdir = argv[++i];
        else if (!strcmp(argv[i], "-V")) {
            printf("edgemon-gui %s\n", EDGEMON_VERSION);
            return 0;
        } else {
            fprintf(stderr, "usage: %s [-c PCT] [-m PCT] [-P DIR] [-V]\n", argv[0]);
            return 1;
        }
    }

    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "edgemon-gui: cannot open a display (is WAYLAND_DISPLAY set?)\n");
        return 1;
    }
    build_window(&a);
    if (ps_read_cpu(a.procdir, &a.prev_cpu) != 0)
        fprintf(stderr, "edgemon-gui: cannot read %s/stat\n", a.procdir);
    a.warn = 0;
    set_badge(&a, 0);
    tick(&a);
    update_service_state(&a);
    g_timeout_add_seconds(1, tick, &a);
    g_timeout_add_seconds(5, update_service_state, &a);
    gtk_main();
    return 0;
}
