// What Softwar3 does and its Wayland window: asking the package tools (in threads), the jobs, the keys, the mouse, the loop.
// Included once by softwar3.cpp, inside its anonymous namespace (after ui.h).
#pragma once

void say(const std::string& msg) { g.toast = msg; g.toastAt = Clock::now(); g.dirty = true; }
void wake() { const char c = 1; if (g_wakeFd >= 0 && write(g_wakeFd, &c, 1) < 0) {} }
// What a thread has to tell is done by the loop (everything that is drawn belongs to it).
void post(std::function<void()> fn) {
    { std::lock_guard<std::mutex> lock(g.postMutex); g.posted.push_back(std::move(fn)); }
    wake();
}

bool haveTool(const std::string& name) {
    const char* path = std::getenv("PATH");
    std::istringstream in(path ? path : "/usr/bin");
    for (std::string dir; std::getline(in, dir, ':');) if (!dir.empty() && access((dir + "/" + name).c_str(), X_OK) == 0) return true;
    return false;
}

// Starts a program that goes on by itself (a terminal): twice forked, so it is nobody's child and leaves no zombie.
void spawn(const std::vector<std::string>& argv) {
    if (argv.empty()) return;
    const pid_t pid = fork();
    if (pid < 0) return;
    if (pid == 0) {
        if (fork() != 0) _exit(0);
        setsid();
        const int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); }
        std::vector<char*> args;
        for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
}

