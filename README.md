# Fanview

![Fanview showing a laptop's fans and temperatures, with the curve and the last minutes of the heatsinks](docs/screenshot.png)

Fanview shows how fast the fans of your computers turn and why, and sets when they speed up. It works on this computer and on the Linux computers of your tailnet. The fans themselves are run by [t2fanrd](https://github.com/allenanswerzq/T2FanRD), which goes on with your settings when Fanview is closed.

## Use it

Open Fanview from the app launcher (Super + Space). The list has the fans and the temperatures they follow. Pick one to see what it does now and to change it:

- A fan has an idle speed and a top speed. Drag either end of the slider. The fans of an NVIDIA graphics card also have an automatic idle speed, at the left end, where the card runs them itself and can stop them while it's cool. The lowest speed that can be set is usually 30%.
- A temperature has a curve, which says how fast its fans turn at each temperature. The line across it is where the temperature is now. Drag the yellow point to where the fans start to speed up, the red one to where they reach full speed, and the one between them to bend the curve: the lower it is, the longer the fans stay quiet.

Below the curve are two more settings. "Average over" is how many seconds of heat count, so a longer time lets short bursts pass. "Slow down after" is how far the temperature must fall before the fans slow down again.

A change works at once and is saved in t2fanrd's config file on that computer, `~/.config/t2fanrd/config.toml`, whose comments stay. You can also edit that file by hand, and Fanview follows. Putting a range or a curve back brings what the file said when t2fanrd started or when you last edited it by hand. The full speed switch holds every fan at its top speed until you turn it off or t2fanrd restarts.

"Using the CPU" names the programs that keep the processor busy right now, which is mostly what makes the fans speed up. The number beside it is how much of the whole processor is in use, and each program has its share of that whole, all its processes together.

With more than one computer, their names are at the top.

| Key | Does |
| --- | --- |
| Up, Down | Pick a fan or a temperature |
| Left, Right | Move the low end of the range |
| Shift + Left, Right | Move the high end |
| Ctrl + Left, Right | Bend the curve |
| A, Shift + A | Average over more or less time |
| S, Shift + S | Slow down after a bigger or smaller drop |
| R | Put the range or the curve back |
| F | Full speed on or off |
| 1 to 9 | Pick a computer |
| ? | Show or hide the shortcuts |
| Q | Quit |

## Set up a computer

Each computer needs t2fanrd 0.6 or later running, with its control socket on in its config file. The socket opens when t2fanrd starts, so restart it after adding this:

```toml
[socket]
group = "wheel"
```

Members of that group can then see and change the fans without a password.

The programs that use the CPU show up with t2fanrd 0.8 or later.

An NVIDIA graphics card shows up once t2fanrd 0.7 or later has it [in its config file](https://github.com/allenanswerzq/T2FanRD#nvidia-graphics-cards).

Fanview reaches another computer with `ssh` and runs `t2fanrd ctl` there, so that computer has to let you in with a key and have `t2fanrd` on its path. It lists the computers `tailscale status` shows online and leaves out those that don't answer.

## Build

On Arch, with `qt6-base qt6-declarative qt6-wayland qt6-svg cmake` installed:

```sh
bin/build
bin/test
cmake --install build --prefix ~/.local
```

The last line puts Fanview in the app launcher for your user.

To try it without touching the fans or the config file, start a second daemon that only computes the speeds, and point Fanview at it:

```sh
t2fanrd --dry-run --socket /tmp/fans.sock
FANVIEW_SOCKET=/tmp/fans.sock fanview
```

## License

MIT.
