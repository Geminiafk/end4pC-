// What Softwar3 draws. Included once by softwar3.cpp, inside its anonymous namespace.
#pragma once

bool hot(const Rect& r, int id, int arg = 0) {
    g.hits.push_back({r, id, arg});
    return g.hoverId == id && g.hoverArg == arg;
}

std::set<std::string> g_installed;            // "src:id" of what is installed
std::map<std::string, std::string> g_updates;  // "src:id" -> the new version
std::string pkgKey(const Pkg& p) { return std::to_string(static_cast<int>(p.src)) + ":" + p.id; }
bool isInstalled(const Pkg& p) { return p.installed || g_installed.count(pkgKey(p)) > 0; }
std::string updateOf(const Pkg& p) { const auto it = g_updates.find(pkgKey(p)); return it == g_updates.end() ? std::string() : it->second; }
bool isBusy(const Pkg& p) { return g.busyKeys.count(pkgKey(p)) > 0; }
void rebuildIndex() {
    g_installed.clear();
    g_updates.clear();
    for (const auto* list : {&g.flatpakInstalled, &g.pacmanInstalled, &g.aurInstalled}) for (const Pkg& p : *list) g_installed.insert(pkgKey(p));
    for (const auto* list : {&g.updFlatpak, &g.updPacman, &g.updAur}) for (const Pkg& p : *list) g_updates[pkgKey(p)] = p.newVersion;
}
bool sourceOn(Source s) { return s == Source::Flatpak ? g.useFlatpak && g.haveFlatpak : s == Source::Pacman ? g.usePacman && g.havePacman : g.useAur && !g.aurHelper.empty(); }
const char* sourceName(Source s) { return s == Source::Flatpak ? "Flatpak" : s == Source::Pacman ? "Pacman" : "AUR"; }
std::pair<const char*, const char*> sourceColors(Source s) {
    return s == Source::Flatpak ? std::pair{"tertiary_container", "on_tertiary_container"} : s == Source::Pacman ? std::pair{"secondary_container", "on_secondary_container"}
                                                                                          : std::pair{"error_container", "on_error_container"};
}

// ---- buttons ---------------------------------------------------------------------------------------------------------------------------
void discButton(cairo_t* cr, const Rect& r, int id, const char* ic, int arg = 0) {
    const bool hov = hot(r, id, arg);
    const Color bg = color("surface_container_high"), fg = color("on_surface");
    src(cr, hov ? mix(fg, bg, 0.12) : bg);
    cairo_arc(cr, r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, 2 * M_PI);
    cairo_fill(cr);
    icon(cr, ic, r.x + (r.w - 22) / 2, r.y + (r.h - 22) / 2, 22, fg);
}
// style 0 filled, 1 tonal, 2 outlined, 3 text
void pillButton(cairo_t* cr, const Rect& r, int id, int arg, const std::string& label, int style, bool enabled = true) {
    const bool hov = enabled && hot(r, id, arg);
    const Color fg = color(style == 0 ? "on_primary" : style == 1 ? "on_secondary_container" : "primary");
    if (style == 0 || style == 1) { src(cr, color(style == 0 ? "primary" : "secondary_container"), enabled ? 1.0 : 0.5); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    if (style == 2) { src(cr, color("outline")); cairo_set_line_width(cr, 1); rrect(cr, r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1, r.h / 2); cairo_stroke(cr); }
    if (hov) { src(cr, fg, 0.10); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    text(cr, label, r.x, r.y + (r.h - 20) / 2, 14, true, fg, enabled ? 1.0 : 0.5, r.w, 1);
}
double pillWidth(const std::string& label) { return textWidth(label, 14, true) + 36; }

void spinner(cairo_t* cr, double cx, double cy, double r, const Color& c) {
    const double t = std::chrono::duration<double>(Clock::now() - g.start).count();
    src(cr, c);
    cairo_set_line_width(cr, 2.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, t * 5, t * 5 + 4.2);
    cairo_stroke(cr);
}

// ---- icons -----------------------------------------------------------------------------------------------------------------------------
cairo_surface_t* loadIcon(const std::string& path) {
    GError* err = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_size(path.c_str(), 128, 128, &err);
    if (err) g_error_free(err);
    if (!pb) return nullptr;
    const int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), nch = gdk_pixbuf_get_n_channels(pb), rs = gdk_pixbuf_get_rowstride(pb);
    const guchar* px = gdk_pixbuf_get_pixels(pb);
    cairo_surface_t* img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    unsigned char* dst = cairo_image_surface_get_data(img);
    const int drs = cairo_image_surface_get_stride(img);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar* q = px + static_cast<size_t>(y) * rs + static_cast<size_t>(x) * nch;
            const unsigned a = nch == 4 ? q[3] : 255;
            *reinterpret_cast<uint32_t*>(dst + static_cast<size_t>(y) * drs + static_cast<size_t>(x) * 4) = (a << 24) | (((q[0] * a + 127) / 255) << 16) | (((q[1] * a + 127) / 255) << 8) | ((q[2] * a + 127) / 255);
        }
    cairo_surface_mark_dirty(img);
    g_object_unref(pb);
    return img;
}
std::string iconPathFor(const Pkg& p) {
    auto exists = [](const std::string& f) { return access(f.c_str(), R_OK) == 0; };
    const std::string home = homeDir();
    if (p.src == Source::Flatpak) {
        for (const std::string& base : {std::string("/var/lib/flatpak"), home + "/.local/share/flatpak"}) {
            const std::string remote = p.origin.empty() ? "flathub" : p.origin;
            for (const char* size : {"128x128", "64x64"}) {
                const std::string f = base + "/appstream/" + remote + "/x86_64/active/icons/" + size + "/" + p.id + ".png";
                if (exists(f)) return f;
            }
            for (const char* size : {"128x128", "64x64", "256x256", "scalable"}) {
                for (const char* ext : {".png", ".svg"}) {
                    const std::string f = base + "/exports/share/icons/hicolor/" + size + "/apps/" + p.id + ext;
                    if (exists(f)) return f;
                }
            }
        }
        return "";
    }
    std::string name = p.id;
    for (const char* suffix : {"-bin", "-git", "-nightly", "-appimage", "-beta"}) {
        const std::string s = suffix;
        if (name.size() > s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0) { name.erase(name.size() - s.size()); break; }
    }
    return icon_theme::lookup(name, 64, home);
}
// The icon of a package (nullptr while it has none); at most a few are read from disk in one frame so scrolling stays smooth.
cairo_surface_t* iconOf(const Pkg& p) {
    const std::string key = pkgKey(p);
    const auto it = g.icons.find(key);
    if (it != g.icons.end()) return it->second;
    if (g.iconBudget <= 0) { g.dirty = true; return nullptr; }
    g.iconBudget--;
    if (g.icons.size() > 400) {  // (a long scroll: the oldest are let go)
        for (auto& kv : g.icons) if (kv.second) cairo_surface_destroy(kv.second);
        g.icons.clear();
    }
    const std::string path = iconPathFor(p);
    cairo_surface_t* s = path.empty() ? nullptr : loadIcon(path);
    g.icons[key] = s;
    return s;
}
void drawTile(cairo_t* cr, const Pkg& p, double x, double y, double size) {
    const double radius = size * 0.28;
    cairo_surface_t* ic = iconOf(p);
    if (ic) {
        src(cr, color("surface_container_highest"), 0.5);
        rrect(cr, x, y, size, size, radius);
        cairo_fill(cr);
        cairo_save(cr);
        const double w = cairo_image_surface_get_width(ic), h = cairo_image_surface_get_height(ic), inner = size * 0.78, sc = std::min(inner / w, inner / h);
        cairo_translate(cr, x + size / 2, y + size / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, ic, -w / 2, -h / 2);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
        return;
    }
    static const char* roles[][2] = {{"primary_container", "on_primary_container"}, {"secondary_container", "on_secondary_container"}, {"tertiary_container", "on_tertiary_container"}};
    size_t h = 0;
    for (unsigned char c : p.id) h = h * 31 + c;
    const auto& role = roles[h % 3];
    src(cr, color(role[0]));
    rrect(cr, x, y, size, size, radius);
    cairo_fill(cr);
    std::string initial = p.name.empty() ? "?" : p.name.substr(0, 1);
    for (char& c : initial) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    text(cr, initial, x, y + (size - textHeight(initial, size * 0.46, true)) / 2, size * 0.46, true, color(role[1]), 1, size, 1);
}