// Runs a program and hands each line it prints (standard output and error) to `onLine`; true when it ended with 0.
bool runStream(const std::vector<std::string>& argv, const std::function<void(const std::string&)>& onLine) {
    int out[2];
    if (pipe(out) != 0) return false;
    const pid_t pid = fork();
    if (pid < 0) { close(out[0]); close(out[1]); return false; }
    if (pid == 0) {
        dup2(out[1], 1);
        dup2(out[1], 2);
        const int null = open("/dev/null", O_RDONLY);
        if (null >= 0) dup2(null, 0);
        close(out[0]);
        close(out[1]);
        std::vector<char*> args;
        for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(out[1]);
    std::string line;
    char buf[2048];
    while (true) {
        const ssize_t n = read(out[0], buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || buf[i] == '\r') { if (!sw::trim(line).empty()) onLine(sw::trim(line)); line.clear(); }
            else if (line.size() < 400) line += buf[i];
        }
    }
    if (!sw::trim(line).empty()) onLine(sw::trim(line));
    close(out[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// ---- the settings kept between runs ----------------------------------------------------------------------------------------------------
std::string settingsPath() { return dataDir() + "/softwar3.txt"; }
void loadSettings() {
    std::ifstream f(settingsPath());
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("flatpak=", 0) == 0) g.useFlatpak = line != "flatpak=0";
        else if (line.rfind("pacman=", 0) == 0) g.usePacman = line != "pacman=0";
        else if (line.rfind("aur=", 0) == 0) g.useAur = line == "aur=1";
    }
}
void saveSettings() {
    std::error_code ec;
    fs::create_directories(dataDir(), ec);
    std::ofstream f(settingsPath(), std::ios::trunc);
    f << "flatpak=" << (g.useFlatpak ? 1 : 0) << "\npacman=" << (g.usePacman ? 1 : 0) << "\naur=" << (g.useAur ? 1 : 0) << "\n";
}

// ---- asking the tools ------------------------------------------------------------------------------------------------------------------
const char* kFlatpakColumns = "--columns=application,name,description,version,origin";

void loadFlatpak() {
    if (!g.haveFlatpak || !g.useFlatpak || g.loadingFlatpak) return;
    g.loadingFlatpak = true;
    std::thread([] {
        bool ok = false;
        std::map<std::string, std::string> inst;
        for (const std::string& l : sw::lines(runCapture({"flatpak", "remotes", "--columns=name,options"}, 15000, ok))) {
            const auto f = sw::splitTabs(l);
            if (f.size() >= 2 && sw::validRemote(sw::trim(f[0]))) inst[sw::trim(f[0])] = f[1].find("user") != std::string::npos ? "user" : "system";
        }
        std::vector<Pkg> catalog = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", "--cached", kFlatpakColumns}, 60000, ok), false);
        if (catalog.empty()) catalog = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", kFlatpakColumns}, 90000, ok), false);
        std::vector<Pkg> installed = sw::parseFlatpakTable(runCapture({"flatpak", "list", "--app", "--columns=application,name,description,version,origin,installation"}, 30000, ok), true);
        std::vector<Pkg> updates = sw::parseFlatpakTable(runCapture({"flatpak", "remote-ls", "--app", "--updates", kFlatpakColumns}, 90000, ok), true);
        std::map<std::string, std::string> have;
        for (const Pkg& p : installed) have[p.id] = p.version;
        for (Pkg& p : updates) { p.newVersion = p.version; p.version = have.count(p.id) ? have[p.id] : ""; p.update = true; }
        for (Pkg& p : catalog) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        for (Pkg& p : installed) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        for (Pkg& p : updates) if (p.inst.empty() && inst.count(p.origin)) p.inst = inst[p.origin];
        post([catalog = std::move(catalog), installed = std::move(installed), updates = std::move(updates), inst]() mutable {
            g.catalog = std::move(catalog);
            g.flatpakInstalled = std::move(installed);
            g.updFlatpak = std::move(updates);
            g.remoteInst = inst;
            g.loadingFlatpak = false;
            g.loadedFlatpak = true;
            rebuildIndex();
            g.dirty = true;
        });
    }).detach();
}

void loadPacman() {
    if (!g.havePacman || !g.usePacman || g.loadingPacman) return;
    g.loadingPacman = true;
    std::thread([] {
        bool ok = false;
        const std::vector<Pkg> all = sw::parsePacmanInfo(runCapture({"pacman", "-Qi"}, 30000, ok), true);
        std::set<std::string> explicitNames;
        for (const std::string& l : sw::lines(runCapture({"pacman", "-Qeq"}, 15000, ok))) explicitNames.insert(sw::trim(l));
        std::map<std::string, std::string> summary;
        std::vector<Pkg> installed;
        for (const Pkg& p : all) { summary[p.id] = p.summary; if (explicitNames.count(p.id)) installed.push_back(p); }
        std::vector<Pkg> updates = sw::parseUpdates(runCapture({"checkupdates"}, 120000, ok), Source::Pacman);
        for (Pkg& p : updates) p.summary = summary[p.id];
        post([installed = std::move(installed), updates = std::move(updates)]() mutable {
            g.pacmanInstalled = std::move(installed);
            g.updPacman = std::move(updates);
            g.loadingPacman = false;
            g.loadedPacman = true;
            rebuildIndex();
            g.dirty = true;
        });
    }).detach();
}

void loadAur() {
    if (g.aurHelper.empty() || !g.useAur || g.loadingAur) return;
    g.loadingAur = true;
    const std::string helper = g.aurHelper;
    std::thread([helper] {
        bool ok = false;
        std::vector<Pkg> installed = sw::parsePacmanInfo(runCapture({"pacman", "-Qmi"}, 30000, ok), true);
        for (Pkg& p : installed) { p.src = Source::Aur; p.origin = "aur"; }
        std::vector<Pkg> updates = sw::parseUpdates(runCapture({helper, "-Qua"}, 120000, ok), Source::Aur);
        std::map<std::string, std::string> summary;
        for (const Pkg& p : installed) summary[p.id] = p.summary;
        for (Pkg& p : updates) p.summary = summary[p.id];
        post([installed = std::move(installed), updates = std::move(updates)]() mutable {
            g.aurInstalled = std::move(installed);
            g.updAur = std::move(updates);
            g.loadingAur = false;
            g.loadedAur = true;
            rebuildIndex();
            g.dirty = true;
        });
    }).detach();
}
void loadAll() { loadFlatpak(); loadPacman(); loadAur(); }

// ---- searching -------------------------------------------------------------------------------------------------------------------------
std::string regexEscape(const std::string& w) {
    std::string out;
    for (char c : w) { if (std::strchr(".^$*+?()[]{}|\\", c)) out += '\\'; out += c; }
    return out;
}
std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}
void startSearch() {
    g.queryPending = false;
    const std::string q = sw::trim(g.query);
    const uint64_t serial = ++g.searchSerial;
    g.searchPacman.clear();
    g.searchAur.clear();
    g.searchedQuery = q;
    if (q.size() < 2) { g.searchingPacman = g.searchingAur = false; g.dirty = true; return; }
    if (g.usePacman && g.havePacman) {
        g.searchingPacman = true;
        std::thread([q, serial] {
            std::vector<std::string> argv = {"pacman", "-Ss", "--"};
            std::istringstream in(q);
            int words = 0;
            for (std::string w; in >> w && words < 6; words++) argv.push_back(regexEscape(w));
            bool ok = false;
            std::vector<Pkg> found = sw::parsePacmanSearch(runCapture(argv, 20000, ok));
            if (found.size() > 70) found.resize(70);
            post([found = std::move(found), serial]() mutable {
                if (serial != g.searchSerial) return;
                g.searchPacman = std::move(found);
                g.searchingPacman = false;
                g.dirty = true;
            });
        }).detach();
    } else g.searchingPacman = false;
    if (g.useAur && !g.aurHelper.empty()) {
        g.searchingAur = true;
        std::thread([q, serial] {
            bool ok = false;
            const std::string out = runCapture({"curl", "-fsS", "--max-time", "10", "--proto", "=https", "https://aur.archlinux.org/rpc/v5/search/" + urlEncode(q) + "?by=name-desc"}, 15000, ok);
            std::vector<Pkg> found = ok ? sw::parseAurJson(out) : std::vector<Pkg>();
            std::sort(found.begin(), found.end(), [](const Pkg& a, const Pkg& b) { return a.popularity > b.popularity; });
            if (found.size() > 40) found.resize(40);
            post([found = std::move(found), serial]() mutable {
                if (serial != g.searchSerial) return;
                g.searchAur = std::move(found);
                g.searchingAur = false;
                g.dirty = true;
            });
        }).detach();
    } else g.searchingAur = false;
    g.dirty = true;
}
void queryChanged() {
    g.queryPending = true;
    g.queryAt = Clock::now();
    g.band.reset();
    if (g.tab == Tab::Settings) g.tab = Tab::Discover;
    g.dirty = true;
}

