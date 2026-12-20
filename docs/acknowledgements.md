# Acknowledgements

This kernel was created with the help of these resources:

**Wikis and similar resources**:

- both the [original wiki.osdev.org](https://wiki.osdev.org) and [its os-dev.wiki fork](https://os-dev.wiki)[^1]

[^1]: This is a new domain for `osdev.wiki` as [Mintsuki](https://github.com/Mintsuki) (a.k.a the owner of the `osdev.wiki` domain) got angry at some people and thought it was a great idea to use that domain to advertise his Discord server on a domain so many people point to... I will not get into details of this situation, but it happened and I changed the domain as I didn't put it here to advertise Mintsuki's Discord server, thank you.

**OSDev projects**:

- [EvalynOS](https://git.evalyngoemer.com/evalynOS/evalynOS) was a great reference implementation for me to check some RISC-V related things
- [Limine bootloader](https://github.com/Limine-Bootloader/Limine)'s source code was incredibly helpful when adding SMP support to RISC-V; also great as a bootloader so we use it ;)
- [Epsilon](https://github.com/archivepedia/epsilon) was helpful as a reference implementation while adding an ELF loader
- I also stole some x86_64 code regarding PS/2 or IDT from my previous "operating system", [AurorOS](https://github.com/Interpuce/AurorOS)

**Misc.**:

- [lconfig](https://github.com/EvalynGoemer/lconfig/tree/main) was forked and now is vendored in `tools/uconfig` as `uconfig`