void badge(cairo_t* cr, double x, double y, Source s, double& w) {
    const char* label = sourceName(s);
    w = textWidth(label, 11, true) + 16;
    const auto [bg, fg] = sourceColors(s);
    src(cr, color(bg));
    rrect(cr, x, y, w, 20, 10);
    cairo_fill(cr);
    text(cr, label, x, y + 2, 11, true, color(fg), 1, w, 1);
}

// ---- what is listed --------------------------------------------------------------------------------------------------------------------
struct Category { const char* name; std::vector<const char*> ids; };
const std::vector<Category>& categories() {
    static const std::vector<Category> c = {
        {"Popular", {"org.mozilla.firefox", "com.spotify.Client", "org.videolan.VLC", "org.gimp.GIMP", "org.libreoffice.LibreOffice", "com.discordapp.Discord", "org.telegram.desktop", "com.valvesoftware.Steam",
                     "org.blender.Blender", "org.kde.krita", "md.obsidian.Obsidian", "com.obsproject.Studio", "org.audacityteam.Audacity", "org.inkscape.Inkscape", "io.mpv.Mpv", "org.signal.Signal",
                     "com.github.tchx84.Flatseal", "org.chromium.Chromium", "com.brave.Browser", "com.visualstudio.code"}},
        {"Internet", {"org.mozilla.firefox", "org.chromium.Chromium", "com.brave.Browser", "org.mozilla.Thunderbird", "org.telegram.desktop", "com.discordapp.Discord", "org.signal.Signal", "im.riot.Riot",
                      "org.qbittorrent.qBittorrent", "com.github.eneshecan.WhatsAppForLinux"}},
        {"Media", {"org.videolan.VLC", "io.mpv.Mpv", "com.spotify.Client", "org.audacityteam.Audacity", "com.obsproject.Studio", "org.kde.kdenlive", "fr.handbrake.ghb", "org.shotcut.Shotcut", "org.gnome.Podcasts"}},
        {"Graphics", {"org.gimp.GIMP", "org.kde.krita", "org.inkscape.Inkscape", "org.blender.Blender", "org.darktable.Darktable", "org.kde.digikam", "com.github.PintaProject.Pinta"}},
        {"Games", {"com.valvesoftware.Steam", "net.lutris.Lutris", "com.heroicgameslauncher.hgl", "org.prismlauncher.PrismLauncher", "org.libretro.RetroArch", "net.pcsx2.PCSX2", "org.DolphinEmu.dolphin-emu"}},
        {"Work", {"org.libreoffice.LibreOffice", "md.obsidian.Obsidian", "com.visualstudio.code", "com.bitwarden.desktop", "org.onlyoffice.desktopeditors", "com.github.tchx84.Flatseal", "org.gnome.Calculator"}},
    };
    return c;
}
const Pkg* findInCatalog(const std::string& id) {
    for (const Pkg& p : g.catalog) if (p.id == id) return &p;
    return nullptr;
}
std::vector<const Pkg*> discoverItems() {
    std::vector<const Pkg*> out;
    const auto& cat = categories()[static_cast<size_t>(std::clamp(g.category, 0, static_cast<int>(categories().size()) - 1))];
    for (const char* id : cat.ids) if (const Pkg* p = findInCatalog(id)) out.push_back(p);
    return out;
}
// What the search finds, best first, from the sources that are on.
std::vector<Pkg> searchItems() {
    std::vector<std::pair<int, Pkg>> scored;
    auto add = [&](const Pkg& p, int bonus) {
        const int s = sw::matchScore(p, g.query);
        if (s > 0) scored.push_back({s + bonus, p});
    };
    if (sourceOn(Source::Flatpak) && (g.filter == 0 || g.filter == 1)) {
        std::set<std::string> seen;
        for (const Pkg& p : g.flatpakInstalled) if (seen.insert(p.id).second) add(p, 5);
        for (const Pkg& p : g.catalog) if (seen.insert(p.id).second) add(p, 0);
    }
    if (sourceOn(Source::Pacman) && (g.filter == 0 || g.filter == 2)) for (const Pkg& p : g.searchPacman) { Pkg q = p; q.summary = p.summary; scored.push_back({std::max(1, sw::matchScore(q, g.query)), q}); }
    if (sourceOn(Source::Aur) && (g.filter == 0 || g.filter == 3)) for (const Pkg& p : g.searchAur) scored.push_back({std::max(1, sw::matchScore(p, g.query)) - 5, p});
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Pkg> out;
    for (auto& kv : scored) { if (out.size() >= 90) break; out.push_back(kv.second); }
    return out;
}
std::vector<Pkg> installedItems() {
    std::vector<Pkg> out;
    auto take = [&](const std::vector<Pkg>& list, int f) {
        if (g.filter != 0 && g.filter != f) return;
        for (const Pkg& p : list) if (g.query.empty() || sw::matchScore(p, g.query) > 0) out.push_back(p);
    };
    take(g.flatpakInstalled, 1);
    take(g.pacmanInstalled, 2);
    take(g.aurInstalled, 3);
    std::sort(out.begin(), out.end(), [](const Pkg& a, const Pkg& b) { return sw::lower(a.name) < sw::lower(b.name); });
    return out;
}
std::vector<Pkg> updateItems() {
    std::vector<Pkg> out;
    auto take = [&](const std::vector<Pkg>& list, int f) {
        if (g.filter != 0 && g.filter != f) return;
        for (const Pkg& p : list) out.push_back(p);
    };
    take(g.updFlatpak, 1);
    take(g.updPacman, 2);
    take(g.updAur, 3);
    return out;
}
int updateCount() { return static_cast<int>(g.updFlatpak.size() + g.updPacman.size() + g.updAur.size()); }

