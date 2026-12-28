# Lamella

A small, fast 64-bit OS written from scratch: boot loader, kernel, shell and commands.
It runs unmodified Linux programs and Windows console programs (.exe).

## Install

Start the computer from `lamella-<version>.iso` ([Releases](https://github.com/arrow-program/lamella/releases)). You can try Lamella without touching the disk.
The installer opens by itself. It asks for the language, the disk, how you use the computer, what to include, the name and time zone of the computer, and your account.

- **Languages:** English, Japanese, Chinese (simplified) and Korean are on the CD. **More** gets others from the internet (Spanish, French, German and Portuguese so far), signed with the key of Lamella. The installer, the sign in screen and the windows that ask for a password are translated. The rest of the desktop is in English.
- **How you use it:** the desktop at the start, the command line with the desktop ready, or the command line only. The last one leaves the desktop out completely, for very old or slow computers.
- **Text installer:** press Esc and type `install`, or choose it on the first page. With less than about 48 MB of memory, or without graphics, only this one is used. It is in English.

- **Everything on the disk that you choose is erased** (if Lamella is already there, `/home` can be kept). With more than one disk, the installer lists them and never chooses by itself. The other disks are not written to. Still, do not use a computer that holds important data, and try it in a virtual machine first.
- You need: a 64-bit PC or virtual machine with BIOS or UEFI, 64 MB of memory (40 MB is enough for the text installer and the command line. UEFI itself needs more, 128 MB is enough), and an IDE, SATA (AHCI) or NVMe disk of 65 MB or more.
- With UEFI, turn Secure Boot off. If the settings of the firmware offer RAID or RST for the disks, choose AHCI. What is installed starts with both BIOS and UEFI.
- In VirtualBox, choose the type Other/Unknown (64-bit). The disk can be on an IDE, SATA or NVMe controller, with EFI on or off. If you want to use `apt`, make a dynamic disk of 4 GB or more.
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
| Do something as the administrator | `sudo COMMAND` (see Users below) |
| Change the name, the time zone or the language | About page of Settings, or `sudo hostname NAME` |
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

## Users

The installer makes the first user, who is also an administrator. Without a user, everything runs as root, as in 0.6 and older.

| Action | How |
|---|---|
| Add or remove users, sign in by itself | Users page of Settings, or `sudo useradd NAME`, `sudo userdel NAME` |
| Change your password | Users page of Settings, or `passwd` |
| Run one command as root | `sudo COMMAND`. It asks for your own password and remembers it for 5 minutes |
| Sign out | The logo at the bottom left → Sign out, or `exit` on the text screen |
| See who you are, and who owns a file | `id`, `ls -l` |

- Files, devices, processes and sockets are checked against the user, the group and the permission bits, as on Linux. Passwords are kept as salted SHA-512 in `/etc/shadow`, which only root can read.
- The last administrator cannot be removed.
- **The disk is not encrypted.** Whoever can start the computer from a CD can read your files. The safe start (below) also runs as root without a password, because your users are among the changes that it leaves out. Passwords protect users from each other and from programs, not from someone who has the computer in their hands.
- **If you forget the password:** start from the CD and install again with "Keep the files in /home", using the same name. Your files are yours again.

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
- When that is not enough, memory that programs did not use for a while is pressed together and kept in memory. What does not get smaller goes to free places on the disk, encrypted with a key that is gone at power off. This happens by itself and needs no partition. `free` shows it as Swap. It does not make anything faster: it keeps programs from ending when memory runs out. If the disk is full too, the program that uses the most memory is ended, and nothing else.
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
- Programs with windows (made for X11) open on the desktop: see Web browser below. Programs that only know Wayland do not work.
- Does not work: services (systemd), anything that waits for connections from outside.
- The lists are checked against the signature of Debian, and the packages against the hashes in the lists. If something does not match, nothing is changed. Lists that have expired or are older than before are refused too.
- If the power goes out while installing, type the same `apt install` again and everything is completed.
- Documentation, man pages and translations are left out. To keep them, first type `touch /etc/apt/keep-docs`.
- What you install is kept on the disk as changed files. `disk reset` removes installed packages too.
- Space: the disk from `python build.py` has only 32 MB free, so add `--disk=4096` to make it larger. A VM made by `vbox.bat` can grow to 8 GB (an existing one grows with `vbox-update.bat`).
- Where to download from is in `/etc/apt/sources.list`, and the trusted keys are in `/etc/apt/debian.keys` (made by `python tools/debkeys.py`).

## Web browser

The real Chromium runs in a window of the desktop, with tabs, menus, copy and paste.

```
apt update
apt install chromium
```

Then choose Chromium Web Browser from the menu at the bottom left, or type `chromium https://example.com` in the terminal.

- You need: a disk of 4 GB or more (Chromium and what it needs take about 1 GB) and 2 GB of memory, better 3 GB or more. (One page of Wikipedia was also shown with 256 MB, but that leaves no room for more.) In VirtualBox the window opens in about 2 seconds and a page of Wikipedia is there after about 6.
- **The sandbox of Chromium is off** (`--no-sandbox`), because Lamella does not have namespaces yet. If a page attacks a hole in the browser, nothing stops it from reaching your files. Open only sites that you trust, and do not use it for banking.
- There is no sound yet, the pointer is always an arrow, Japanese cannot be typed (but it is shown: a Japanese font is installed together with the browser), and only text can be copied between Chromium and the other apps, no pictures.
- Google Chrome from its .deb should start in the same way (`google-chrome-stable`), but this has not been tested.
- It is too heavy for the iPhone (UTM SE).
- How it works: `x11` ([user/x11.c](user/x11.c)) is a small X11 server written from scratch. It gives every window of such a program a window of Lamella's desktop. Pictures come through shared memory (MIT-SHM), not through the connection. The desktop and its own apps do not use it.

## Desktop

![Desktop](screenshot.png)

Lamella's own desktop, without X11 or Wayland. Everything from the display server to the apps is written from scratch.

| Action | How |
|---|---|
| Move or resize a window | Drag the title bar (or hold Alt and drag anywhere) / drag an edge |
| Maximize, or fill the left or right half | Double-click the title bar, or drag it to the top, left or right edge of the screen. Win + ↑ ← →, and Win + ↓ to restore |
| Switch / close | Alt + Tab / Alt + F4 |
| Menu | The logo at the bottom left, or the Win key. A right click on an empty place works too |
| Copy and paste in the terminal | Select with the mouse (a double-click takes a word), then the right button copies. With nothing selected it pastes. Or Ctrl + Shift + C and Ctrl + Shift + V |
| Copy and paste with the host (VirtualBox) | In the menu of the window: Devices → Shared Clipboard → Bidirectional. Text only. What you copy on the host comes in only when you paste it |
| Clipboard in the shell | `clip WORDS` or `... \| clip` copies, `clip -o` prints |
| Open quickly | Win + E (Files), Win + R (Terminal), Win + I (Settings), Win + D (hide everything) |
| Scroll back in the terminal | Mouse wheel or Shift + PageUp |
| See what is running, end a program | Task Manager in the menu, or Ctrl + Shift + Esc |
| Animations | The Appearance page of Settings: Off / Fast / Normal / Slow. Accessibility → Reduce motion turns them off too |
| Wheel, touchpad and pointer | The Keyboard, mouse page of Settings: lines for each step, natural scrolling, speed of the pointer |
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

- In a virtual machine, connect `build/usb-update.img` (made by `python tools/usbimg.py`) as a USB disk. You can also connect `lamella.upd` as a second disk.
- Released files are signed (Ed25519). From the internet, only files with the right signature are installed. For a USB stick, Lamella tells you when a file has no signature and asks first.
- Lamella does not check that the server is the real one (it does not look at TLS certificates). A fake server still cannot get anything in, because the signature would not match.
- It goes online only when you run `update` or choose Check online. It never does so by itself.
- To add a language to the installer: translate the English side of `rootfs/lamella/lang/ja.txt` into `lang/CODE.txt` (first line: `@name`, a tab, the name of the language), run `python tools/lang.py check`, then `python tools/lang.py make KEYFILE languages.lam` and put that file next to `lamella.upd`. If the usual font does not have the letters, put a small `lang/CODE.ttf` beside it.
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
| `boot/` | Boot loaders: for BIOS (2 stages) and for UEFI (`efi.c`). They decide which of the two systems to use |
| `kernel/mm.c` | Physical memory, paging, copy on write |
| `kernel/swap.c` | Pressing unused memory together, and moving it to the disk |
| `kernel/proc.c` | Scheduler, fork / exec / wait, signals, threads |
| `kernel/fs.c` | File tree in memory, `/proc`, pipes |
| `kernel/disk.c` | Saving to the disk, and reading only what is used |
| `kernel/unix.c` `kernel/event.c` | Connections inside the machine (AF_UNIX), and epoll, eventfd, timerfd |
| `kernel/clip.c` | The clipboard (`/dev/clip`), shared with the host in VirtualBox |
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
| `user/acct.c` `user/users.c` `user/sudo.c` | Users: the files in `/etc`, the commands, `sudo` `su` `passwd` |
| `user/card.c` `user/inst.c` | Installer, sign in screen, and the windows that ask for a password |
| `rootfs/lamella/lang/` `lang/` | Translations: on the CD, and from the internet |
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
python tests/smp.py                               # several processor cores, AVX, shared memory (needs --test)
python tests/online.py                            # do programs hear that the network is there (needs --test)
python tests/swap.py                              # more memory in use than there is, full disk, power loss meanwhile (needs --test. Add tcg on a PC without WHPX)
python tests/uefi.py                              # UEFI, SATA, NVMe, more than one disk, PCs without the old timer (needs the ISO)
python tests/utm.py                               # every graphics card
python tests/vbox.py                              # start, screen and saving in VirtualBox
python tests/resize.py                            # following the size of the window
python tests/desktop.py                           # desktop: actions, settings, text, animations, X11 programs (needs --test), random actions
python tests/update.py                            # updates: power loss, versions that hang, damaged files, USB formats
python tests/updategui.py                         # update window, and USB in VirtualBox
python tests/users.py                             # users, permissions, sudo, time zones
python tests/setup.py                             # the installer with pictures, sign in, Settings > Users (needs the ISO)
python tests/lang.py                              # languages of the installer (needs the ISO)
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
python tests/clip.py --use-my-clipboard           # clipboard shared with VirtualBox, both ways. Uses the real clipboard of this PC for about a minute
python tests/vboxdesk.py                          # desktop and mouse in VirtualBox
```

.exe / .dll files in `extra/` go into the image only with `--test`.
The Windows tests that use `/extra/` need `zstd.exe` `as.exe` `ld.exe` and their DLLs from MSYS2, `libkernel32.a`, and `a.s`.

The plan, and the order of work, is in [ROADMAP.md](ROADMAP.md).

## What it cannot do yet

- More than one processor core: programs run on all of them (up to 32), but only one core at a time can be inside the kernel, so work that is mostly files or starting programs does not get faster
- Disks behind a RAID controller or on SCSI / virtio, disks with sectors of 4096 bytes, and more than 4 GB of memory (it starts, and uses the first 4 GB)
- Secure Boot. Disks installed with 0.7 or older start only with BIOS, also after an update (install again and keep `/home` to change that)
- With UEFI and a graphics card that Lamella does not know, the size of the screen stays as the firmware set it
- Installing next to another system, choosing partitions, and encrypting the disk. The installer always uses a whole disk
- Apps of the desktop in other languages than English
- USB devices other than sticks, keyboards, mice, hubs and the tablet of QEMU. Hubs work on USB 1.1 only. If there are several USB 3 controllers, only the first one with something connected is used
- UTM: choose the architecture x86_64 (i386 does not work). The settings for UEFI and Q35 are made to work too, but were only checked in QEMU, not on an iPhone.
- Accepting connections from outside (servers), IPv6, wireless LAN, sound, and Windows / Linux programs that open windows (console programs run in the desktop terminal)
- 32-bit programs, .NET programs, and programs that use a Windows API that is not there yet (the name of the function is shown and the program ends)
- Typing Japanese, and showing it in the terminal or on the text screen (it becomes `?`). Files and other windows can show it, up to JIS level 1 kanji
- Copying, moving, deleting and renaming in Files (use `cp` `mv` `rm` in the terminal)
- More than one CPU, more than 4 GB of memory
- Not checked on a real PC (only in QEMU and VirtualBox, with BIOS and with UEFI)

## What is not included

These were made by other people, so they are not in this repository. Lamella builds and starts without them.

- `tools/qemu/` : QEMU itself
- `tools/busybox/bin/busybox.static` : BusyBox (GPLv2), used to check Linux compatibility. If it is there, it goes into `/linux/busybox`
- `extra/` : programs from MSYS2, used to test Windows compatibility

The fonts in `assets/fonts/` keep their original licenses (`assets/fonts/README.txt`).

## License

MIT ([LICENSE](LICENSE)). Only the fonts in `assets/fonts/` keep their own licenses (SIL OFL 1.1 and the DejaVu license).