// ---- one package -----------------------------------------------------------------------------------------------------------------------
void openDetail(const Pkg& p) {
    g.detail = p;
    g.detailOpen = true;
    g.detailInfo.clear();
    g.detailLoading = false;
    if (p.src == Source::Aur) { g.dirty = true; return; }
    g.detailLoading = true;
    const bool installed = isInstalled(p);
    std::vector<std::string> argv;
    if (p.src == Source::Flatpak) argv = installed ? std::vector<std::string>{"flatpak", "info", p.id} : std::vector<std::string>{"flatpak", "remote-info", p.origin.empty() ? "flathub" : p.origin, p.id};
    else argv = {"pacman", installed ? "-Qi" : "-Si", "--", p.id};
    if ((p.src == Source::Flatpak && (!sw::validFlatpakId(p.id) || (!installed && !sw::validRemote(argv[2])))) || (p.src != Source::Flatpak && !sw::validPackageName(p.id))) { g.detailLoading = false; return; }
    const std::string key = pkgKey(p);
    std::thread([argv, key] {
        bool ok = false;
        static const std::set<std::string> wanted = {"Version", "Licenses", "License", "Download size", "Installed size", "Download Size", "Installed Size", "URL", "Depends On", "Date", "Branch", "Runtime", "Repository", "Build Date", "Origin", "Installation"};
        std::vector<std::pair<std::string, std::string>> facts;
        for (const std::string& l : sw::lines(runCapture(argv, 20000, ok))) {
            const size_t c = l.find(':');
            if (c == std::string::npos) continue;
            const std::string k = sw::trim(l.substr(0, c));
            std::string v = sw::trim(l.substr(c + 1));
            if (!wanted.count(k) || v.empty() || v == "None") continue;
            if (v.size() > 110) v = v.substr(0, 107) + "…";
            facts.push_back({k, v});
        }
        post([facts = std::move(facts), key]() mutable {
            if (g.detailOpen && pkgKey(g.detail) == key) { g.detailInfo = std::move(facts); g.detailLoading = false; g.dirty = true; }
        });
    }).detach();
    g.dirty = true;
}

void openPkgbuild(const Pkg& p) {
    g.pkgbuildOpen = true;
    g.pkgbuildLoading = true;
    g.pkgbuild.clear();
    g_pkgLines.clear();
    g.pkgbuildScroll = 0;
    const std::string name = p.id, key = pkgKey(p);
    if (!sw::validPackageName(name)) { g.pkgbuildLoading = false; return; }
    std::thread([name, key] {
        bool ok = false;
        std::string text = runCapture({"curl", "-fsS", "--max-time", "15", "--proto", "=https", "--max-filesize", "524288", "https://aur.archlinux.org/cgit/aur.git/plain/PKGBUILD?h=" + urlEncode(name)}, 20000, ok);
        if (!ok) text.clear();
        post([text = std::move(text), key]() mutable {
            if (!g.pkgbuildOpen || pkgKey(g.detail) != key) return;
            g.pkgbuild = text.empty() ? std::string(i18n::tr("The PKGBUILD could not be fetched")) : text;
            g_pkgLines.clear();
            std::string tabless;
            for (char c : g.pkgbuild) { if (c == '\t') tabless += "    "; else tabless += c; }
            for (const std::string& l : sw::lines(tabless)) { g_pkgLines.push_back(l); if (g_pkgLines.size() >= 4000) break; }
            if (text.empty()) g.pkgbuild.clear();
            g.pkgbuildLoading = false;
            g.dirty = true;
        });
    }).detach();
}

// ---- jobs: install, remove and update one at a time --------------------------------------------------------------------------------------
std::string instFlag(const Pkg& p) {
    std::string inst = p.inst;
    if (inst.empty() && g.remoteInst.count(p.origin)) inst = g.remoteInst[p.origin];
    if (inst.empty() || inst == "system") return "--system";
    if (inst == "user") return "--user";
    return sw::validRemote(inst) ? "--installation=" + inst : "--system";
}
// The command of a job, or nothing when the names are not what a program should be given.
std::vector<std::string> jobArgv(const Job& j) {
    const Pkg& p = j.pkg;
    if (p.src == Source::Flatpak) {
        if (!sw::validFlatpakId(p.id)) return {};
        if (j.kind == "install") return sw::validRemote(p.origin) ? std::vector<std::string>{"flatpak", "install", "-y", "--noninteractive", instFlag(p), p.origin, p.id} : std::vector<std::string>();
        if (j.kind == "remove") return {"flatpak", "uninstall", "-y", "--noninteractive", instFlag(p), p.id};
        if (j.kind == "update") return {"flatpak", "update", "-y", "--noninteractive", instFlag(p), p.id};
        return {};
    }
    if (!sw::validPackageName(p.id)) return {};
    if (j.kind == "install" && p.src == Source::Pacman) return {"pkexec", "pacman", "-S", "--needed", "--noconfirm", "--", p.id};
    if (j.kind == "remove") return {"pkexec", "pacman", "-Rs", "--noconfirm", "--", p.id};  // (an AUR package that is installed is a pacman package too)
    return {};
}

void runJobs() {
    while (true) {
        Job job;
        {
            std::lock_guard<std::mutex> lock(g.jobMutex);
            if (g.jobs.empty()) { post([] { g.jobRunning = false; g.jobText.clear(); g.jobName.clear(); g.dirty = true; }); return; }
            job = g.jobs.front();
            g.jobs.pop_front();
        }
        const std::string verb = job.kind == "install" ? i18n::tr("Installing") : job.kind == "remove" ? i18n::tr("Removing") : i18n::tr("Updating");
        post([name = verb + " " + job.pkg.name] { g.jobName = name; g.jobText.clear(); g.dirty = true; });
        const auto argv = jobArgv(job);
        std::string last;
        bool ok = !argv.empty() && runStream(argv, [&](const std::string& line) { last = line; post([line] { g.jobText = line.size() > 90 ? line.substr(0, 87) + "…" : line; g.dirty = true; }); });
        const std::string key = pkgKey(job.pkg), done = job.kind == "install" ? i18n::tr("Installed") : job.kind == "remove" ? i18n::tr("Removed") : i18n::tr("Updated");
        const bool flat = job.pkg.src == Source::Flatpak;
        post([ok, key, done, last, name = job.pkg.name, flat] {
            g.busyKeys.erase(key);
            say(ok ? done + ": " + name : name + ": " + (last.empty() ? std::string(i18n::tr("it could not be done")) : last));
            g.iconBudget = 0;
            if (flat) { g.loadingFlatpak = false; loadFlatpak(); } else { g.loadingPacman = false; loadPacman(); g.loadingAur = false; loadAur(); }
        });
    }
}
void enqueue(const std::string& kind, const Pkg& p) {
    Job j{kind, p};
    if (jobArgv(j).empty()) { say(i18n::tr("That package name is not valid")); return; }
    if (g.busyKeys.count(pkgKey(p))) return;
    g.busyKeys.insert(pkgKey(p));
    bool start = false;
    {
        std::lock_guard<std::mutex> lock(g.jobMutex);
        g.jobs.push_back(j);
        if (!g.jobRunning) { g.jobRunning = true; start = true; }
    }
    if (start) std::thread(runJobs).detach();
    g.dirty = true;
}

