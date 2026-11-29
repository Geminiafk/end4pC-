[← end4pC docs](README.md)

# Softwar3: the software store

A software store for Arch, a program of its own (`end4pC-softwar3`, or `end4pC softwar3`). It finds apps and packages in one place, installs, removes and updates them, and shows what has a new version. The sources are **Flatpak** (Flathub), **pacman** (the Arch repositories) and, if you switch it on, the **AUR**. It looks like the rest of the shell and uses no toolkit.

## Launching it

- **Application menu / launcher:** look for **Softwar3**; `end4pC update` and the installer add its entry. From a terminal or a key bind: `end4pC softwar3`; in Tools > Keybinds it is a Shell action.
- It opens floating and centred (there is a Hyprland rule for it, like Discover's).
- It needs `flatpak` and/or `pacman`; for the AUR, `yay` or `paru`. A source that is not on your system is shown as off in its Settings.

## The window

- **Header:** the mark and the name at the left, the **search** in the middle (type anywhere), help (`?`) and close at the right.
- **Discover:** a featured app every day (a big card at the top) and groups of popular apps from Flathub (Popular, Internet, Media, Graphics, Games, Work). Typing in the search finds apps and packages in every source that is on, best matches first; the chips at the right filter by source.
- **Installed:** what you have, with its source. Pacman shows what you installed on purpose (not the dependencies).
- **Updates:** what has a new version, with the number on the tab. Flatpak apps update from the card; **Update all** opens a terminal that updates the whole system (the same script as the updates module of the bar); **Check again** looks again.
- **Settings:** the sources. Flatpak, Pacman and AUR switches (the choice is remembered in `~/.local/share/end4pC/softwar3.txt`; the AUR is off until you switch it on).
- A card shows the icon, the name, where it comes from (Flatpak, Pacman, AUR) and one button: **Install**, **Open** (Flatpak apps), **Update**, **Installed** or **Review** (AUR). Click the card for its details and for **Remove**.

## How things are installed

- **Flatpak:** with `flatpak` itself, in the installation of its remote (system or user). The bar at the bottom shows what is running.
- **Pacman:** `pkexec pacman -S` (it asks for your password with the shell's own dialog); removing uses `pacman -Rs`. Names are checked before they are given to any program and nothing goes through a shell.
- **AUR:** anyone can publish a package there, so **you read the PKGBUILD first**: the button opens it in the window, and only "I read it" runs the install, in your terminal with `yay` (or `paru`), where you see everything and answer its questions. Orphaned or out-of-date packages are marked.
- Arch does not support partial upgrades: for the whole system use **Update all**.

## Keys

Type to search; Esc clears the search or closes a dialog; Up / Down / Page Up / Page Down scroll; Ctrl+R or F5 read the lists again (they are also read when you come back to the window, for example when the terminal of an install is closed); Ctrl+Q closes.
