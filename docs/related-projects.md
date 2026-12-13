# Utopia's related projects

...are maintained in the [MoreUtopia](https://github.com/MoreUtopia) organization, either by me (Gorciu) or by the community.

Some notable projects include:

- [fsstrap](https://github.com/MoreUtopia/fsstrap): a tool for automating creation of Utopia initramfses (uses Debian repositories)
  - [fsstrap-template](https://github.com/MoreUtopia/fsstrap-template): a template repository that bundles fsstrap and Utopia kernel
  - [finit](https://github.com/MoreUtopia/finit): a historically first system init for Utopia, using its native syscall ABI
    - [ulibc](https://github.com/MoreUtopia/ulibc): the first ever C standard library for Utopia's native syscall ABI
- [ubootstrap](https://github.com/MoreUtopia/ubootstrap): a yet another tool for automating creation of initramfses (uses Arch repositories)
  - [uinit](https://github.com/MoreUtopia/uinit): finit's competitor written in Rust
    - [utopia_sys](https://github.com/MoreUtopia/utopia_sys): a Rust `no_std` crate implementing abstractions over native syscalls