void openInTerminal(const std::vector<std::string>& argv, const std::string& note) {
    std::vector<std::string> full = {g.terminal, "-e"};
    full.insert(full.end(), argv.begin(), argv.end());
    spawn(full);
    say(note);
}
void aurInstall(const Pkg& p) {
    if (g.aurHelper.empty() || !sw::validPackageName(p.id)) return;
    openInTerminal({g.aurHelper, "-S", "--", p.id}, i18n::tr("Opened in the terminal: finish there"));
}
void updateAll() {
    openInTerminal({"bash", projectDir() + "/scripts/system-update.sh", g.useAur && !g.aurHelper.empty() ? "1" : "0", g.useFlatpak && g.haveFlatpak ? "1" : "0"}, i18n::tr("Opened in the terminal: finish there"));
}

// What the main button of a package does.
void primaryAction(const Pkg& p) {
    if (isBusy(p)) return;
    const bool installed = isInstalled(p);
    if (p.src == Source::Flatpak) {
        if (!updateOf(p).empty()) enqueue("update", p);
        else if (installed) { if (sw::validFlatpakId(p.id)) spawn({"flatpak", "run", p.id}); }
        else enqueue("install", p);
    } else if (p.src == Source::Pacman) {
        if (installed) openDetail(p); else enqueue("install", p);
    } else openDetail(p);
}

// ---- the keys --------------------------------------------------------------------------------------------------------------------------
bool modActive(const char* name) { return g.xkbState && xkb_state_mod_name_is_active(g.xkbState, name, XKB_STATE_MODS_EFFECTIVE) > 0; }

std::string keyText(uint32_t key, xkb_keysym_t sym, bool& consumed) {
    consumed = false;
    if (g.composeState && !modActive(XKB_MOD_NAME_CTRL) && !modActive(XKB_MOD_NAME_ALT)) {
        xkb_compose_state_feed(g.composeState, sym);
        switch (xkb_compose_state_get_status(g.composeState)) {
            case XKB_COMPOSE_COMPOSING: consumed = true; return "";
            case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(g.composeState); consumed = true; return "";
            case XKB_COMPOSE_COMPOSED: {
                char buf[64];
                const int n = xkb_compose_state_get_utf8(g.composeState, buf, sizeof buf);
                xkb_compose_state_reset(g.composeState);
                return n > 0 ? std::string(buf, static_cast<size_t>(n)) : "";
            }
            default: break;
        }
    }
    char buf[16];
    const int n = xkb_state_key_get_utf8(g.xkbState, key + 8, buf, sizeof buf);
    if (n <= 0 || static_cast<unsigned char>(buf[0]) < 0x20 || buf[0] == 0x7f) return "";
    return std::string(buf, static_cast<size_t>(n));
}
size_t prevChar(const std::string& s, size_t i) { if (i == 0) return 0; i--; while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i--; return i; }
size_t nextChar(const std::string& s, size_t i) { if (i >= s.size()) return s.size(); i++; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++; return i; }

void closeTopDialog() {
    if (g.helpOpen) g.helpOpen = false;
    else if (g.pkgbuildOpen) g.pkgbuildOpen = false;
    else if (g.detailOpen) g.detailOpen = false;
    g.dirty = true;
}
bool dialogsOpen() { return g.helpOpen || g.pkgbuildOpen || g.detailOpen; }

