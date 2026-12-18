# ToDO list

A quite detailed ToDO list that I'm focusing on completing recently. I've decided to start writing it down though.

You may find some other tasks that can be done with the `git grep -ir "TODO"` command.

## Software porting

- [X] `nsh` ([this thingy](https://github.com/na-razie-bez-nicku/nsh/tree/main))
- [X] `bash`
- [X] `python3`
- [X] `fbDOOM`
- [ ] `Xorg`
- [ ] `gcc` and `ld`
- [ ] `gmake`
- [ ] telnet client from `inetutils`

## Internal tasks 

- [ ] Add pseudo-randomness source for `getrandom`
- [ ] Expand support for Utopia syscall ABI
    - [ ] Add capabilities
- [ ] Build a common device tree abstraction for device discovery
    - [ ] x86_64's PCI
    - [ ] RISC-V 64's device tree
- [ ] TCP/IP
- [X] Improve clock stack
    - [X] Deactivate `PIT` when there are better clock sources
    - [X] Allow for easier access to clock functions by providing an arch-independent architecture
    - [X] Find a better clock source for calibrating LAPIC
- [X] More safety in da kernel syscalls 
- [X] Refactor the ELF loader
- [X] Improve keyboard stack
- [X] Implement `fork`
- [X] Implement `execve`
- [X] Tracking of allocatted frames
- [ ] Rewrite or refactor certain parts of the kernel 
    - [ ] Memory management
        - [ ] Physical memory manager 
        - [ ] Virtual memory manager 
    - [ ] Scheduler 
    - [ ] ELF loader
- [ ] Make internal kernel ABIs less dependent on Linux constants
- [ ] Implement more CPU protections in x86_64 
    - [ ] SMAP
    - [X] SMEP