// ---- cards -----------------------------------------------------------------------------------------------------------------------------
std::string actionLabel(const Pkg& p, int& style) {
    if (isBusy(p)) { style = 1; return "…"; }
    if (!updateOf(p).empty() && p.src == Source::Flatpak) { style = 1; return i18n::tr("Update"); }
    if (isInstalled(p)) { style = p.src == Source::Flatpak ? 1 : 2; return p.src == Source::Flatpak ? i18n::tr("Open") : i18n::tr("Installed"); }
    style = 0;
    return p.src == Source::Aur ? i18n::tr("Review") : i18n::tr("Install");
}

void drawCard(cairo_t* cr, const Rect& r, const Pkg& p, int index) {
    const bool hov = hot(r, Card, index);
    src(cr, color("surface_container_high"));
    rrect(cr, r.x, r.y, r.w, r.h, 24);
    cairo_fill(cr);
    if (hov) { src(cr, color("on_surface"), 0.06); rrect(cr, r.x, r.y, r.w, r.h, 24); cairo_fill(cr); }
    drawTile(cr, p, r.x + 14, r.y + 14, 72);
    int style = 0;
    const std::string label = actionLabel(p, style);
    const bool showButton = !(p.src == Source::Pacman && !updateOf(p).empty());  // (the system updates go together: Update all)
    const double bw = showButton ? std::max(84.0, pillWidth(label)) : 0;
    const double tx = r.x + 100, nameW = r.w - 100 - bw - 26;
    text(cr, p.name, tx, r.y + 14, 16, true, color("on_surface"), 1, nameW, 0);
    double bwid = 0;
    badge(cr, tx, r.y + 42, p.src, bwid);
    const std::string up = updateOf(p);
    std::string ver = !up.empty() ? p.version + " → " + up : p.version;
    if (!ver.empty()) text(cr, ver, tx + bwid + 8, r.y + 43, 12, false, color("on_surface_variant"), 1, std::max(10.0, r.w - 100 - bwid - 8 - 14), 0);
    text(cr, p.summary, tx, r.y + 70, 13, false, color("on_surface_variant"), 1, r.w - 100 - 14, 0, true, 2);
    if (showButton) pillButton(cr, {r.x + r.w - 14 - bw, r.y + 14, bw, 34}, CardBtn, index, label, style, !isBusy(p));
    if (isBusy(p)) spinner(cr, r.x + r.w - 14 - bw - 16, r.y + 31, 8, color("primary"));
}

