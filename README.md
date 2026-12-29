# Utopia

Utopia is a (probably good) 64-bit operating system kernel.

<div align="center">
    <a href="https://github.com/gorciu-official/Utopia/releases/latest">
        <img src="https://github.com/gorciu-official/Utopia/blob/main/docs/assets/screenshot.png?raw=true" />
    </a>

[More screenshots](#more-screenshots) | [Join my Discord server](https://discord.gg/R7vSD8WAe5)

</div>

## Notable features

- runs quite well Linux userspace static/dynamic executables;
- has SMP (and utilizes that);
- exposes framebuffer to userspace processes, so you may run some software operating on `/dev/fb0`;
- kinda modular: supports multiple syscall ABIs and multiple CPU architectures (x86_64, RISC-V 64).

> [!IMPORTANT]
> This is a hobby operating system kernel, so you should use it at your own risk, as it certainly is not ready
> for production use (just like most hobby OSes out there). At the time of writing this, it contains no disk 
> drivers, so I do not think your data will get corrupted, but it's always better to be cautious.

## System requirements

Have a working x86_64/RISC-V 64/AArch64 machine (kinda).

Jokes aside but should work everywhere (with a few exceptions of course). Tested on my machine or in QEMU and 
everything mostly behaves as it should. 

### Support levels

| Architecture    | Boot protocol | Support level | Note                                                     |
| --------------- | ------------- | ------------- | -------------------------------------------------------- |
| x86_64          | Limine        | Full          | `-`                                                      |
| AArch64 (ARM64) | Limine        | Partial       | `-`                                                      |
| RISC-V 64       | Limine        | Full          | `-`                                                      |

I copied the idea of this table from [here](https://git.evalyngoemer.com/evalynOS/evalynOS).

## Running the kernel

You can simply [download the latest release from GitHub](https://github.com/gorciu-official/utopia/releases/latest).

If you want to compile the project yourself, refer to the [docs/building.md](docs/building.md) file. For creation of 
bootable ISOs, an initramfs is needed, please check [docs/initramfs-building.md](docs/initramfs-building.md). If you 
also want to contribute back, the [docs/contributing.md](docs/contributing.md) file is worth reading too.

## Software

The Linux syscall compatibility layer has been found out to be good enough to run some software quite well after 
literally copy-pasting the files from a Linux host (this process has been automated, check 
[docs/initramfs-building.md](docs/initramfs-building.md)). That does not mean everything works, but the kernel is being 
adapted to run more and more software with every release. 

Some checked programs and applications are listed here.

**Important software that I checked and works:**

- [X.Org](https://x.org)
- DOOM (specifically this port: [fbDOOM](https://github.com/maximevince/fbDOOM))
- [GNU bash](https://www.gnu.org/software/bash/) and its dependencies (like GNU readline)
- [GNU coreutils](https://www.gnu.org/software/bash/)
- [clang](https://clang.llvm.org/) (but not LLVM linker or binutils)

**Other working software:**

- [Python](https://github.com/python/CPython)
- [nsh](https://github.com/na-razie-bez-nicku/nsh) - unmaintained
- [JUAMP](https://github.com/gorciu-official/JUAMP) - unmaintained

**In active porting:**

- [i3](https://i3wm.org/)
- [systemd](https://systemd.io/) (yes)
- [gcc](https://www.gnu.org/software/gcc/)
- [binutils](https://www.gnu.org/software/binutils/)
- certain parts of [inetutils](https://www.gnu.org/software/inetutils/)

## Hardware

This OS kernel implements drivers for the following hardware:

- PS/2 keyboard
- serial consoles
    - UART NS16550A
    - UART PL011
    - COM 1 port
- clock devices
    - `x86_64`
        - Invariant TSC 
        - Local APIC
        - Programmable Interval Timer 
    - `riscv64`
        - SBI-provided timer 
    - `aarch64`
        - Generic timer

Apart from this, it uses a framebuffer from the bootloader, so there is a chance your screen will work or something.

## More screenshots

**i3:**

<div align="center">

![i3](https://github.com/user-attachments/assets/f0ab267b-f9a4-48be-8aaf-0881c6e76bb8)

</div>

**DOOM (yay):**

<div align="center">

![DOOM](./docs/assets/ss-doom.png)

</div>

**X.Org:**

<div align="center">

![X.Org](./docs/assets/ss-xorg1.png)
![X.Org](./docs/assets/ss-xorg2.png)

</div>

**systemd:**

<div align="center">

![systemd](./docs/assets/ss-systemd.png)

*although it doesn't fully work as shown in the image, it still gets quite far in initialization before freezing*

</div>

## Additional notes

- Contributions are welcome!
- Main repository is [on GitHub](https://github.com/gorciu-official/Utopia), official mirrors: [Radicle](https://radicle.network/nodes/iris.radicle.network/rad%3Azxi5tifexnTkPWHimgBqHCqHLTpJ), [Evalyn's Git Server](https://git.evalyngoemer.com/gorciu/Utopia), [Gitea on tilde.town](https://git.tilde.town/gorciu/Utopia)
- Utopia is licensed under GNU GPL v3.0, with `uconfig` being licensed under MPL v2.0
