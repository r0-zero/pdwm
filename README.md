### pdwm & phyOS-dwm
#### pdwm & phyOS-dwm are both suckless dwm forks. Both of them are in this repo, please read below to understand why. Also note that dwmblocks is embedded in this project, you don't need to download it from somewhere else.
#### For full animation support, please install ``` phyOS-picom ``` fork. Any other picom fork won't work.
#### phyOS-dwm is the oldest master branch of this project. This has been changed to pdwm branch. phyOS-dwm is just modified suckless dwm, with dwmblocks in it. Please note that this dwmblocks uses libconf library, which you can add/remove statusbar blocks with .cfg files. Also more than 10 statusbar blocks available for phyOS users. However, all of these can be installed on base arch linux too. Statusbar configuration can be made easily with ``` pOS-make-bar ``` script.
#### Settings button on top left (blue one) will open up a terminal application, which you can choose powermenu themes - colorschemes, and animation options from there. It also has some extra scripts in it to make your statusbar, choose sddm & grub themes.
### Gifs

![alt text](https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/g1.gif)
![alt text](https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/g2.gif)

### Screenshots
(Alt + Tab to switch windows)
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s1.png">
(Hide and restore windows from bottom dock (Check keys for how to do this))
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s2.png">
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s3.png">
(catppuccin & tokyo night theme)
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s4.png">
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s5.png">
(Power menu 'right one is to renew dwm without restart')
<img src="https://github.com/FT-Labs/phyOS-dwm/blob/screenshots/screenshots/s6.png">
#### Why the change? What is pdwm?
Originally, dwm configuration options are compiled into a single binary. Therefore, to be able to change any attribute you need to edit configuration file and recompile it into dwm again. With pdwm, this changes. Since dwm is supposed to be minimalistic and performant, simply putting a configuration library to handle these options doesn't make sense. It will increase SLOC a lot. To overcome this issue, another simple method has been made:
All of the configuration variables in dwm (nearly everything, except some edge cases) have been marked as extern variables. In ``` pdwm ``` folder, you can see all the configuration options. These options are made a shared library (.so). With this flexibility, and minor lines of code, at the execution stage of dwm, all of the variables are being loaded into dwm from an outside source, which is the shared library. This way, by just compiling the variables and renewing dwm, all options have been renewed. Without even using ``` sudo ```.
Note that from now on, mostly pdwm will get updated. However, the older fork, phyOS-dwm is still available on master branch. This is much of a choice now, choose whatever you prefer.
The tool to configure dwm is a python program, which is called ``` pdwmc ```. It is the main control center of pdwm.
Link: https://github.com/FT-Labs/pdwmc
#### pdwm Usage
Your local configuration (`libdwm-conf.so`) lives in `~/.config/phyos/pdwm`; the fallback library is in /usr/lib.
You don't need to put that folder on `LD_LIBRARY_PATH` any more: pdwm starts with the system library, re-executes
itself with your folder first on the library path, and takes the folder off again before it starts any program,
so no other program can load a `.so` from there (see `libpath.h`).
As said before pdwm is a simple python program. It both has support for changing/printing any configuration options from terminal, or via QT app. Now lets get on with options.
```
usage: pdwmc [-h] [-w] [-b] [-g] [-s {appearance,buttons,keys,rules}]
            [-c {appr,font,button,key,rule}] [-a {font,button,key,rule}]
            [-d {font,button,key,rule}] [-q]

options:
  -h, --help            show this help message and exit
  -w, --write           Write current dwm configuration to edit [Use this before to
                        edit dwm configuration] or reset your changes
  -b, --build           Save changes to dwm
  -g, --get             Get default dwm settings (overrides current) to use pdwm,
                        also runs -w flag
  -s {appearance,buttons,keys,rules}, --show {appearance,buttons,keys,rules}
  -c {appr,font,button,key,rule}, --change {appr,font,button,key,rule}
                        Choose and change attribute
  -a {font,button,key,rule}, --add {font,button,key,rule}
                        Add new attribute
  -d {font,button,key,rule}, --delete {font,button,key,rule}
                        Delete an attribute
  -q, --qt              Run pdwm as a QT application
  ```
  If you prefer a gui application, just run ``` pdwmc -q ```. It is a simple and editable QT app, also catches your keypresses, which will save you some time from learning keysym's from internet. If key is not detected, simply find it from google and edit the key.