// Cards in columns, only those that are in view are drawn. Returns the height of the whole.
double drawGrid(cairo_t* cr, const Rect& area, double top, const std::vector<Pkg>& items) {
    const double gap = 12, minW = 340;
    const int cols = std::max(1, static_cast<int>((area.w + gap) / (minW + gap)));
    const double cw = (area.w - (cols - 1) * gap) / cols, ch = 118;
    const int rows = (static_cast<int>(items.size()) + cols - 1) / cols;
    for (size_t i = 0; i < items.size(); i++) {
        const int row = static_cast<int>(i) / cols, col = static_cast<int>(i) % cols;
        const Rect r{area.x + col * (cw + gap), top + row * (ch + gap), cw, ch};
        if (r.y + r.h < area.y || r.y > area.y + area.h) continue;
        g.shown.push_back(items[i]);
        drawCard(cr, r, items[i], static_cast<int>(g.shown.size()) - 1);
    }
    return rows * (ch + gap);
}

// ---- the hero --------------------------------------------------------------------------------------------------------------------------
const Pkg* featured() {
    if (g.catalog.empty()) return nullptr;
    std::vector<const Pkg*> list;
    for (const char* id : categories()[0].ids) if (const Pkg* p = findInCatalog(id)) list.push_back(p);
    if (list.empty()) return nullptr;
    const long day = static_cast<long>(std::time(nullptr) / 86400);
    return list[static_cast<size_t>(day) % list.size()];
}
double drawHero(cairo_t* cr, const Rect& area, double top) {
    const double h = 244;
    const Rect r{area.x, top, area.w, h};
    src(cr, color("primary_container"));
    rrect(cr, r.x, r.y, r.w, r.h, kRadius);
    cairo_fill(cr);
    // a big soft Material shape that comes out of the right side of the card (the card cuts it), with the icon in its middle
    const double shapeSize = 360, scx = r.x + r.w - 150, scy = r.y + h / 2;
    cairo_save(cr);
    rrect(cr, r.x, r.y, r.w, r.h, kRadius);
    cairo_clip(cr);
    shapePath(cr, "Cookie12Sided", scx - shapeSize / 2, scy - shapeSize / 2, shapeSize);
    src(cr, color("on_primary_container"), 0.11);
    cairo_fill(cr);
    cairo_restore(cr);
    const Pkg* f = featured();
    const Color ink = color("on_primary_container");
    if (f) {
        hot(r, HeroCard);
        drawTile(cr, *f, scx - 80, scy - 80, 160);  // (in the middle of the shape)
        text(cr, i18n::tr("Featured today"), r.x + 36, r.y + 28, 14, true, ink, 0.75);
        text(cr, f->name, r.x + 36, r.y + 54, 36, true, ink, 1, r.w - 400);
        text(cr, f->summary, r.x + 36, r.y + 106, 16, false, ink, 0.85, r.w - 400, 0, true, 2);
        int style = 0;
        const std::string label = actionLabel(*f, style);
        const Rect b{r.x + 36, r.y + h - 28 - 44, std::max(120.0, pillWidth(label)), 44};
        const bool hov = hot(b, HeroBtn);
        src(cr, color("primary"));
        rrect(cr, b.x, b.y, b.w, b.h, 20);
        cairo_fill(cr);
        if (hov) { src(cr, color("on_primary"), 0.12); rrect(cr, b.x, b.y, b.w, b.h, 20); cairo_fill(cr); }
        text(cr, label, b.x, b.y + 12, 15, true, color("on_primary"), 1, b.w, 1);
    } else {
        text(cr, g.loadingFlatpak ? i18n::tr("Loading apps…") : i18n::tr("Find apps for your desktop"), r.x + 32, r.y + 50, 30, true, ink, 1, r.w - 64);
        text(cr, i18n::tr("Search above: apps from Flathub, packages from the Arch repositories and, if you switch it on in Settings, the AUR."), r.x + 32, r.y + 98, 15, false, ink, 0.85, r.w - 160, 0, true, 3);
    }
    return h + 18;
}

// ---- the chips -------------------------------------------------------------------------------------------------------------------------
double chip(cairo_t* cr, double x, double y, const std::string& label, bool on, int id, int arg, const std::string& badgeText = "") {
    const double w = textWidth(label, 14, true) + 32 + (badgeText.empty() ? 0 : textWidth(badgeText, 12, true) + 14);
    const Rect r{x, y, w, 36};
    const bool hov = hot(r, id, arg);
    if (on) { src(cr, color("secondary_container")); rrect(cr, r.x, r.y, r.w, r.h, 18); cairo_fill(cr); }
    else { src(cr, color("outline_variant")); cairo_set_line_width(cr, 1); rrect(cr, r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1, 18); cairo_stroke(cr); }
    if (hov) { src(cr, color("on_surface"), 0.08); rrect(cr, r.x, r.y, r.w, r.h, 18); cairo_fill(cr); }
    const Color fg = color(on ? "on_secondary_container" : "on_surface_variant");
    text(cr, label, r.x + 16, r.y + 8, 14, true, fg);
    if (!badgeText.empty()) {
        const double bx = r.x + 16 + textWidth(label, 14, true) + 8, bw = textWidth(badgeText, 12, true) + 10;
        src(cr, color("primary"));
        rrect(cr, bx, r.y + 8, bw, 20, 10);
        cairo_fill(cr);
        text(cr, badgeText, bx, r.y + 10, 12, true, color("on_primary"), 1, bw, 1);
    }
    return w + 8;
}

