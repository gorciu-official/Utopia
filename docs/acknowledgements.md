# Acknowledgements

This kernel was created with the help of these resources:

*sorted randomly*

**Wikis and similar resources**:

- both the [original wiki.osdev.org](https://wiki.osdev.org) and [its os-dev.wiki fork](https://os-dev.wiki)[^1]

[^1]: New domain for `osdev.wiki` (what the fuck happened there)

**OSDev projects**:

- [Limine bootloader](https://github.com/Limine-Bootloader/Limine)
  - SMP support on RISC-V
  - a peak bootloader used in this project

- [EvalynOS](https://git.evalyngoemer.com/evalynOS/evalynOS)
  - different RISC-V related things

- [Epsilon](https://github.com/archivepedia/epsilon)'s bootloader
  - reference implementation of the ELF loader 

- [uACPI](https://github.com/uACPI/uACPI)
  - the goat ACPI library used in this project

- [AurorOS](https://github.com/Interpuce/AurorOS)
  - initial version of the IDT handling code
  - initial version of the PS/2 driver 

**Misc.**:

- [lconfig](https://github.com/EvalynGoemer/lconfig/tree/main) was forked and now is vendored in `tools/uconfig` as `uconfig`