bool handleKey(uint32_t key) {
    if (!g.xkbState) return false;
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(g.xkbState, key + 8);
    const bool ctrl = modActive(XKB_MOD_NAME_CTRL);
    g.dirty = true;
    if (sym == XKB_KEY_Escape) {
        if (dialogsOpen()) closeTopDialog();
        else if (!g.query.empty()) { g.query.clear(); g.cursor = 0; queryChanged(); }
        return false;
    }
    if (dialogsOpen()) {
        if (g.pkgbuildOpen && (sym == XKB_KEY_Down || sym == XKB_KEY_Up || sym == XKB_KEY_Page_Down || sym == XKB_KEY_Page_Up)) {
            const double d = sym == XKB_KEY_Down ? 36 : sym == XKB_KEY_Up ? -36 : sym == XKB_KEY_Page_Down ? 400 : -400;
            g.pkgbuildScroll = std::clamp(g.pkgbuildScroll + d, 0.0, std::max(0.0, g_pkgLines.size() * 18.0 - 380));
            return true;
        }
        return false;
    }
    if (ctrl) {
        if (sym == XKB_KEY_v || sym == XKB_KEY_V) {
            bool ok = false;
            std::string p = runCapture({"wl-paste", "--no-newline"}, 800, ok);
            p.erase(std::remove(p.begin(), p.end(), '\n'), p.end());
            if (ok && !p.empty() && p.size() < 200) { g.query.insert(g.cursor, p); g.cursor += p.size(); queryChanged(); }
        } else if (sym == XKB_KEY_q || sym == XKB_KEY_Q || sym == XKB_KEY_w || sym == XKB_KEY_W) g.running = false;
        else if (sym == XKB_KEY_r || sym == XKB_KEY_R) { loadAll(); }
        return false;
    }
    g.cursor = std::min(g.cursor, g.query.size());
    switch (sym) {
        case XKB_KEY_BackSpace: if (g.cursor > 0) { const size_t p = prevChar(g.query, g.cursor); g.query.erase(p, g.cursor - p); g.cursor = p; queryChanged(); } return true;
        case XKB_KEY_Delete: if (g.cursor < g.query.size()) { g.query.erase(g.cursor, nextChar(g.query, g.cursor) - g.cursor); queryChanged(); } return true;
        case XKB_KEY_Left: g.cursor = prevChar(g.query, g.cursor); return true;
        case XKB_KEY_Right: g.cursor = nextChar(g.query, g.cursor); return true;
        case XKB_KEY_Home: g.cursor = 0; return false;
        case XKB_KEY_End: g.cursor = g.query.size(); return false;
        case XKB_KEY_Down: g.band.max = g.contentMax; g.band.by(60); return true;
        case XKB_KEY_Up: g.band.max = g.contentMax; g.band.by(-60); return true;
        case XKB_KEY_Page_Down: g.band.max = g.contentMax; g.band.by(g.height - 200); return true;
        case XKB_KEY_Page_Up: g.band.max = g.contentMax; g.band.by(-(g.height - 200)); return true;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_Tab: return false;
        case XKB_KEY_F5: loadAll(); return false;
        default: break;
    }
    bool consumed;
    const std::string t = keyText(key, sym, consumed);
    if (t.empty() || g.query.size() > 120) return consumed;
    g.query.insert(g.cursor, t);
    g.cursor += t.size();
    queryChanged();
    return true;
}

// ---- the mouse -------------------------------------------------------------------------------------------------------------------------
void setHoverImpl() {
    int id = None, arg = 0;
    if (g.inside) for (auto it = g.hits.rbegin(); it != g.hits.rend(); ++it) if (it->r.contains(g.px, g.py)) { id = it->id; arg = it->arg; break; }
    if (id != g.hoverId || arg != g.hoverArg) { g.hoverId = id; g.hoverArg = arg; g.dirty = true; }
}
void updateCursor() {
    if (!g.cursorMgr || !g.pointer || !g.inside) return;
    if (!g.cursorDev) g.cursorDev = wp_cursor_shape_manager_v1_get_pointer(g.cursorMgr, g.pointer);
    int shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    if (g.hoverId == SearchBox) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    else if (g.hoverId != None && g.hoverId != Scrim && g.hoverId != Content) shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    if (shape == g.cursorShape) return;
    g.cursorShape = shape;
    wp_cursor_shape_device_v1_set_shape(g.cursorDev, g.enterSerial, shape);
}
void setHover() { setHoverImpl(); updateCursor(); }

void onClick(uint32_t button) {
    if (button != 0x110) return;
    const int id = g.hoverId, arg = g.hoverArg;
    // the dialogs
    if (id == DialogClose) { closeTopDialog(); return; }
    if (id == Scrim) { if (arg == 0) closeTopDialog(); return; }
    if (g.pkgbuildOpen) {
        if (id == DialogMain && !g.pkgbuild.empty()) { aurInstall(g.detail); g.pkgbuildOpen = false; g.detailOpen = false; g.dirty = true; }
        return;
    }
    if (g.detailOpen) {
        const Pkg p = g.detail;
        if (id == DialogMain) {
            if (p.src == Source::Aur) { if (!isInstalled(p)) openPkgbuild(p); else if (!updateOf(p).empty()) { aurInstall(p); g.detailOpen = false; } }
            else if (isInstalled(p) && updateOf(p).empty()) {}
            else { primaryAction(p); g.detailOpen = false; }
        } else if (id == DialogSecond) { enqueue("remove", p); g.detailOpen = false; }
        else if (id == DialogThird) { if (sw::validFlatpakId(p.id)) spawn({"flatpak", "run", p.id}); g.detailOpen = false; }
        g.dirty = true;
        return;
    }
    if (g.helpOpen) return;
    switch (id) {
        case BtnClose: g.running = false; break;
        case BtnHelp: g.helpOpen = true; break;
        case BtnSettings: g.tab = g.tab == Tab::Settings ? Tab::Discover : Tab::Settings; g.band.reset(); g.filter = 0; break;
        case SearchClear: g.query.clear(); g.cursor = 0; queryChanged(); break;
        case SearchBox: break;
        case TabBtn: g.tab = static_cast<Tab>(arg); g.band.reset(); g.filter = 0; break;
        case FilterBtn: g.filter = arg; g.band.reset(); break;
        case CatBtn: g.category = arg; g.band.reset(); break;
        case Card: if (arg >= 0 && arg < static_cast<int>(g.shown.size())) openDetail(g.shown[static_cast<size_t>(arg)]); break;
        case CardBtn: if (arg >= 0 && arg < static_cast<int>(g.shown.size())) primaryAction(g.shown[static_cast<size_t>(arg)]); break;
        case HeroBtn: if (const Pkg* f = featured()) primaryAction(*f); break;
        case HeroCard: if (const Pkg* f = featured()) openDetail(*f); break;
        case UpdateAll: updateAll(); break;
        case Refresh: loadAll(); say(i18n::tr("Looking for updates…")); break;
        case ToggleBtn:
            if (arg == 0 && g.haveFlatpak) { g.useFlatpak = !g.useFlatpak; if (g.useFlatpak) loadFlatpak(); else { g.catalog.clear(); g.flatpakInstalled.clear(); g.updFlatpak.clear(); } }
            else if (arg == 1 && g.havePacman) { g.usePacman = !g.usePacman; if (g.usePacman) loadPacman(); else { g.pacmanInstalled.clear(); g.updPacman.clear(); } }
            else if (arg == 2 && !g.aurHelper.empty()) { g.useAur = !g.useAur; if (g.useAur) loadAur(); else { g.aurInstalled.clear(); g.updAur.clear(); } }
            rebuildIndex();
            saveSettings();
            if (!g.query.empty()) startSearch();
            break;
        default: break;
    }
    g.dirty = true;
}
void onWheel(double v) {
    if (g.pkgbuildOpen) { g.pkgbuildScroll = std::clamp(g.pkgbuildScroll + v * 3, 0.0, std::max(0.0, g_pkgLines.size() * 18.0 - 380)); g.dirty = true; return; }
    if (dialogsOpen()) return;
    g.band.max = g.contentMax;
    g.band.by(v * 3);
    g.dirty = true;
}