// ---- the tabs --------------------------------------------------------------------------------------------------------------------------
void drawTabs(cairo_t* cr, int W) {
    double x = kPad;
    const char* names[] = {"Discover", "Installed", "Updates", "Settings"};
    for (int i = 0; i < 3; i++) {  // (the settings are the gear of the header)
        const int n = i == 2 ? updateCount() : 0;
        x += chip(cr, x, kTabsY, i18n::tr(names[i]), static_cast<int>(g.tab) == i, TabBtn, i, n > 0 ? std::to_string(n) : "");
    }
    // the source filter, at the right: for the lists and the search
    if (g.tab != Tab::Settings && (g.tab != Tab::Discover || !g.query.empty())) {
        std::vector<std::pair<std::string, int>> f = {{i18n::tr("All"), 0}};
        if (sourceOn(Source::Flatpak)) f.push_back({"Flatpak", 1});
        if (sourceOn(Source::Pacman)) f.push_back({"Pacman", 2});
        if (sourceOn(Source::Aur)) f.push_back({"AUR", 3});
        if (f.size() > 2) {
            double total = 0;
            for (auto& kv : f) total += textWidth(kv.first, 14, true) + 32 + 8;
            double fx = W - kPad - total + 8;
            for (auto& kv : f) fx += chip(cr, fx, kTabsY, kv.first, g.filter == kv.second, FilterBtn, kv.second);
        }
    }
}

// ---- the search box --------------------------------------------------------------------------------------------------------------------
void drawSearch(cairo_t* cr, const Rect& r) {
    const bool hov = hot(r, SearchBox);
    src(cr, color("surface_container_highest"));
    rrect(cr, r.x, r.y, r.w, r.h, r.h / 2);
    cairo_fill(cr);
    if (hov) { src(cr, color("on_surface"), 0.05); rrect(cr, r.x, r.y, r.w, r.h, r.h / 2); cairo_fill(cr); }
    src(cr, color("primary"));
    cairo_set_line_width(cr, 1.5);
    rrect(cr, r.x + 0.75, r.y + 0.75, r.w - 1.5, r.h - 1.5, r.h / 2);
    cairo_stroke(cr);
    icon(cr, "magnifer", r.x + 14, r.y + (r.h - 22) / 2, 22, color("on_surface_variant"));
    const double tx = r.x + 46, tw = r.w - 46 - (g.query.empty() ? 16 : 48);
    if (g.query.empty()) text(cr, i18n::tr("Search apps and packages"), tx, r.y + (r.h - 20) / 2, 15, false, color("on_surface_variant"), 0.8, tw);
    else {
        text(cr, g.query, tx, r.y + (r.h - 20) / 2, 15, false, color("on_surface"), 1, tw);
        const Rect c{r.x + r.w - 40, r.y + 6, 32, 32};
        const bool ch = hot(c, SearchClear);
        if (ch) { src(cr, color("on_surface"), 0.1); cairo_arc(cr, c.x + 16, c.y + 16, 16, 0, 2 * M_PI); cairo_fill(cr); }
        icon(cr, "close-circle", c.x + 6, c.y + 6, 20, color("on_surface_variant"));
    }
    const bool caretOn = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g.start).count() / 530 % 2 == 0;
    if (caretOn && !g.detailOpen && !g.helpOpen && !g.pkgbuildOpen) {
        const double cx = tx + textWidth(g.query.substr(0, std::min(g.cursor, g.query.size())), 15, false);
        src(cr, color("on_surface"));
        cairo_rectangle(cr, std::min(cx, tx + tw), r.y + 11, 1.5, r.h - 22);
        cairo_fill(cr);
    }
}

// ---- the settings tab ------------------------------------------------------------------------------------------------------------------
void toggleRow(cairo_t* cr, const Rect& r, int arg, const std::string& title, const std::string& desc, bool on, bool enabled) {
    src(cr, color("surface_container_high"));
    rrect(cr, r.x, r.y, r.w, r.h, 24);
    cairo_fill(cr);
    text(cr, title, r.x + 24, r.y + 18, 17, true, color("on_surface"), enabled ? 1.0 : 0.55);
    text(cr, desc, r.x + 24, r.y + 46, 13, false, color("on_surface_variant"), enabled ? 1.0 : 0.55, r.w - 120, 0, true, 2);
    // the switch (52 x 32)
    const Rect s{r.x + r.w - 24 - 52, r.y + (r.h - 32) / 2, 52, 32};
    const bool hov = enabled && hot(r, ToggleBtn, arg);
    src(cr, color(on ? "primary" : "surface_container_highest"), enabled ? 1.0 : 0.5);
    rrect(cr, s.x, s.y, s.w, s.h, 16);
    cairo_fill(cr);
    if (!on) { src(cr, color("outline"), enabled ? 1.0 : 0.5); cairo_set_line_width(cr, 2); rrect(cr, s.x + 1, s.y + 1, s.w - 2, s.h - 2, 15); cairo_stroke(cr); }
    src(cr, color(on ? "on_primary" : "outline"), enabled ? 1.0 : 0.5);
    cairo_arc(cr, on ? s.x + s.w - 16 : s.x + 16, s.y + 16, on ? 12 : (hov ? 10 : 8), 0, 2 * M_PI);
    cairo_fill(cr);
}
double drawSettings(cairo_t* cr, const Rect& area, double top) {
    double y = top;
    const double h = 88;
    toggleRow(cr, {area.x, y, area.w, h}, 0, "Flatpak", g.haveFlatpak ? i18n::tr("Apps from Flathub: they are installed in their own sandbox and updated from here.") : i18n::tr("Flatpak is not installed on this system."), g.useFlatpak && g.haveFlatpak, g.haveFlatpak);
    y += h + 12;
    toggleRow(cr, {area.x, y, area.w, h}, 1, "Pacman", g.havePacman ? i18n::tr("Packages of the Arch repositories. Installing and removing asks for your password.") : i18n::tr("Pacman was not found: this is not an Arch system."), g.usePacman && g.havePacman, g.havePacman);
    y += h + 12;
    toggleRow(cr, {area.x, y, area.w, h}, 2, "AUR", !g.aurHelper.empty() ? i18n::tr("Packages that anyone can publish. You read the PKGBUILD before installing, and the install runs in a terminal with your helper.") : i18n::tr("Needs yay or paru. Install one of them to use the AUR."), g.useAur && !g.aurHelper.empty(), !g.aurHelper.empty());
    y += h + 20;
    text(cr, std::string(i18n::tr("Terminal for the AUR and for Update all")) + ": " + g.terminal + (g.aurHelper.empty() ? "" : "   ·   " + std::string(i18n::tr("AUR helper")) + ": " + g.aurHelper), area.x + 8, y, 13, false, color("on_surface_variant"), 1, area.w - 16);
    y += 30;
    return y - top;
}

