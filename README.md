# Lamella

A small, fast 64-bit OS written from scratch: boot loader, kernel, shell and commands.
It runs unmodified Linux programs and Windows console programs (.exe).

## Install

Start the computer from `lamella-<version>.iso` ([Releases](https://github.com/arrow-program/lamella/releases)). You can try Lamella without touching the disk.
To install it, type `install` and choose what to include (desktop, fonts, Windows support, BusyBox, apt).

- **Everything on the first IDE disk is erased** (if Lamella is already there, `/home` can be kept). Do not use a computer that holds important data. Try it in a virtual machine first.
- You need: a 64-bit PC or virtual machine that starts with BIOS, 64 MB of memory, and an IDE disk of 65 MB or more. UEFI-only PCs and SATA / NVMe disks are not supported yet.
- In VirtualBox, choose the type Other/Unknown (64-bit), turn EFI off, and connect the disk to an IDE controller. If you want to use `apt`, make a dynamic disk of 4 GB or more.
  Set the graphics controller to VMSVGA and the video memory to 32 MB. With VBoxVGA and VBoxSVGA, the window shows at most 50 pictures a second.
- The ISO is also made to start when written directly to a USB stick (checked in QEMU, not on a real PC).

The rest of this page is about building and running Lamella from source.

## How to use it

| Task | How |
|---|---|
| Start | Double-click `start.bat` |
| Update | Put `lamella.upd` on a USB stick and plug it in (see Updates below) |
| Replace the system of the VirtualBox VM from Windows | `poweroff` the VM, then run `vbox-update.bat` (your changed files are kept) |
| Start in VirtualBox | Double-click `vbox.bat` (the first time, it creates a VM called Lamella) |
| Shut down | Type `poweroff`. Changed files are saved to the disk within a few seconds anyway, but this also saves the last few seconds for sure |
| Open the desktop | `desktop` (`desktop 1280x800` to choose a size). The logo at the bottom left → Back to console returns to the text screen |
| Choose what opens at the start | `startup desktop` or `startup shell`, or the Startup page of Settings. Press Esc on the start screen to get a shell just once |
| List the commands | `help` |
| See the logo and a summary of the computer | `fetch` |
| Try a Linux program | `busybox vi memo.txt` (if you built with BusyBox) |
| Try a Windows program | `/windows/hello.exe` |
| Add your own .exe | Put C / C++ source in `win/samples/` and run `python build.py` |
| Change the keyboard layout | `keymap us` or `keymap jp` (Japanese by default), or the Keyboard page of Settings. The keyboard on the screen of an iPhone is a US one |
| Change the resolution | On VirtualBox and virtio-gpu it follows the size of the window, and the size is remembered. By hand: `display 1024x768`. To fit the window again: `display auto`, or the list on the Display page of Settings (Fit the window). Restart to return to the text screen |
| Change how smooth it is | Frames per second on the Display page of Settings (60 / 120 / 144 / 240 / Max, 240 by default). Test, or `fps`, shows the real number. With Advanced on, it can be shown in the taskbar |
| Make an ISO for installing | `python build.py --iso` (`build/lamella-<version>.iso`) |
| Make the disk larger (for `apt`) | `python build.py --disk=4096` (in MB, only takes up what is really used) |
| Build again | `python build.py` (your changed files are kept, `--clean` starts fresh) |

You need: Windows, Python 3 and MinGW-w64 gcc (`C:/msys64/mingw64` from MSYS2; if it is somewhere else, set the environment variable `MINGW` to its bin folder).
To run it you need QEMU (installed as usual, or placed in `tools/qemu/`) or VirtualBox. Run `python build.py` first.

## Start screen

The start is shown as a tree of steps with numbers, times and bars. A big step closes to one line when it is done.

- Colors show what is running: pink is the BIOS, blue the boot loader, purple the kernel, teal the programs, and yellow whatever is running right now
- If nothing moves for 10 seconds, it shows the step, the reason, the name of the function and a QR code. The numbers are explained in [BOOT.md](BOOT.md)
- If the last start did not finish, the next one tells you where it stopped
- `startup log` shows the record of the last start, and `startup hold on` keeps the start screen for 3 seconds

## Saving files

Files are saved to the disk by themselves, wherever they are (about 3 seconds after you stop changing them, or every 10 seconds when busy).
If the power goes out, you get back the state of the last save. To save right now, type `sync`.

| Action | How |
|---|---|
| See the free space and the state of saving | `disk`, `df`, or the Storage page of Settings |
| See which system files you changed | `disk changes` |
| Undo changes to system files (`/home` is kept) | `disk reset` |
| Start once without your changes (safe start) | `disk safe`. This happens by itself if the start fails twice in a row |

- System files stay read-only as they came. Only your changes are kept, in another place, and laid on top. So you can always go back.
- Files are read from the disk only as far as they are used, and are given back when memory runs low.
- The `/home` of 0.3 and older moves to the new format once the first start after the update has finished. If you go back to 0.3, its own `/home` is still there.
- On the PC side, `python tools/lamfs.py` checks a disk and takes files out of it.

## Packages (apt)

`apt` installs the real packages of Debian 13 (trixie), unmodified. `apt` and `dpkg` themselves are written from scratch.

```
apt update               get the lists (once at first, and when you want newer ones)
apt install nano git     install, together with everything they need
```

| Action | How |
|---|---|
| Search / read the description | `apt search WORD` / `apt show NAME` |
| Upgrade everything you installed | `apt update`, then `apt upgrade` |
| Remove / clean up what is no longer needed | `apt remove NAME` / `apt autoremove` (`apt purge` also deletes the settings) |
| List what is installed | `apt list` |
| Delete downloaded files to free space | `apt clean` |
| Install a .deb you have | `apt install ./NAME.deb` |

- Checked and working: `nano` `vim-tiny` `htop` `tmux` `bash` `git` `python3` `curl` `tcc` `sqlite3` `jq` `file`. Not everything works. If a program needs a system call that is missing, its number appears in `/proc/missing`.
- Does not work: programs with windows (X11 / Wayland), services (systemd), anything that waits for connections from outside.
- The lists are checked against the signature of Debian, and the packages against the hashes in the lists. If something does not match, nothing is changed. Lists that have expired or are older than before are refused too.
- If the power goes out while installing, type the same `apt install` again and everything is completed.
- Documentation, man pages and translations are left out. To keep them, first type `touch /etc/apt/keep-docs`.
- What you install is kept on the disk as changed files. `disk reset` removes installed packages too.
- Space: the disk from `python build.py` has only 32 MB free, so add `--disk=4096` to make it larger. A VM made by `vbox.bat` can grow to 8 GB (an existing one grows with `vbox-update.bat`).
- Where to download from is in `/etc/apt/sources.list`, and the trusted keys are in `/etc/apt/debian.keys` (made by `python tools/debkeys.py`).

## Desktop

![Desktop](screenshot.png)

No X11 and no Wayland. Everything from the display server to the apps is written from scratch.

| Action | How |
|---|---|
| Move or resize a window | Drag the title bar (or hold Alt and drag anywhere) / drag an edge |
| Maximize, or fill the left or right half | Double-click the title bar, or drag it to the top, left or right edge of the screen. Win + ↑ ← →, and Win + ↓ to restore |
| Switch / close | Alt + Tab / Alt + F4 |
| Menu | The logo at the bottom left, or the Win key. A right click on an empty place works too |
| Open quickly | Win + E (Files), Win + R (Terminal), Win + I (Settings), Win + D (hide everything) |
| Scroll back in the terminal | Mouse wheel or Shift + PageUp |
| Look of the text | The Appearance page of Settings: Dots (the lightest) / Smooth / ClearType (uses the red, green and blue parts of an LCD). Turn on Advanced to see it |
| Colors | The Appearance page of Settings: Blue (the default) / Teal |
| Make it easier to see | The Accessibility page of Settings: High contrast (bright text on black), Large pointer (twice the size) |

Choose a page from the list on the left of Settings (Display, Appearance, Accessibility, Keyboard, Network, Storage, Update, About).
Turn on Advanced at the bottom left to see the detailed settings. You can also open a page directly, for example `settings update`.
Settings works with the keyboard alone. Move with Tab and the arrow keys (→ into the page, ← back to the list) and choose with Enter or Space.

- To change an icon, put a PNG (square, transparent background, 64x64 or larger) in `assets/icons/` and run `python build.py`.
  The names are `files` `terminal` `settings` `document` `app` `console` `restart` `power` `logo`. Icons that are missing are drawn by Lamella.
- Colors live only in the table `themes` in [user/gui.c](user/gui.c). The names of the roles (`acc` = main color, `on` = text on it, and so on) are in `user/gui.h`.
  After changing them, run `python tests/theme.py` to check that text is readable (contrast of 4.5 or more).
- `python build.py --no-desktop` builds without the desktop, and `--no-fonts` without the fonts (dot text only).
- The fonts hold only the needed characters from Noto Sans JP and DejaVu Sans Mono. Their licenses are in `assets/fonts/`.

## Updates

With a network connection, just type `update`, or use Update → Check online in Settings. It downloads directly from GitHub Releases.
To update from a USB stick:

1. Put `lamella.upd` (from Releases, `LAMELLA.UPD` inside the ISO, or your own `build/lamella.upd`) in the top folder of a USB stick (FAT32 or exFAT).
2. Plug it into a running Lamella. The desktop opens the update window. On the text screen, type `update`.
3. Restart when it is done.

There are two places for the system, and an update is written to the one that is not running. If the power goes out halfway, the current version still works.
If the new version does not start completely, the next start goes back to the old version by itself.

| Action | How |
|---|---|
| See this version and the other one | `update --status` |
| Go back to the old version | `update --rollback`, then `reboot` |
| Start the other version just once | Hold Shift during the start |

- In a virtual machine, connect `build/usb-update.img` (made by `python tools/usbimg.py`) as a USB disk. You can also connect `lamella.upd` as a second IDE disk.
- Released files are signed (Ed25519). From the internet, only files with the right signature are installed. For a USB stick, Lamella tells you when a file has no signature and asks first.
- Lamella does not check that the server is the real one (it does not look at TLS certificates). A fake server still cannot get anything in, because the signature would not match.
- It goes online only when you run `update` or choose Check online. It never does so by itself.
- To release your own version: make a key with `python tools/sign.py keygen KEYFILE`, put the public key and the download address in `rootfs/etc/update.conf`, build, and sign with `python tools/sign.py sign KEYFILE build/lamella.upd` (if the environment variable `LAMELLA_KEY` names the key file, the build signs everything by itself, including the contents of the ISO). Never give the key file to anyone.
- The version number is in `VERSION`, and the text shown in the update window is in `NEWS`.

## Network

![The app that shows your traffic](network.png)

Lamella gets an address by itself at the start (DHCP). It supports Intel e1000 cards, virtio-net and Realtek RTL8139. Wireless LAN is not supported.

| Action | How |
|---|---|
| See the state | `net` |
| Test the connection | `ping github.com` |
| Set the address yourself | `net static 192.168.1.20 255.255.255.0 192.168.1.1 192.168.1.1` (a restart returns to automatic) |
| Disconnect / connect again | `net off` / `net dhcp` |
| Watch your traffic | Network in the menu |

- Linux programs can use the network too (`wget` of BusyBox, for example). IPv4 only: TCP, UDP and ICMP.
- **Connections from outside are not accepted.** Lamella cannot listen, so it only sends back a refusal.
- The Network app sees only the other side, the size and the direction. It never records the contents.

## How it works

```
      Windows .exe          Linux ELF      Own shell and commands
           |                    |                    |
winrun (translates Win32)       |                    |
           +--------------------+--------------------+
             Linux x86-64 compatible system calls
   Lamella kernel (memory / processes / files / terminal)
```

| Place | What it is |
|---|---|
| `boot/` | Boot loader for BIOS (2 stages). Decides which of the two systems to use |
| `kernel/mm.c` | Physical memory, paging, copy on write |
| `kernel/proc.c` | Scheduler, fork / exec / wait, signals, threads |
| `kernel/fs.c` | File tree in memory, `/proc`, pipes |
| `kernel/disk.c` | Saving to the disk, and reading only what is used |
| `kernel/unix.c` `kernel/event.c` | Connections inside the machine (AF_UNIX), and epoll, eventfd, timerfd |
| `kernel/gfx.c` | Graphics cards (VGA text, bochs-display, virtio-gpu) and drawing only what changed |
| `kernel/vt.c` | Contents of the text screen (the desktop terminal uses the same code) |
| `kernel/input.c` | `/dev/input` (keyboard and mouse) |
| `kernel/splash.c` | Start screen, record of the steps, diagnosis when stuck, QR code |
| `kernel/dev.c` | Terminals, virtual terminals, serial, keyboard (JIS / US), disks |
| `kernel/usb.c` | USB 3 controller (xHCI) and USB sticks |
| `kernel/update.c` | The two places for the system, and the boot record |
| `kernel/nic.c` | Network cards (e1000, virtio-net, RTL8139) |
| `kernel/net.c` | ARP, IPv4, ICMP, UDP, TCP, DHCP and sockets |
| `kernel/rand.c` | Random numbers (ChaCha20) |
| `kernel/syscall.c` | System calls with the same numbers as Linux |
| `user/` | init, the shell `sh`, and `kbox`, which holds all commands |
| `user/desktop.c` | Display server and window manager |
| `user/gui.c` `user/font.c` | Talking to apps, widgets, drawing TrueType |
| `user/apps.c` | Terminal, Files |
| `user/settings.c` | Settings and update windows |
| `user/upd.c` | Finds an update file on FAT / exFAT and installs it |
| `user/crypto.c` `user/tls.c` | Cryptography and TLS 1.3 |
| `user/net.c` | Name lookup, HTTP, updates from the internet, `net`, `ping` |
| `user/apt.c` `user/index.c` `user/solve.c` | `apt` and `dpkg`: installing and removing, lists, working out dependencies |
| `user/unpack.c` `user/pgp.c` | Unpacking gzip, xz and tar, checking OpenPGP signatures |
| `user/traffic.c` | The app that shows your traffic |
| `user/fps.c` | The app that measures smoothness |
| `win/winrun.c` | Loading .exe / .dll, and the Windows API |
| `win/seh.h` | Windows exception handling (throw / catch of C++) |

## Tests

```
python build.py --test && python tests/run.py     # compatibility and load
python tests/boot.py                              # start screen, and diagnosis of steps that hang or crash (needs Pillow and qrcode)
python tests/persist.py                           # saving, keyboard, editor
python tests/disk.py                              # disk: power loss, random operations, full disk, moving from 0.3
python tests/usb.py                               # USB keyboards, mice and tablets
python tests/cards.py                             # the same picture on every graphics card
python tests/ide.py                               # disks and CDs in every place
python tests/utm.py                               # every graphics card
python tests/vbox.py                              # start, screen and saving in VirtualBox
python tests/resize.py                            # following the size of the window
python tests/desktop.py                           # desktop: actions, settings, text, random actions
python tests/update.py                            # updates: power loss, versions that hang, damaged files, USB formats
python tests/updategui.py                         # update window, and USB in VirtualBox
python tests/iso.py                               # the ISO for installing (run python build.py --iso first)
python tests/crypto.py                            # cryptography against official examples and another implementation (needs cryptography)
python tests/net.py                               # network: bad lines, random packets, DHCP
python tests/netupd.py                            # updates from the internet: cut off, tampered, wrong key (needs openssl)
python tests/apt.py                               # apt: install, upgrade, remove, tampering, power loss, full disk (uses its own sample packages, never the internet)
python tests/aptparts.py                          # unpacking and signatures against other implementations in Python
python tests/vttest.py                            # terminal commands against a model terminal
python tests/traffic.py                           # the app that shows your traffic
python tests/fps.py                               # smoothness: exact short waits, pictures per second, no drawing while quiet
python tests/theme.py                             # color rules (contrast, no colors written in the code)
python tests/vboxdesk.py                          # desktop and mouse in VirtualBox
```

.exe / .dll files in `extra/` go into the image only with `--test`.
The Windows tests that use `/extra/` need `zstd.exe` `as.exe` `ld.exe` and their DLLs from MSYS2, `libkernel32.a`, and `a.s`.

The plan, and the order of work, is in [ROADMAP.md](ROADMAP.md).

## What it cannot do yet

- SATA / NVMe and other disks (it starts, but cannot save files; use IDE)
- Starting with UEFI
- USB devices other than sticks, keyboards, mice, hubs and the tablet of QEMU. Hubs work on USB 1.1 only. If there are several USB 3 controllers, only the first one with something connected is used
- UTM: choose the architecture x86_64 (i386 does not work) and turn UEFI off. To install, choose the system "Standard PC (i440FX)", because the disks of the standard Q35 are SATA.
- Accepting connections from outside (servers), IPv6, wireless LAN, sound, and Windows / Linux programs that open windows (console programs run in the desktop terminal)
- 32-bit programs, .NET programs, and programs that use a Windows API that is not there yet (the name of the function is shown and the program ends)
- Typing Japanese, and showing it in the terminal or on the text screen (it becomes `?`). Files and other windows can show it, up to JIS level 1 kanji
- Copying, moving, deleting and renaming in Files (use `cp` `mv` `rm` in the terminal)
- User permissions (you are always root), more than one CPU, more than 4 GB of memory
- Not checked on a real PC (only in QEMU, BIOS start only, no UEFI)

## What is not included

These were made by other people, so they are not in this repository. Lamella builds and starts without them.

- `tools/qemu/` : QEMU itself
- `tools/busybox/bin/busybox.static` : BusyBox (GPLv2), used to check Linux compatibility. If it is there, it goes into `/linux/busybox`
- `extra/` : programs from MSYS2, used to test Windows compatibility

The fonts in `assets/fonts/` keep their original licenses (`assets/fonts/README.txt`).

## License

MIT ([LICENSE](LICENSE)). Only the fonts in `assets/fonts/` keep their own licenses (SIL OFL 1.1 and the DejaVu license).