// ---- Wayland ---------------------------------------------------------------------------------------------------------------------------
void onFrameDone(void*, wl_callback* cb, uint32_t) { wl_callback_destroy(cb); g.frameCallback = nullptr; }
const wl_callback_listener kFrameListener = {onFrameDone};
void onBufferRelease(void* data, wl_buffer*) { static_cast<Buffer*>(data)->busy = false; }
const wl_buffer_listener kBufferListener = {onBufferRelease};

Buffer* acquireBuffer(int width, int height, double scale) {
    Buffer* spare = nullptr;
    for (auto& slot : g.buffers) {
        if (slot.busy) continue;
        if (slot.buffer && slot.frame.lw == width && slot.frame.lh == height && slot.frame.scale == scale) return &slot;
        if (!spare) spare = &slot;
    }
    if (!spare) return nullptr;
    spare->clear();
    auto& frame = spare->frame;
    if (!hidpi::begin(frame, width, height, scale, "end4pC-softwar3")) return nullptr;
    wl_shm_pool* pool = wl_shm_create_pool(g.shm, frame.fd, static_cast<int32_t>(frame.size));
    if (pool) {
        spare->buffer = wl_shm_pool_create_buffer(pool, 0, frame.pw, frame.ph, frame.stride, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
    }
    close(frame.fd);
    frame.fd = -1;
    if (!spare->buffer) { spare->clear(); return nullptr; }
    wl_buffer_add_listener(spare->buffer, &kBufferListener, spare);
    return spare;
}

void render() {
    if (!g.configured || !g.surface || g.frameCallback) return;
    Buffer* slot = acquireBuffer(g.width, g.height, g.scale.factor());
    if (!slot) return;
    g_scale = g.scale.factor();
    hidpi::Frame& f = slot->frame;
    cairo_t* cr = mkcr(f.surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    drawWindow(cr, g.width, g.height);
    cairo_destroy(cr);
    cairo_surface_flush(f.surface);
    g.frameCallback = wl_surface_frame(g.surface);
    if (g.frameCallback) wl_callback_add_listener(g.frameCallback, &kFrameListener, nullptr);
    slot->busy = true;
    hidpi::present(g.surface, slot->buffer, f, g.scale);
    g.dirty = false;
    setHover();
}

void onWmPing(void*, xdg_wm_base* wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
const xdg_wm_base_listener kWmListener = {onWmPing};
void onXdgConfigure(void*, xdg_surface* s, uint32_t serial) { xdg_surface_ack_configure(s, serial); g.configured = true; g.dirty = true; }
const xdg_surface_listener kXdgSurfaceListener = {onXdgConfigure};
void onTopConfigure(void*, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
    if (w > 0 && h > 0) { g.width = std::max(kMinW, w); g.height = std::max(kMinH, h); }
    g.dirty = true;
}
void onTopClose(void*, xdg_toplevel*) { g.running = false; }
const xdg_toplevel_listener kToplevelListener = {onTopConfigure, onTopClose, nullptr, nullptr};

void onPEnter(void*, wl_pointer*, uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t y) { g.enterSerial = serial; g.cursorShape = -1; g.inside = true; g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); setHover(); }
void onPLeave(void*, wl_pointer*, uint32_t, wl_surface*) { g.inside = false; setHover(); }
void onPMotion(void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) { g.px = wl_fixed_to_double(x); g.py = wl_fixed_to_double(y); setHover(); }
void onPButton(void*, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) { if (state == WL_POINTER_BUTTON_STATE_PRESSED) onClick(button); }
void onPAxis(void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) { if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) onWheel(wl_fixed_to_double(value)); }
const wl_pointer_listener kPointerListener = {onPEnter, onPLeave, onPMotion, onPButton, onPAxis, [](void*, wl_pointer*) {}, [](void*, wl_pointer*, uint32_t) {},
                                              [](void*, wl_pointer*, uint32_t, uint32_t) {}, [](void*, wl_pointer*, uint32_t, int32_t) {}, nullptr, nullptr, nullptr};

Clock::time_point g_lastReload = Clock::now();
bool g_focusReload = false;
void onKKeymap(void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            if (!g.xkbCtx) g.xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            xkb_keymap* km = xkb_keymap_new_from_string(g.xkbCtx, static_cast<const char*>(map), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            munmap(map, size);
            if (km) {
                if (g.xkbState) xkb_state_unref(g.xkbState);
                if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
                g.xkbMap = km;
                g.xkbState = xkb_state_new(km);
            }
        }
    }
    close(fd);
}
void onKKey(void*, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) { if (key == g.repeatKey) g.repeatKey = 0; return; }
    if (handleKey(key) && g.kbRate > 0) { g.repeatKey = key; g.repeatAt = Clock::now() + std::chrono::milliseconds(g.kbDelay); }
    else g.repeatKey = 0;
}
void onKMods(void*, wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) { if (g.xkbState) xkb_state_update_mask(g.xkbState, dep, lat, lock, 0, 0, group); }
void onKRepeat(void*, wl_keyboard*, int32_t rate, int32_t delay) { g.kbRate = rate; g.kbDelay = delay; }
// (coming back to the window, e.g. when the terminal of an install is closed: the lists are read again)
const wl_keyboard_listener kKeyboardListener = {onKKeymap, [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) { g_focusReload = true; }, [](void*, wl_keyboard*, uint32_t, wl_surface*) { g.repeatKey = 0; },
                                                onKKey, onKMods, onKRepeat};