// ---- dialogs ---------------------------------------------------------------------------------------------------------------------------
Rect dialogBox(cairo_t* cr, int W, int H, double w, double h) {
    cairo_set_source_rgba(cr, 0, 0, 0, 0.36);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);
    hot({0, 0, double(W), double(H)}, Scrim);
    w = std::min(w, W - 40.0);
    h = std::min(h, H - 40.0);
    const Rect r{(W - w) / 2, (H - h) / 2, w, h};
    src(cr, color("surface_container_high"));
    rrect(cr, r.x, r.y, r.w, r.h, 28);
    cairo_fill(cr);
    hot(r, Scrim, 1);
    return r;
}

void drawDetail(cairo_t* cr, int W, int H) {
    const Pkg& p = g.detail;
    const Rect r = dialogBox(cr, W, H, 620, 520);
    drawTile(cr, p, r.x + 28, r.y + 28, 92);
    text(cr, p.name, r.x + 140, r.y + 30, 26, true, color("on_surface"), 1, r.w - 140 - 70);
    double bw = 0;
    badge(cr, r.x + 140, r.y + 68, p.src, bw);
    std::string ver = p.version;
    const std::string up = updateOf(p);
    if (!up.empty()) ver += " → " + up;
    if (!ver.empty()) text(cr, ver, r.x + 140 + bw + 10, r.y + 70, 13, false, color("on_surface_variant"), 1, r.w - 140 - bw - 40);
    discButton(cr, {r.x + r.w - 28 - 40, r.y + 24, 40, 40}, DialogClose, "close-circle");
    const double sh = text(cr, p.summary, r.x + 140, r.y + 98, 15, false, color("on_surface_variant"), 1, r.w - 140 - 28, 0, true, 3);
    (void)sh;
    // the facts
    double y = r.y + 164;
    if (g.detailLoading) { spinner(cr, r.x + 40, y + 12, 9, color("primary")); text(cr, i18n::tr("Loading details…"), r.x + 60, y + 3, 14, false, color("on_surface_variant")); }
    int shownRows = 0;
    std::vector<std::pair<std::string, std::string>> facts = g.detailInfo;
    if (p.src == Source::Aur) {
        if (!p.maintainer.empty()) facts.push_back({"Maintainer", p.maintainer});
        facts.push_back({"Votes", std::to_string(p.votes)});
        if (p.outOfDate) facts.push_back({"Status", i18n::tr("Flagged out of date")});
        if (p.maintainer.empty()) facts.push_back({"Status", i18n::tr("Orphaned: nobody maintains it")});
    }
    for (const auto& kv : facts) {
        if (shownRows >= 7 || y > r.y + r.h - 110) break;
        text(cr, kv.first, r.x + 28, y, 13, true, color("on_surface_variant"), 1, 150);
        text(cr, kv.second, r.x + 190, y, 13, false, color("on_surface"), 1, r.w - 190 - 28);
        y += 26;
        shownRows++;
    }
    // the buttons
    const double by = r.y + r.h - 28 - 44;
    double rx = r.x + r.w - 28;
    const bool installed = isInstalled(p), busy = isBusy(p);
    auto place = [&](const std::string& label, int id, int style, bool enabled = true) { const double w = std::max(100.0, pillWidth(label)); pillButton(cr, {rx - w, by, w, 44}, id, 0, label, style, enabled); rx -= w + 10; };
    if (p.src == Source::Aur) {
        if (!installed) place(i18n::tr("Review the PKGBUILD"), DialogMain, 0, !busy);
        else { place(i18n::tr("Update in a terminal"), DialogMain, 1, !up.empty()); place(i18n::tr("Remove"), DialogSecond, 2, !busy); }
    } else if (p.src == Source::Flatpak) {
        if (!installed) place(busy ? std::string("…") : i18n::tr("Install"), DialogMain, 0, !busy);
        else {
            if (!up.empty()) place(i18n::tr("Update"), DialogMain, 0, !busy);
            place(i18n::tr("Open"), DialogThird, up.empty() ? 0 : 1, !busy);
            place(i18n::tr("Remove"), DialogSecond, 2, !busy);
        }
    } else {
        if (!installed) place(busy ? std::string("…") : i18n::tr("Install"), DialogMain, 0, !busy);
        else place(i18n::tr("Remove"), DialogSecond, 2, !busy);
    }
}