### pdwmc screenshots
<img src="https://github.com/FT-Labs/phyOS-iso/blob/images/pdwmc/pdwmc-1.png">
<img src="https://github.com/FT-Labs/phyOS-iso/blob/images/pdwmc/pdwmc-2.png">
<img src="https://github.com/FT-Labs/phyOS-iso/blob/images/pdwmc/pdwmc-3.png">
<img src="https://github.com/FT-Labs/phyOS-iso/blob/images/pdwmc/pdwmc-4.png">
<img src="https://github.com/FT-Labs/phyOS-iso/blob/images/pdwmc/pdwmc-5.png">

### To be able to install these, please follow the steps below. Also if interested, you can download iso image to a vm, build it then update to system to be able to try.
#### These explanations are only for arch linux based distributions (any pacman using distro is okay). There are important dependencies, which I could not find all packages to fit all distributions. Later on a debian package version may come too.

Append package repo end of your `/etc/pacman.conf` :

    [phyOS-repo]
    SigLevel = Required DatabaseOptional
    Server = https://FT-Labs.github.io/$repo/$arch

After adding the repo, install keyring first:

    sudo pacman-key --recv-key 964FD85861C858D7
    sudo pacman-key --lsign-key 964FD85861C858D7
    sudo pacman -Syy phyOS-keyring
    sudo pacman-key --init
    sudo pacman-key --populate phyOS
Now install necessary packages (This will install most of the phyOS packages, if you which packages to choose simply install them, this is a general guide):
``` sudo pacman -Syy ```
``` curl https://raw.githubusercontent.com/FT-Labs/phyOS-Aug-22/master/packages.x86_64 | sed -e '/\#/d' | tr -s "\n" | xargs sudo pacman -S --noconfirm ```
After the installation, please reboot your computer. Now you will need dotfiles, please move your current dots to somewhere else if they are important.
Run: ``` phyup dots --force ``` to get latest dotfiles. This is required to set your .xinitrc, .xprofile and picom options etc. correctly. Anyway, if you want you can just check dotfiles repo and choose whatever is required from there.
pdwm Packages: pdwm pdwmc
phyOS-dwm (classic compiled dwm) packages: phyOS-dwm

#### Running:
Simply run startx from tty, or use a display manager. Desktop file is automatically made and installed.

#### IPC socket and pdwm-msg
pdwm listens on `$XDG_RUNTIME_DIR/pdwm.sock` (or `$PDWM_SOCKET` if set) and exports `PDWM_SOCKET` to
the programs it starts. The socket is mode 0600 and only accepts connections from your own user. Each
request is one JSON object per line; each answer is one line, `{"ok":true,...}` or
`{"ok":false,"error":"..."}`. Tags are numbered from 1 (`"tag"`) or given as a bit mask (`"tags"`).