void onSeatCaps(void*, wl_seat* seat, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !g.pointer) { g.pointer = wl_seat_get_pointer(seat); wl_pointer_add_listener(g.pointer, &kPointerListener, nullptr); }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !g.keyboard) { g.keyboard = wl_seat_get_keyboard(seat); wl_keyboard_add_listener(g.keyboard, &kKeyboardListener, nullptr); }
}
const wl_seat_listener kSeatListener = {onSeatCaps, [](void*, wl_seat*, const char*) {}};

void onGlobal(void*, wl_registry* reg, uint32_t name, const char* iface, uint32_t version) {
    if (!std::strcmp(iface, wl_compositor_interface.name)) g.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!std::strcmp(iface, wl_shm_interface.name)) g.shm = static_cast<wl_shm*>(wl_registry_bind(reg, name, &wl_shm_interface, 1));
    else if (!std::strcmp(iface, wp_viewporter_interface.name) && !hidpi::disabled()) g.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
    else if (!std::strcmp(iface, wp_fractional_scale_manager_v1_interface.name) && !hidpi::disabled())
        g.fscaleMgr = static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wp_cursor_shape_manager_v1_interface.name)) g.cursorMgr = static_cast<wp_cursor_shape_manager_v1*>(wl_registry_bind(reg, name, &wp_cursor_shape_manager_v1_interface, 1));
    else if (!std::strcmp(iface, wl_seat_interface.name)) {
        g.seat = static_cast<wl_seat*>(wl_registry_bind(reg, name, &wl_seat_interface, std::min(version, 5u)));
        wl_seat_add_listener(g.seat, &kSeatListener, nullptr);
    } else if (!std::strcmp(iface, xdg_wm_base_interface.name)) {
        g.wm = static_cast<xdg_wm_base*>(wl_registry_bind(reg, name, &xdg_wm_base_interface, 1));
        xdg_wm_base_add_listener(g.wm, &kWmListener, nullptr);
    }
}
const wl_registry_listener kRegistryListener = {onGlobal, [](void*, wl_registry*, uint32_t) {}};

bool connectWayland() {
    g.display = wl_display_connect(nullptr);
    if (!g.display) { std::fprintf(stderr, "end4pC-softwar3: no Wayland display\n"); return false; }
    g.registry = wl_display_get_registry(g.display);
    wl_registry_add_listener(g.registry, &kRegistryListener, nullptr);
    if (wl_display_roundtrip(g.display) < 0 || !g.compositor || !g.shm || !g.wm) { std::fprintf(stderr, "end4pC-softwar3: missing Wayland globals\n"); return false; }
    wl_display_roundtrip(g.display);
    g.surface = wl_compositor_create_surface(g.compositor);
    hidpi::attach(g.scale, g.surface, g.viewporter, g.fscaleMgr, [] { g.dirty = true; });
    g.xsurface = xdg_wm_base_get_xdg_surface(g.wm, g.surface);
    xdg_surface_add_listener(g.xsurface, &kXdgSurfaceListener, nullptr);
    g.toplevel = xdg_surface_get_toplevel(g.xsurface);
    xdg_toplevel_add_listener(g.toplevel, &kToplevelListener, nullptr);
    xdg_toplevel_set_title(g.toplevel, "Softwar3");
    xdg_toplevel_set_app_id(g.toplevel, "end4pC-softwar3");
    xdg_toplevel_set_min_size(g.toplevel, kMinW, kMinH);
    wl_surface_commit(g.surface);
    return true;
}

void tick() {
    const auto now = Clock::now();
    {  // what the threads have to tell
        std::vector<std::function<void()>> todo;
        { std::lock_guard<std::mutex> lock(g.postMutex); todo.swap(g.posted); }
        for (auto& fn : todo) fn();
    }
    if (g.queryPending && now - g.queryAt > std::chrono::milliseconds(280)) startSearch();
    if (g_focusReload && now - g_lastReload > std::chrono::seconds(25)) { g_focusReload = false; g_lastReload = now; if (!g.jobRunning) loadAll(); }
    g_focusReload = false;
    if (g.repeatKey && now >= g.repeatAt) {
        if (!handleKey(g.repeatKey)) g.repeatKey = 0;
        g.repeatAt = now + std::chrono::milliseconds(std::max(1, 1000 / std::max(1, g.kbRate)));
    }
    if (mtimeOf(colorsPath()) != g_colorsStamp) { loadColors(); g.dirty = true; }
    if (g.band.step()) g.dirty = true;
    if (!g.toast.empty() || g.jobRunning || g.loadingFlatpak || g.loadingPacman || g.searchingPacman || g.searchingAur || g.queryPending || g.detailLoading || g.pkgbuildLoading) g.dirty = true;
    {  // the caret blinks
        static bool lastOn = true;
        const bool on = std::chrono::duration_cast<std::chrono::milliseconds>(now - g.start).count() / 530 % 2 == 0;
        if (on != lastOn) { lastOn = on; g.dirty = true; }
    }
}