std::vector<std::string> g_pkgLines;
void drawPkgbuild(cairo_t* cr, int W, int H) {
    const Rect r = dialogBox(cr, W, H, 820, 640);
    text(cr, i18n::tr("Review before installing"), r.x + 28, r.y + 24, 22, true, color("on_surface"));
    text(cr, std::string(g.detail.name) + " · " + i18n::tr("Anyone can publish a package to the AUR: read what it will do on your computer."), r.x + 28, r.y + 56, 13, false, color("on_surface_variant"), 1, r.w - 56);
    const Rect box{r.x + 28, r.y + 90, r.w - 56, r.h - 90 - 28 - 52 - 16};
    src(cr, color("surface_container_lowest"));
    rrect(cr, box.x, box.y, box.w, box.h, 16);
    cairo_fill(cr);
    hot(box, Content, 7);
    if (g.pkgbuildLoading) { spinner(cr, box.x + 30, box.y + 30, 9, color("primary")); }
    else {
        cairo_save(cr);
        rrect(cr, box.x, box.y, box.w, box.h, 16);
        cairo_clip(cr);
        PangoLayout* l = pango_cairo_create_layout(cr);
        PangoFontDescription* d = pango_font_description_from_string("JetBrainsMono Nerd Font Mono,JetBrains Mono,DejaVu Sans Mono,Monospace");
        pango_font_description_set_absolute_size(d, 12.5 * PANGO_SCALE);
        pango_layout_set_font_description(l, d);
        pango_font_description_free(d);
        src(cr, color("on_surface"));
        const double lh = 18;
        const int first = std::max(0, static_cast<int>(g.pkgbuildScroll / lh));
        for (int i = first; i < static_cast<int>(g_pkgLines.size()) && box.y + 12 + (i * lh - g.pkgbuildScroll) < box.y + box.h; i++) {
            pango_layout_set_text(l, g_pkgLines[static_cast<size_t>(i)].c_str(), -1);
            cairo_move_to(cr, box.x + 14, box.y + 12 + i * lh - g.pkgbuildScroll);
            pango_cairo_show_layout(cr, l);
        }
        g_object_unref(l);
        cairo_restore(cr);
    }
    const double by = r.y + r.h - 28 - 44;
    double rx = r.x + r.w - 28;
    const std::string label = i18n::tr("I read it: install in a terminal");
    double w = pillWidth(label);
    pillButton(cr, {rx - w, by, w, 44}, DialogMain, 0, label, 0, !g.pkgbuildLoading && !g.pkgbuild.empty());
    rx -= w + 10;
    w = std::max(100.0, pillWidth(i18n::tr("Cancel")));
    pillButton(cr, {rx - w, by, w, 44}, DialogClose, 0, i18n::tr("Cancel"), 3);
}

void drawHelp(cairo_t* cr, int W, int H) {
    const Rect r = dialogBox(cr, W, H, 640, 560);
    text(cr, i18n::tr("How Softwar3 works"), r.x + 28, r.y + 26, 24, true, color("on_surface"));
    discButton(cr, {r.x + r.w - 28 - 40, r.y + 22, 40, 40}, DialogClose, "close-circle");
    const char* tips[][2] = {
        {"Search", "Type anywhere: the search finds apps and packages in every source that is on."},
        {"Discover", "A featured app every day and groups of popular apps from Flathub."},
        {"Installed", "What you have, with the source of each one. Open one to see its details or remove it."},
        {"Updates", "What has a new version. Flatpak apps update here; Update all opens a terminal for the system."},
        {"Flatpak", "Apps in their own sandbox. Open starts the app; Remove takes it away."},
        {"Pacman", "Packages of the Arch repositories. Installing and removing asks for your password."},
        {"AUR", "Packages that anyone can publish. Switch it on in Settings; you read the PKGBUILD first."},
        {"Settings", "Choose the sources: Flatpak, Pacman and AUR."},
    };
    double y = r.y + 78;
    for (const auto& t : tips) {
        text(cr, i18n::tr(t[0]), r.x + 28, y, 14, true, color("primary"), 1, 110);
        const double h = text(cr, i18n::tr(t[1]), r.x + 150, y, 14, false, color("on_surface"), 1, r.w - 150 - 28, 0, true, 3);
        y += std::max(30.0, h + 12);
    }
}

// ---- the window ------------------------------------------------------------------------------------------------------------------------
void drawStatus(cairo_t* cr, int W, int H) {
    std::string line;
    bool busy = false;
    if (g.jobRunning || !g.jobs.empty()) { line = g.jobName + (g.jobText.empty() ? "" : " — " + g.jobText); busy = true; }
    else if (!g.toast.empty() && std::chrono::duration<double>(Clock::now() - g.toastAt).count() < 5) line = g.toast;
    else g.toast.clear();
    if (line.empty()) return;
    const double w = std::min(W - 48.0, std::max(280.0, textWidth(line, 14, false) + 80)), h = 48, x = (W - w) / 2, y = H - kPad - h;
    src(cr, color("inverse_surface"), 0.96);
    rrect(cr, x, y, w, h, 24);
    cairo_fill(cr);
    if (busy) spinner(cr, x + 26, y + h / 2, 8, color("inverse_primary"));
    text(cr, line, x + (busy ? 48 : 24), y + 14, 14, false, color("inverse_on_surface"), 1, w - (busy ? 72 : 48));
}

