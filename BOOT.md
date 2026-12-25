# Start codes and diagnosis

The Lamella start screen gives every step a number and a color. If a step stops moving, its number and the reason are shown on the screen.
Scan the QR code on the screen to open the matching part of this page.

*Every step of the Lamella start screen has a code. If a step fails, the screen shows the code, the reason and a QR code that opens this page.*

## The diagnosis screen

| Heading | Meaning | What happens next |
| --- | --- | --- |
| `NO PROGRESS at …` | The kernel has not moved for 10 seconds | Nothing is stopped. If it was only slow, the diagnosis goes away and the start goes on |
| `STOPPED at …` | Something went wrong in the kernel | It stops there |
| `SLOW at …` | A program step has not moved for 10 seconds | The OS is running. Press Esc to open a shell |

| Line | What it says |
| --- | --- |
| Why | The reason |
| Where | The name and address of the function where it stopped |
| Called | Where it was called from (a guess from the stack) |
| System | Version (the number is the build time), slot in use, free memory, state of the disk |
| Try | Something to try |

| Key | What it does |
| --- | --- |
| R | Restart |
| M | Show the kernel messages |
| S | Safe start (restart without using the saved changes) |
| Q | Show the QR code large |

The same text goes to the serial port, and the same keys work there.
If the first try of a new version stops, the computer restarts by itself and goes back to the old version (after 15 seconds for `STOPPED`, after 1 minute for `NO PROGRESS`).

The step where it stopped is also written to the disk. The next start tells you `The last start stopped at …`.
You can see the record of a start at any time with `startup log`.

The QR code holds only the step number, the version, the address and the name of the function. It never holds file names or file contents.

## BIOS (pink)

<a name="f0"></a>
### F0 Firmware (BIOS or UEFI)

The time from power on until Lamella starts to run. Lamella cannot make this shorter.

## Boot loader (blue)

<a name="b0"></a>
### B0 Boot loader

`No usable system on this disk` means that neither of the two versions could be read.

- `status 00`: the disk could be read, but the contents are damaged. Install again
- Anything else: the disk cannot be read. `status` is the number from the BIOS. Check the disk settings of the virtual machine, or the disk and the cable of a real one

With UEFI, these are shown as `Lamella cannot start:` and the reason:

- `the system is damaged`, `no usable system was found`: install again
- `the firmware keeps memory that Lamella needs`: this PC cannot start Lamella with UEFI. If it has a BIOS mode (CSM, Legacy), try that
- If the firmware says that nothing can be started, or shows a security error: turn Secure Boot off

Hold O while it starts to use the other version (with BIOS: Shift).

<a name="b1"></a>
### B1 Kernel

Loads the kernel. If the screen stops moving here, the BIOS is waiting for the disk.

<a name="b2"></a>
### B2 System files

Loads `/bin` and the other system files. This step takes the longest. If it stops, see B1.

<a name="b3"></a>
### B3 Check the update

Done once, right after an update: checks that the new version is not damaged. If it is, the old version starts.

## Kernel (purple)

<a name="k0"></a>
### K0 Kernel

K1 to K9 together.

<a name="k1"></a>
### K1 Memory

Sets up memory. Give the machine 64 MB or more.

<a name="k2"></a>
### K2 Display

Sets up the screen. In a virtual machine, try changing the graphics card to VGA or virtio-gpu.

<a name="k3"></a>
### K3 Clock

Measures the speed of the clock. It cannot go on if the timer does not answer.

<a name="k4"></a>
### K4 Disk

Looks for the disk and reads the table of saved changes. IDE, SATA (AHCI) and NVMe disks can be used. If a SATA or NVMe disk is not found, look for RAID, RST or VMD in the settings of the firmware and choose AHCI.

<a name="k5"></a>
### K5 System files

Unpacks the loaded files into memory. If it stops here, this version may be damaged. Hold Shift during the start to use the other version.

<a name="k6"></a>
### K6 Your files

Applies the saved changes. Press S to start without them. They are not deleted.

<a name="k7"></a>
### K7 Network card

Sets up the network card. Try changing it to e1000, virtio-net or rtl8139, or remove it.

<a name="k8"></a>
### K8 Network address

Waits for an address in the background. The start goes on even if this never ends.

<a name="k9"></a>
### K9 USB

Looks for USB keyboards, mice and tablets. If it stops here, unplug USB devices, or turn USB off in the settings of the virtual machine.

## Programs (teal)

<a name="p0"></a>
### P0 Programs

P1 to P7 together.

<a name="p1"></a>
### P1 /etc/rc

The commands that run at the start. If this does not move, press Esc to end them and open a shell. Then fix `/etc/rc`.

<a name="p2"></a>
### P2 Update watcher

Watches for updates. It runs in the background.

<a name="p3"></a>
### P3 Desktop / Shell

What opens first. Change it with `startup desktop` or `startup shell`, or on the Startup page of Settings. If the desktop does not open, press Esc for a shell.

<a name="p4"></a><a name="p5"></a><a name="p6"></a><a name="p7"></a>
### P4 Fonts, P5 Server, P6 Wallpaper, P7 Icons

Sets up the desktop.
