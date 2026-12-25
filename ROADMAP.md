# Lamella: principles and plan

## Principles

1. **The final goal is to run well in UTM SE on an iPhone.** There is no JIT and every instruction is imitated one by one, so assume it is far slower than a PC.
2. **You choose what to install.** What you leave out uses no disk and no memory.
3. **The desktop is written from scratch, without X11.** It draws straight to the frame buffer and reads input from `/dev/input`.
   Programs made for X11 (a real web browser above all) open through `x11`, a small X11 server written from scratch that the desktop itself does not use.

4. **One OS for every use.** Desktop, server, network management, TV, phone.
   Instead of a separate OS for each, add groups to one small common base to change its shape.

## The way to each use

| Use | Already there | Still missing |
|---|---|---|
| Desktop | Windows, files, terminal, settings, Linux / Windows console programs, Linux programs with windows (Chromium) | Japanese input, sound, the sandbox of the browser |
| Server | Small size, updates that go back if they fail, TCP/IP | Accepting connections, SSH, managing services, virtio disks |
| Network management | Recording and showing traffic | More than one card, forwarding and NAT, firewall, DHCP and name servers, a list of devices |
| TV | A screen that adapts to its size | ARM64, a screen for remote controls, sound, video playback (needs help from the hardware). Paid streaming is out of scope, because the copy protection parts are not available |
| Phone | Starts inside UTM SE on an iPhone | Touch, upright screen, typing. Installing it directly needs ARM64 and parts for each model (radio, battery, camera). Only for models that are open |

How the order is chosen: **start with what everyone uses.**

1. Common base: a file system on the disk (done), USB keyboards and mice (done), users and permissions (done), UEFI, SATA and NVMe (done, not checked on a real PC), more than one processor core (done). Every use needs these, and they make it possible to install on a real PC
2. Server: accepting connections, SSH, services. No graphics drivers are needed, and it builds on the network that is already there
3. Network management: add forwarding, a firewall and overview screens on top of 2
4. ARM64: Raspberry Pi and others. The door to TVs and phones
5. TV and phone: screens for remote controls and for fingers, made from the same parts

When installing, choosing a shape (desktop / server / network / TV) should decide which groups go in.

## Keeping it light

Every time something is added, measure `python tests/cost.py` (number of instructions) and `python tests/bench.py` (speed of copying and starting).
The number of instructions does not depend on the speed of the PC, so it shows how heavy things are in UTM SE.

| Item | Now |
|---|---|
| From start to prompt | 20 million instructions or less |
| One command | 1 to 3 million instructions |
| Memory right after the start | about 0.6 MB (0.3 used about 3.3 MB) |

- The graphics card is found automatically. If there is VGA, the lightest text screen is used.
- Do nothing while waiting. The timer runs 100 times a second. Only when something waits for less than 10 ms, one tick is made shorter to match (less than 1 ms late). Left: fewer than 100 ticks while idle.
- Draw only what changed, at most 240 times a second (can be set). Where drawing is slow, rest for half of the time it took and leave it to the apps. Copying a full 800x600 screen in 32-bit color is about 1.9 million bytes (240 thousand copies of 8 bytes).

## Order of work

| Stage | Contents | How to tell it is done |
|---|---|---|
| 0. Check on a real device (done) | In UTM SE (x86_64, i440FX, IDE, UEFI off) it could be used from the serial terminal right away. With the graphics card set to VGA it also showed on the screen. In 0.6 installing and the desktop work too, with the keyboard on the screen of an iPhone. bochs-display and virtio-gpu were added later (not checked on an iPhone). `time sha256sum /bin/kbox` takes 0.042 seconds | The prompt appears and keys work |
| 1. Base (partly done) | Done: file system on the disk, DMA for IDE, SATA and NVMe, starting with UEFI, the timer of the CPU where the old one is missing, several processor cores, AVX. Left: more than 4 GB of memory | Almost no CPU while waiting, and all files are still there after a restart |
| 1.5 Updates (done) | Done: two copies of the system, going back by itself, updates from a USB stick, a second disk or the internet, signatures. Left: replacing single parts | It always starts, even after a power loss or with a broken version |
| 2. Choosing what to install (partly done) | Done: start from the ISO and choose groups. Debian packages can be added and removed later (`apt`). Left: adding and removing the groups of Lamella itself later | It starts with only the required parts, and more can be added later |
| 3. Drawing (done) | Frame buffer, drawing only changes, mouse pointer, `/dev/input`, following the size of the window, TrueType (smooth and ClearType). Touch is not checked | The pointer moves by touch |
| 4. Display server (done) | Apps are separate processes. The contents of the screen are passed in shared memory | The screen survives when an app crashes |
| 5. Window manager (done) | Stacking, moving, selecting, redrawing only what changed | Moving a window draws about as much as its area |
| 6. Widgets (partly done) | Done: buttons, menus. Left: text fields, selection, a common scroll bar | A settings window can be made from widgets alone |
| 7. Apps (partly done) | Done: terminal, listing and starting files, settings. Left: copying, moving and deleting files, editing text, pictures | Everyday things can be done with the mouse alone |
| 8. Japanese input | Converting kana to kanji | Japanese can be typed in the terminal and in text fields |

The network is in the kernel (e1000, virtio-net and RTL8139, TCP/IP, DHCP). Encrypted connections and signature checks are in `update`.

## Planned groups

| Group | Contents | Approximate size |
|---|---|---|
| Required | Kernel, start script, shell, basic commands | about 230 KB (measured) |
| Optional: BusyBox | `vi` `awk` `tar` and more | about 1 MB (measured) |
| Optional: Windows support | `winrun` | about 120 KB (measured) |
| Optional: Debian packages (`apt`) | `apt`, `dpkg` and the keys for signatures | about 170 KB (measured) |
| Optional: desktop | Display server, widgets, apps | about 130 KB (measured) |
| Optional: fonts | Japanese and Latin letters | about 1 MB (measured) |
| Optional: Japanese input | Not made yet | Not known |

## To solve first

- **Ease of use.** Settings works with the keyboard alone, but Files and the menu do not yet. There is no larger text and no reading aloud.
- **Touch.** The mouse works. What is left is support for absolute pointing devices (USB or virtio tablets) that report where the finger is.
- **Memory of the shell.** It grows by about 2 KB for every line you type and is not given back until the shell ends (the syntax tree is not freed).
- **Japanese fonts.** Only the characters in use are drawn, but the file (about 1 MB) stays in memory once read. It is given back when memory runs low, but not while it is in use.
- **Cost of moving windows.** Every step draws the whole area of the window. If this is too heavy in UTM SE, copy on the graphics card or move only the outline.