void drawContent(cairo_t* cr, int W, int H) {
    const Rect area{kPad, kContentY, W - 2 * kPad, H - kContentY - kPad};
    hot(area, Content);
    cairo_save(cr);
    cairo_rectangle(cr, area.x - 4, area.y, area.w + 8, area.h);
    cairo_clip(cr);
    g.shown.clear();
    g.iconBudget = 8;
    const double base = area.y - g.band.off();
    double y = base, total = 0;
    auto empty = [&](const std::string& msg) { text(cr, msg, area.x, base + 50, 16, false, color("on_surface_variant"), 1, area.w, 1); total = 120; };
    if (g.tab == Tab::Settings) total = drawSettings(cr, area, y);
    else if (g.tab == Tab::Discover && g.query.empty()) {
        y += drawHero(cr, area, y);
        double cx = area.x;
        for (size_t i = 0; i < categories().size(); i++) cx += chip(cr, cx, y, i18n::tr(categories()[i].name), static_cast<int>(i) == g.category, CatBtn, static_cast<int>(i));
        y += 36 + 16;
        const auto items = discoverItems();
        std::vector<Pkg> copy;
        for (const Pkg* p : items) copy.push_back(*p);
        if (copy.empty()) {
            text(cr, g.loadingFlatpak ? i18n::tr("Loading apps…") : g.useFlatpak && g.haveFlatpak ? i18n::tr("No apps to show yet. Use the search.") : i18n::tr("Flatpak is off: use the search to find packages."), area.x, y + 20, 15, false, color("on_surface_variant"), 1, area.w, 1);
            total = y - base + 80;
        } else total = y - base + drawGrid(cr, area, y, copy);
    } else {
        std::vector<Pkg> items = g.tab == Tab::Discover ? searchItems() : g.tab == Tab::Installed ? installedItems() : updateItems();
        if (g.tab == Tab::Updates) {
            const int n = updateCount();
            const std::string head = n == 0 ? (g.loadingFlatpak || g.loadingPacman ? i18n::tr("Looking for updates…") : i18n::tr("Everything is up to date")) : std::to_string(n) + " " + i18n::tr("updates");
            text(cr, head, area.x + 6, y + 8, 18, true, color("on_surface"), 1, area.w - 360);
            const std::string label = i18n::tr("Update all");
            const double bw = pillWidth(label);
            pillButton(cr, {area.x + area.w - bw, y, bw, 40}, UpdateAll, 0, label, 0, n > 0);
            const double rw = pillWidth(i18n::tr("Check again"));
            pillButton(cr, {area.x + area.w - bw - 10 - rw, y, rw, 40}, Refresh, 0, i18n::tr("Check again"), 1);
            y += 56;
        }
        if (items.empty()) {
            const bool searching = g.tab == Tab::Discover && (g.searchingPacman || g.searchingAur || g.queryPending);
            if (searching) { spinner(cr, area.x + area.w / 2, y + 60, 12, color("primary")); total = y - base + 120; }
            else if (g.tab != Tab::Updates) empty(g.tab == Tab::Discover ? i18n::tr("Nothing found") : i18n::tr("Nothing installed from these sources"));
            else total = y - base;
        } else total = y - base + drawGrid(cr, area, y, items);
    }
    cairo_restore(cr);
    g.contentMax = std::max(0.0, total - area.h + 8);
    g.band.max = g.contentMax;
    if (g.band.pos > g.contentMax) g.band.pos = g.contentMax;
    // the scroll mark
    if (g.contentMax > 0 && g.band.thumbAlpha() > 0) {
        const double th = std::max(40.0, area.h * area.h / (area.h + g.contentMax)), ty = area.y + (area.h - th) * (g.band.off() / g.contentMax);
        src(cr, color("on_surface_variant"), 0.35 * g.band.thumbAlpha());
        rrect(cr, area.x + area.w + 4, ty, 4, th, 2);
        cairo_fill(cr);
    }
}

void drawWindow(cairo_t* cr, int W, int H) {
    g.hits.clear();
    cairo_rectangle(cr, 0, 0, W, H);
    src(cr, color("background"));
    cairo_fill(cr);
    // the header: the mark and the name at the left, the search in the middle, help and close at the right
    const double y = kPad, h = kHead;
    shapePath(cr, "Cookie12Sided", kPad, y, h);
    src(cr, color("primary_container"));
    cairo_fill(cr);
    icon(cr, "bag-smile", kPad + 10, y + 10, 24, color("on_primary_container"));
    text(cr, "Softwar3", kPad + h + 10, y + (h - textHeight("Softwar3", 20, true)) / 2, 20, true, color("on_surface"));
    discButton(cr, {W - kPad - h, y, h, h}, BtnClose, "close-circle");
    discButton(cr, {W - kPad - 2 * h - 6, y, h, h}, BtnHelp, "question-circle");
    {  // the settings: a gear that is lit while its page is open
        const Rect b{W - kPad - 3 * h - 12, y, h, h};
        const bool hov = hot(b, BtnSettings), on = g.tab == Tab::Settings;
        const Color bg = color(on ? "secondary_container" : "surface_container_high"), fg = color(on ? "on_secondary_container" : "on_surface");
        src(cr, hov ? mix(fg, bg, 0.12) : bg);
        cairo_arc(cr, b.x + b.w / 2, b.y + b.h / 2, b.w / 2, 0, 2 * M_PI);
        cairo_fill(cr);
        icon(cr, "settings", b.x + (b.w - 22) / 2, b.y + (b.h - 22) / 2, 22, fg);
    }
    const double sw = std::min(520.0, W - 2 * 240.0);
    drawSearch(cr, {(W - sw) / 2, y, sw, h});
    drawTabs(cr, W);
    drawContent(cr, W, H);
    drawStatus(cr, W, H);
    if (g.detailOpen) drawDetail(cr, W, H);
    if (g.pkgbuildOpen) drawPkgbuild(cr, W, H);
    if (g.helpOpen) drawHelp(cr, W, H);
}