| Request | Answer / effect |
| --- | --- |
| `{"cmd":"ping"}` | version |
| `{"cmd":"list_clients"}` | `clients`: window, class, instance, title, tags, monitor, floating, focused, visible, hidden, fullscreen, sticky, urgent, pid |
| `{"cmd":"list_monitors"}` | `monitors`: num, geometry, tags in view, occupied and urgent tags, selected, showbar, focused window, layout; also `tagnames` and `layouts` |
| `{"cmd":"focus","window":N}` | shows the window's tag if needed, then focuses it |
| `{"cmd":"view","tag":3}` | view a tag (`"monitor":M` optional) |
| `{"cmd":"toggleview","tag":3}` | add or remove a tag from the view |
| `{"cmd":"movetag","tag":2}` | move a window to a tag (`"window":N`, default the focused one; `"monitor":M` sends it to that monitor first) |
| `{"cmd":"toggletag","tag":2}` | add or remove a tag on a window |
| `{"cmd":"killclient"}` | asks the window to close (`"window":N`; `"force":true` kills a window that can't be asked) |
| `{"cmd":"spawn","command":"st -e htop"}` | runs a command with `/bin/sh -c` |
| `{"cmd":"place","class":"firefox","tag":2}` | the next new window that matches opens on tag 2 (`"instance"`, `"title"` (substring), `"monitor"`, `"floating"`, `"timeout"` seconds, default 60). Class and instance match exactly. Answers `id` |
| `{"cmd":"unplace","id":N}` | drops a waiting placement (no `id`: all of them) |
| `{"cmd":"list_places"}` | `places` still waiting |
| `{"cmd":"setlayout","layout":2}` | picks a layout by its index in `layouts` (`"monitor":M` optional) |
| `{"cmd":"cyclelayout","step":1}` | next (or `-1` previous) layout |
| `{"cmd":"shiftview","step":1}` | view the next (or `-1` previous) tag that has windows |
| `{"cmd":"togglebar"}` | shows or hides the bar (an external bar too) |
| `{"cmd":"togglefloating"}` | floats or tiles the focused window (or `"window":N`, focused first) |
| `{"cmd":"togglefullscreen"}` | fullscreen on or off for the focused window (or `"window":N`) |
| `{"cmd":"zoom"}` | swaps the focused window with the master (or `"window":N`) |
| `{"cmd":"focusstack","step":1}` | focuses the next (or `-1` previous) window in the stack |
| `{"cmd":"layoutmenu"}` | opens the layout menu |
| `{"cmd":"subscribe"}` | keeps the connection open and sends `focus`, `manage`, `unmanage`, `title`, `view` and `monitor` events. `monitor` carries a `list_monitors` entry whenever tags, occupied/urgent tags, layout, showbar, focused window or the selected monitor change |

```sh
pdwm-msg list_clients | jq .
pdwm-msg focus window=0x1c00003
pdwm-msg view tag=3
pdwm-msg subscribe
pdwm-msg -j '{"cmd":"movetag","tag":5}'
```
`make test` runs the socket, parser, placement and pdwm-layout tests without an X server.

#### External bars: pdwmbar
pdwm handles dock windows (`_NET_WM_WINDOW_TYPE_DOCK`): it does not tile them, keeps them above,
and reserves the top space their `_NET_WM_STRUT_PARTIAL` (or `_NET_WM_STRUT`) asks for on each
monitor they cover. While a monitor has a dock, pdwm hides its built-in bar there. If the dock goes
away (the bar crashed or was closed), the built-in bar comes back. `togglebar` moves the docks of
that monitor out of sight and gives their space to the windows. Only top bars reserve space. A dock
may also take the system tray (pdwmbar does): pdwm lets the tray icons go to it and takes them
back when the last dock is gone.

[pdwmbar](https://github.com/r0-zero/pdwmbar) is the GTK4 bar made for this. When `pdwmbar` is in
`$PATH`, pdwm starts it instead of `dwmblocks` and sets `STATUSBAR=pdwmbar`, so scripts that run
`pkill -RTMIN+N "${STATUSBAR:-dwmblocks}"` refresh pdwmbar's blocks. The volume keys in the
default `keys` file do the same; if you have your own `~/.config/phyos/pdwm/keys`, change
`kill -44 $(pidof dwmblocks)` there to `pkill -RTMIN+10 -x "${STATUSBAR:-dwmblocks}"`.

#### Workspace profiles: pdwm-layout
`pdwm-layout` saves which program is open on which tag and brings it back: windows that are already
open move to their tags, and missing programs start straight on their tag (through `place`, so they
don't open on the current tag first).

```sh
pdwm-layout save work          # ~/.config/phyos/pdwm/layouts/work.layout
pdwm-layout restore work       # -n shows what it would do, --no-start only moves open windows
pdwm-layout list               # * marks the login profile
pdwm-layout show work
pdwm-layout delete work
pdwm-layout rename work office  # keeps it the login profile if it was
pdwm-layout autostart work     # pdwm restores "work" when it starts (off: none)
```

A profile is plain text that you can edit. Tags are numbers from 1 (`tags = 2,3` for two tags);
`title =` (a substring of the title the window has when it opens) tells two windows of one class
apart. The command comes from the window's process when you
save. Restore moves the windows that are open and starts every saved window that is not: a program
with several windows (a browser) is started once, and when its windows have come up it is started
again for each window it did not bring back itself. A window whose process is unknown gets an empty
command and is only moved when it is open. A program that a terminal swallowed (you started it from
the terminal) is saved with its own command, not the terminal's, and so is a Chromium or Electron
program (Claude Desktop) that rewrote its process title.

```ini
[view]
monitor = 0
tags = 1

[window]
class = firefox
instance = Navigator
tags = 2
monitor = 0
floating = false
command = firefox
```

The login profile is `autostart = <name>` in `~/.config/phyos/pdwm/layouts.conf`. pdwm runs
`pdwm-layout login` once when it starts, not when it restarts itself.

### NOTE: <kbd>Caps Lock</kbd> == <kbd>Win</kbd>
### NOTE: <kbd>Caps Lock</kbd> is also equal to <kbd>ESC</kbd> in terminal (vim etc..)

## Program Keys (man dwm will work too, or try keys sheet):

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Win</kbd> + <kbd>q</kbd>          | Quit focused
 <kbd>Win</kbd> + <kbd>Return</kbd>          | Terminal(st)
 <kbd>Win</kbd> + <kbd>ESC</kbd>   | Power menu
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>Return</kbd>  | Scratchpad (Terminal) [Press again to toggle]
 <kbd>Win</kbd> + <kbd>w</kbd>   | $BROWSER(default ungoogled chromium)
 <kbd>Win</kbd> + <kbd>r</kbd>   | File Browser (lf)
 <kbd>Win</kbd> + <kbd>a</kbd>   | Execute Applications (rofi)
 <kbd>Win</kbd> + <kbd>b</kbd>   | Toggle status bar (hide)
 <kbd>Win</kbd> + <kbd>d</kbd>   | Jump to directory with terminal (check 'bm' script to add bookmarks)
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>a</kbd>   | Execute Any Runnable (dmenu)
 <kbd>Win</kbd> + <kbd>p</kbd>   | passmenu (pass password manager)
 <kbd>Alt</kbd> + <kbd>p</kbd>   | stress test and monitor (s-tui)
 <kbd>Win</kbd> + <kbd>F4</kbd>   | pulsemixer (audio input)
 <kbd>Win</kbd> + <kbd>F5</kbd>   | set multiple monitors and choose refresh rate
 <kbd>Win</kbd> + <kbd>F9</kbd>   | mount drive
 <kbd>Win</kbd> + <kbd>F10</kbd>   | unmount drive
 <kbd>Win</kbd> + <kbd>F11</kbd>   | Camera
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>s</kbd>  | Screenshot (choose area or screen)
 <kbd>Printscreen</kbd>   | Screenshot fullscreen
 <kbd>Shift</kbd> + <kbd>Printscreen</kbd>   | Screenshot (choose area or screen)
 <kbd>Win</kbd> + <kbd>\`</kbd>   | Choose emoji and copy

</div>
<div>

## Terminal keybinds

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>j</kbd>     | Decrease font size (zoom -)
 <kbd>Alt</kbd> + <kbd>Shift</kbd> + <kbd>k</kbd>     | Increase font size (zoom +)
 <kbd>Alt</kbd> + <kbd>o</kbd>      | Copy output of command
 <kbd>Alt</kbd> + <kbd>;</kbd>      | Cycle fonts

</div>
<div>


## Window Movement

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Win</kbd> + <kbd>Tab</kbd>          | Choose window from current desktop
 <kbd>Alt</kbd> + <kbd>Tab</kbd>          | Choose any window and focus
 <kbd>Win</kbd> + <kbd>j</kbd>          | Focus next
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>j</kbd>          | Move focused to next
 <kbd>Win</kbd> + <kbd>k</kbd>          | Focus previous
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>k</kbd>          | Move focused to previous
 <kbd>Win</kbd> + <kbd>l</kbd>          | Resize master +
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>h</kbd>          | Next Tag
 <kbd>Win</kbd> + <kbd>h</kbd>          | Resize master -
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>h</kbd>          | Previous Tag
 <kbd>Win</kbd> + <kbd>s</kbd>          | Sticky window toggle (show window in all tags)
 <kbd>Win</kbd> + <kbd>f</kbd>          | Fullscreen (toggle)
 <kbd>Win</kbd> + <kbd>g</kbd>          | Toggle gaps
 <kbd>Win</kbd> + <kbd>x</kbd>          | Decrease gaps
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>x</kbd>          | Increase gaps
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>g</kbd>          | Set default gaps
 <kbd>Win</kbd> + <kbd>m</kbd>          | Increase master (just try it to understand)
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>m</kbd>          | Decrease master (just try it to understand)
 <kbd>Win</kbd> + <kbd>Space</kbd>          | Set focused as master
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>Space</kbd>          | Toggle floating window

</div>
<div>


## Layouts

### You can Right Click <kbd>RMB</kbd> on ' []= ' in status bar to choose layout with mouse

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Alt</kbd> + <kbd>1</kbd>          | Tiling (Default)
 <kbd>Alt</kbd> + <kbd>2</kbd>          | Backstack
 <kbd>Alt</kbd> + <kbd>3</kbd>          | Monocle (windows top of each)
 <kbd>Alt</kbd> + <kbd>4</kbd>          | Deck layout
 <kbd>Alt</kbd> + <kbd>5</kbd>          | Spiral
 <kbd>Alt</kbd> + <kbd>6</kbd>          | Dwindle
 <kbd>Alt</kbd> + <kbd>7</kbd>          | Centered master
 <kbd>Alt</kbd> + <kbd>8</kbd>          | Centered floating master
 <kbd>Alt</kbd> + <kbd>9</kbd>          | Floating (windows 10 style)
 <kbd>Win</kbd> + <kbd>Right</kbd>          | Cycle layout next
 <kbd>Win</kbd> + <kbd>Left</kbd>          | Cycle layout previous

</div>
<div>


## Tag operations

### You can Left Click <kbd>LMB</kbd> on 1-9 in status bar to focus tag
### You can Right Click <kbd>RMB</kbd> on 1-9 in status bar to select multiple tags

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Win</kbd> + <kbd>1</kbd> .. <kbd>9</kbd>          | Go to tag **number**
 <kbd>Win</kbd> + <kbd>WheelUp</kbd>           | Go to next tag
 <kbd>Win</kbd> + <kbd>WheelDown</kbd>           | Go to previous tag
 <kbd>Win</kbd> + <kbd>Shift</kbd> + <kbd>1</kbd> .. <kbd>9</kbd>          | Send focused window to tag **number**

</div>
<div>


## Utility keys

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>Sound Up</kbd>        | Increase sound
 <kbd>Sound Down</kbd>        | Decrease sound
 <kbd>Brightness Down</kbd>        | Decrease brightness
 <kbd>Brightness Up</kbd>        | Increase brightness
 <kbd>fn</kbd> + <kbd>TouchpadToggle</kbd> | Toggle touchpad
 <kbd>fn</kbd> + <kbd>Kbd Backlight Up</kbd> | Increase keyboard backlight
 <kbd>fn</kbd> + <kbd>Kbd Backlight Down</kbd> | Decrease keyboard backlight

</div>
<div>

## Mouse actions

<div align="center">

Key Combination | Action
----------------- | ----------
 <kbd>RMB</kbd>                      | Open Dropdown Menu (On Root Window)
 <kbd>Win</kbd> + <kbd>RMB</kbd>     | Open Dropdown Menu (On Any Client)
 <kbd>Win</kbd> + <kbd>LMB</kbd>     | Move window with mouse (sets window to floating mode)
 <kbd>Win</kbd> + <kbd>MMB</kbd>     | Resize window with mouse (sets window to floating mode)
 <kbd>Alt</kbd> + <kbd>LMB</kbd> | Hide focused window (iconic state, restore it from dock)
 <kbd>Alt</kbd> + <kbd>RMB</kbd> | Toggle dock

</div>
<div>
