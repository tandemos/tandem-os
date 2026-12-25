# Themes

## Desktops, palettes and workspaces (5.0)

Settings > **Desktops** shows 44 of them, on two pages. Each one changes the bar, dock, window buttons, corners, colours and wallpaper, so Tandem looks and works
like that desktop. They are drawn by Tandem itself; none of those projects' code is in it.

    style Ubuntu        Tandem GNOME KDE Mac Windows Ubuntu Cinnamon XFCE MATE LXQt LXDE Budgie Pantheon Deepin COSMIC Unity
                        Enlightenment i3 Sway Hyprland WindowMaker CDE Trinity GNOME2
    palette nord        dracula catppuccin latte gruvbox solarized solarized-light tokyo-night everforest rose-pine monokai one-dark
                        adwaita breeze arc kanagawa, or none
    desk 2              four workspaces: also Ctrl and left or right, or click the marks in the bar

**i3, Sway and Hyprland tile**: windows arrange themselves, the first on the left half and the others on the right.
A palette goes with every desktop. In `theme.txt` it is the line `palette nord`, and `dock left` puts the dock at the side.

Nearly everything about the look can be changed. **Settings > Customize** has the common things. The rest is in `theme.txt` in your Home folder:
open it with Notes, change a line, press Save, and it happens right away.

    theme list                     neon, paper, retro, minimal, giant, and your own
    theme use neon
    theme set corners 0            change one thing
    theme help                     all the words
    theme save mine                keep it in Home > Themes, to share or to come back to
    theme reset

A theme is a text file with one `word value` a line: style, mode, accent, wallpaper, font, bar, bar-height, bar-color, bar-glass, clock, dock,
dock-size, dock-color, dock-glass, dock-apps, corners, buttons, shadow, glide, icons, clawd-size. What a theme doesn't mention comes from the style.
