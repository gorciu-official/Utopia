# Acknowledgements

This kernel was created with the help of these resources:

**Wikis and similar resources**:

- both the [original wiki.osdev.org](https://wiki.osdev.org) and [its os-dev.wiki fork](https://os-dev.wiki)[^1]

[^1]: What the fuck... I have changed it from the original `osdev.wiki` as the owner of that domain (a.k.a. Mintsuki) has decided to put an advertisement to its Discord server and there is a drama on his Discord server. I honestly don't know what's happenning.

**OSDev projects**:

- [EvalynOS](https://git.evalyngoemer.com/evalynOS/evalynOS) was a great reference implementation for me to check some RISC-V related things
- [Limine bootloader](https://github.com/Limine-Bootloader/Limine)'s source code was incredibly helpful when adding SMP support to RISC-V; also great as a bootloader so we use it ;)
- [Epsilon](https://github.com/archivepedia/epsilon) was helpful as a reference implementation while adding an ELF loader
- I also stole some x86_64 code regarding PS/2 or IDT from my previous "operating system", [AurorOS](https://github.com/Interpuce/AurorOS)

**Misc.**:

- [lconfig](https://github.com/EvalynGoemer/lconfig/tree/main) was forked and now is vendored in `tools/uconfig` as `uconfig`
