// Tests of the model of Softwar3 (src/software/model.h): what the package tools print, the JSON of the AUR, searching and the checks on names.
#include <cstdio>

#include "../../src/software/model.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main() {
    using namespace sw;
    // names
    CHECK(validPackageName("firefox") && validPackageName("lib32-glibc") && validPackageName("g++") && validPackageName("python-3.12"));
    CHECK(!validPackageName("") && !validPackageName("-Rns") && !validPackageName("a b") && !validPackageName("a;rm") && !validPackageName("$(x)") && !validPackageName(".hidden"));
    CHECK(validFlatpakId("org.mozilla.firefox") && validFlatpakId("io.github.some_app-x.App"));
    CHECK(!validFlatpakId("firefox") && !validFlatpakId("-x.y") && !validFlatpakId("a.b c") && !validFlatpakId("a..") && !validFlatpakId("a/b.c"));
    CHECK(validRemote("flathub") && !validRemote("--user") && !validRemote("a b"));

    // flatpak table
    {
        const auto v = parseFlatpakTable("org.mozilla.firefox\tFirefox\tFast browser\t130.0\tflathub\nbroken line\norg.mozilla.firefox\tDup\tx\t1\tflathub\ncom.valvesoftware.Steam\tSteam\t\t1.0\tflathub\n", false);
        CHECK(v.size() == 2 && v[0].id == "org.mozilla.firefox" && v[0].name == "Firefox" && v[0].summary == "Fast browser" && v[0].origin == "flathub" && !v[0].installed);
        CHECK(v[1].summary.empty());
    }
    // pacman -Ss
    {
        const auto v = parsePacmanSearch("extra/vlc 3.0.21-1 [installed]\n    Multi-platform MPEG, VCD/DVD, and DivX player\ncore/linux 6.1-1 (base)\n    The Linux kernel\nweird line without slash\n");
        CHECK(v.size() == 2 && v[0].id == "vlc" && v[0].origin == "extra" && v[0].version == "3.0.21-1" && v[0].installed && v[0].summary.find("Multi-platform") == 0);
        CHECK(v[1].id == "linux" && !v[1].installed);
    }
    // pacman -Qi
    {
        const auto v = parsePacmanInfo("Installed From  : cachyos-extra-v3\nName            : vlc\nVersion         : 3.0.21-1\nDescription     : A player\nURL             : https://x.org\n\nName            : zsh\nVersion         : 5.9\nDescription     : A shell\n", true);
        CHECK(v.size() == 2 && v[1].id == "zsh" && v[1].installed && v[0].url == "https://x.org" && v[0].origin == "cachyos-extra-v3");
    }
    // Interactive package manager prompts.
    CHECK(packagePrompt(":: Proceed with installation? [Y/n] ") == Prompt::YesNo);
    CHECK(packagePrompt("Proceed with these changes? [y/N]: ") == Prompt::YesNo);
    CHECK(packagePrompt("Enter a selection (default=all): ") == Prompt::Selection);
    CHECK(packagePrompt("Which do you want to use (0 to abort)? [0-2]: ") == Prompt::Selection);
    CHECK(packagePrompt("Password:") == Prompt::None);
    CHECK(packagePrompt("==> ") == Prompt::Selection);
    CHECK(validPackageSelection("Ab") && validPackageSelection("1 2-4"));
    CHECK(!validPackageSelection("a;whoami") && !validPackageSelection("invalid"));
    // updates
    {
        const auto v = parseUpdates("ada 4.0.0-1 -> 4.1.1-1\nbad line\ndarkly-bin 0.5.46-1 -> 0.5.49-1 [19h44m]\n-evil 1 -> 2\n", Source::Pacman);
        CHECK(v.size() == 2 && v[0].id == "ada" && v[0].newVersion == "4.1.1-1" && v[0].update && v[1].newVersion == "0.5.49-1");
    }
    // JSON and the AUR
    {
        const std::string text = R"({"resultcount":2,"results":[{"Description":"A fzf TUI é \"quoted\"","Maintainer":null,"Name":"lsparu","PackageBase":"lsparu-git","MakeDepends":["git","rust"],"NumVotes":8,"OutOfDate":null,"Popularity":0.000023,"URL":"https://github.com/x","Version":"1.0-1"},{"Name":"bad name","Version":"1"},{"Name":"paru","NumVotes":900,"OutOfDate":1700000000,"Maintainer":"morganamilo","Version":"2.0-1","Description":"Feature packed AUR helper"}]})";
        const auto v = parseAurJson(text);
        CHECK(v.size() == 2 && v[0].id == "lsparu" && v[0].packageBase == "lsparu-git" && v[0].votes == 8 && v[0].summary == "A fzf TUI \xC3\xA9 \"quoted\"" && !v[0].outOfDate && v[0].maintainer.empty());
        CHECK(v[0].makeDepends == (std::vector<std::string>{"git", "rust"}));
        CHECK(v[1].id == "paru" && v[1].outOfDate && v[1].maintainer == "morganamilo" && v[1].src == Source::Aur);
        CHECK(parseAurJson("not json").empty() && parseAurJson("{\"results\": 5}").empty() && parseAurJson("").empty());
        Json deep;
        CHECK(!parseJson(std::string(100, '['), deep));  // (too deep: refused, not a crash)
    }
    // searching
    {
        Pkg a; a.id = a.name = "vlc"; a.summary = "media player";
        Pkg b; b.id = "org.videolan.VLC"; b.name = "VLC media player"; b.summary = "plays everything";
        Pkg c; c.id = c.name = "mpv"; c.summary = "a media player based on vlc";
        CHECK(matchScore(a, "vlc") == 100);
        CHECK(matchScore(a, "vlc") > matchScore(c, "vlc"));
        CHECK(matchScore(a, "VLC player") > 0 && matchScore(a, "vlc zzz") == 0 && matchScore(a, "") == 0);
        CHECK(matchScore(b, "vlc") > 0);
    }
    if (failures == 0) std::puts("software model: all ok");
    return failures ? 1 : 0;
}