int pollTimeout() {
    int t = g.jobRunning || g.loadingFlatpak || g.loadingPacman || g.searchingPacman || g.searchingAur || g.detailLoading || g.pkgbuildLoading ? 40 : g.band.busy() ? 16 : 260;
    if (g.repeatKey) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(g.repeatAt - Clock::now()).count();
        t = std::min<int>(t, static_cast<int>(std::max<long long>(1, left)));
    }
    return t;
}

void teardown() {
    for (auto& kv : g.icons) if (kv.second) cairo_surface_destroy(kv.second);
    if (g.cursorDev) wp_cursor_shape_device_v1_destroy(g.cursorDev);
    if (g.frameCallback) wl_callback_destroy(g.frameCallback);
    if (g.toplevel) xdg_toplevel_destroy(g.toplevel);
    if (g.xsurface) xdg_surface_destroy(g.xsurface);
    hidpi::detach(g.scale);
    if (g.surface) wl_surface_destroy(g.surface);
    for (auto& b : g.buffers) b.clear();
    if (g.display) { wl_display_flush(g.display); wl_display_disconnect(g.display); }
    if (g.composeState) xkb_compose_state_unref(g.composeState);
    if (g.composeTable) xkb_compose_table_unref(g.composeTable);
    if (g.xkbState) xkb_state_unref(g.xkbState);
    if (g.xkbMap) xkb_keymap_unref(g.xkbMap);
    if (g.xkbCtx) xkb_context_unref(g.xkbCtx);
}

volatile sig_atomic_t g_term = 0;
void onTermSignal(int) { g_term = 1; }

int run() {
    std::string lang;
    const std::string cfg = readFile(configPath());
    jsonValue(cfg, "language", lang);
    std::string mat, style, scale, term;
    matsym::assetsDir() = assetsDir();
    matsym::enabled() = jsonValue(cfg, "materialIcons", mat) && mat == "1";
    if (jsonValue(cfg, "iconScale", scale) && !scale.empty()) g_iconScale = std::clamp(std::atoi(scale.c_str()), 60, 150);
    if (jsonValue(cfg, "iconStyle", style) && !style.empty()) g_iconStyle = style;
    if (jsonValue(cfg, "terminal", term) && !term.empty() && term.find_first_of(" /;&|$`\"'\\") == std::string::npos) g.terminal = term;
    i18n::load(lang, assetsDir(), dataDir() + "/i18n");
    applyShellFont(fontFamilyFromConfig(dataDir() + "/config.json"), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightText", 450), fontWeightFromConfig(dataDir() + "/config.json", "fontWeightTitle", 550));
    loadColors();
    loadSettings();
    g.haveFlatpak = haveTool("flatpak");
    g.havePacman = haveTool("pacman");
    g.aurHelper = haveTool("yay") ? "yay" : haveTool("paru") ? "paru" : "";
    if (!connectWayland()) return 1;
    g.xkbCtx = g.xkbCtx ? g.xkbCtx : xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    {
        const char* loc = std::getenv("LC_ALL");
        if (!loc || !*loc) loc = std::getenv("LC_CTYPE");
        if (!loc || !*loc) loc = std::getenv("LANG");
        g.composeTable = xkb_compose_table_new_from_locale(g.xkbCtx, loc && *loc ? loc : "C", XKB_COMPOSE_COMPILE_NO_FLAGS);
        if (g.composeTable) g.composeState = xkb_compose_state_new(g.composeTable, XKB_COMPOSE_STATE_NO_FLAGS);
    }
    cairo_surface_t* dummy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* dcr = mkcr(dummy);
    g_measure = pango_cairo_create_layout(dcr);

    int wakePipe[2];
    if (pipe2(wakePipe, O_CLOEXEC | O_NONBLOCK) < 0) return 1;
    g_wakeFd = wakePipe[1];
    loadAll();

    std::signal(SIGTERM, onTermSignal);
    std::signal(SIGINT, onTermSignal);
    std::signal(SIGHUP, onTermSignal);
    std::signal(SIGPIPE, SIG_IGN);
    while (g.running && !g_term) {
        while (wl_display_prepare_read(g.display) != 0) wl_display_dispatch_pending(g.display);
        wl_display_flush(g.display);
        pollfd fds[] = {{wl_display_get_fd(g.display), POLLIN, 0}, {wakePipe[0], POLLIN, 0}};
        if (poll(fds, 2, pollTimeout()) < 0 && errno != EINTR) { wl_display_cancel_read(g.display); break; }
        if (fds[0].revents & POLLIN) wl_display_read_events(g.display);
        else wl_display_cancel_read(g.display);
        wl_display_dispatch_pending(g.display);
        if (fds[0].revents & (POLLERR | POLLHUP)) break;
        if (fds[1].revents & POLLIN) {
            char junk[64];
            while (read(wakePipe[0], junk, sizeof junk) > 0) {}
            g.dirty = true;
        }
        tick();
        if (g.dirty) render();
    }
    teardown();
    g_object_unref(g_measure);
    cairo_destroy(dcr);
    cairo_surface_destroy(dummy);
    return 0;
}
