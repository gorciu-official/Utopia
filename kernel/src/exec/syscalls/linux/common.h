#pragma once

#include <types.h>
#include <config.h>
#include <fs/vnode.h>

#ifdef CONFIG_SYSCALL_ABI_LINUX

#include <exec/unix/signal.h> // for linux signal numbers definitions

#define USER_VA_LIMIT (1ULL << USER_VA_BITS)

typedef struct {
    void* iov_base;
    size_t iov_len;
} iovec_t;

struct utsname {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
    char domainname[65];
};

struct pollfd {
    int fd;
    short events;
    short revents;
};

#if ARCHITECTURE != ARCHITECTURE_CODE_x86_64
struct stat {
    uint64_t st_dev;
    uint64_t st_ino;
    uint32_t st_mode;
    uint32_t st_nlink;
    uint32_t st_uid;
    uint32_t st_gid;
    uint64_t st_rdev;
    uint64_t __pad1;
    int64_t  st_size;
    int32_t  st_blksize;
    int32_t  __pad2;
    int64_t  st_blocks;
    uint64_t st_atime;
    uint64_t st_atime_nsec;
    uint64_t st_mtime;
    uint64_t st_mtime_nsec;
    uint64_t st_ctime;
    uint64_t st_ctime_nsec;
    uint32_t __unused4;
    uint32_t __unused5;
} __attribute__((packed));
#else
struct stat {
    uint64_t st_dev;
    uint64_t st_ino;
    uint64_t st_nlink;
    uint32_t st_mode;
    uint32_t st_uid;
    uint32_t st_gid;
    uint32_t __pad0;
    uint64_t st_rdev;
    int64_t  st_size;
    int64_t  st_blksize;
    int64_t  st_blocks;
    uint64_t st_atime;
    uint64_t st_atime_nsec;
    uint64_t st_mtime;
    uint64_t st_mtime_nsec;
    uint64_t st_ctime;
    uint64_t st_ctime_nsec;
    int64_t  __unused[3];
}__attribute__((packed));
#endif

uint32_t linux_vnode_stat_mode(const vnode_t* vnode);
bool linux_vnode_has_no_size(const vnode_t* vnode);

struct linux_dirent64 {
    uint64_t        d_ino;
    int64_t         d_off;
    unsigned short  d_reclen;
    unsigned char   d_type;
    char            d_name[];
};

struct winsize {
    unsigned short ws_row;
    unsigned short ws_col;
    unsigned short ws_xpixel;
    unsigned short ws_ypixel;
};

#define POLLIN    0x001
#define POLLPRI   0x002
#define POLLOUT   0x004
#define POLLERR   0x008
#define POLLHUP   0x010
#define POLLNVAL  0x020

#define PROT_READ      0x1
#define PROT_WRITE     0x2
#define PROT_EXEC      0x4

#define MAP_SHARED     0x01
#define MAP_PRIVATE    0x02
#define MAP_TYPE_MASK  0x0f // SHARED, PRIVATE or SHARED_VALIDATE (3)
#define MAP_FIXED      0x10
#define MAP_ANONYMOUS  0x20
#define MAP_FIXED_NOREPLACE 0x100000

#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 1

#define AT_FDCWD -100
#define AT_SYMLINK_NOFOLLOW 0x100
#define AT_REMOVEDIR 0x200
#define AT_SYMLINK_FOLLOW 0x400

#define F_DUPFD         0
#define F_GETFD         1
#define F_SETFD         2
#define F_GETFL         3
#define F_SETFL         4
#define F_SETPIPE_SZ    1031
#define F_GETPIPE_SZ    1032
#define F_DUPFD_CLOEXEC 1030
#define FD_CLOEXEC      1

#define EPERM        1
#define ENOENT       2
#define EAGAIN       11
#define EBUSY        16
#define EISDIR       21
#define ENOTEMPTY    39
#define ESPIPE       29
#define EPIPE        32
#define EIO          5
#define ESRCH        3
#define EINTR        4
#define EEXIST       17
#define ENODEV       19
#define EROFS        30
#define ECHILD       10
#define ENOEXEC      8
#define ELOOP        40
#define EBADF        9
#define ENOMEM       12
#define EACCES       13
#define EFAULT       14
#define ENOTDIR      20
#define EINVAL       22
#define EMFILE       24
#define ERANGE       34
#define ENAMETOOLONG 36
#define ENOSYS       38
#define ENOTSOCK         88
#define EPROTONOSUPPORT  93
#define ESOCKTNOSUPPORT  94
#define EAFNOSUPPORT     97

#define DT_UNKNOWN  0
#define DT_FIFO     1
#define DT_CHR      2
#define DT_DIR      4
#define DT_BLK      6
#define DT_REG      8
#define DT_LNK      10
#define DT_SOCK     12

#define LINUX_CLOCK_REALTIME            0
#define LINUX_CLOCK_MONOTONIC           1
#define LINUX_CLOCK_PROCESS_CPUTIME_ID  2
#define LINUX_CLOCK_THREAD_CPUTIME_ID   3
#define LINUX_CLOCK_MONOTONIC_RAW       4
#define LINUX_CLOCK_REALTIME_COARSE     5
#define LINUX_CLOCK_MONOTONIC_COARSE    6
#define LINUX_CLOCK_BOOTTIME            7

#define LINUX_NS_PER_SEC 1000000000ULL

#define LINUX_TIMER_ABSTIME 1

// TODO: this is apparently architecture-dependent for some reason so we
//   should use something for RISC-V or idk
#define TCGETS  0x5401
#define TCSETS  0x5402
#define TCSETSW 0x5403
#define TCSETSF 0x5404
#define TIOCGPGRP  0x540F
#define TIOCSPGRP  0x5410
#define TIOCGWINSZ 0x5413

#define KDGKBTYPE  0x4B33
#define KDGKBMODE  0x4B44
#define KDSKBMODE  0x4B45
#define KB_101     0x02

#define KDSETMODE  0x4B3A
#define KDGETMODE  0x4B3B
#define KD_TEXT     0
#define KD_GRAPHICS 1

#define VT_OPENQRY    0x5600
#define VT_GETMODE    0x5601
#define VT_SETMODE    0x5602
#define VT_GETSTATE   0x5603
#define VT_RELDISP    0x5605
#define VT_ACTIVATE   0x5606
#define VT_WAITACTIVE 0x5607

#define WNOHANG    0x00000001
#define WUNTRACED  0x00000002
#define WCONTINUED 0x00000008
#define __WNOTHREAD 0x20000000
#define __WALL      0x40000000
#define __WCLONE    0x80000000
#define WAIT4_VALID_OPTIONS (WNOHANG | WUNTRACED | WCONTINUED | __WNOTHREAD | __WALL | __WCLONE)
#define RUSAGE_STRUCT_SIZE 144

#define WSTOPPED   WUNTRACED
#define WEXITED    0x00000004
#define WNOWAIT    0x01000000
#define WAITID_VALID_OPTIONS (WNOHANG | WSTOPPED | WEXITED | WCONTINUED | WNOWAIT | __WNOTHREAD | __WALL | __WCLONE)

#define P_ALL   0
#define P_PID   1
#define P_PGID  2
#define P_PIDFD 3

#define CLD_EXITED 1
#define CLD_KILLED 2
#define CLD_DUMPED 3

#define SIGINFO_SIZE 128

#define RLIMIT_NOFILE   7
#define RLIM_NLIMITS    16
#define RLIM_INFINITY   (~0ULL)

#define CLOSE_RANGE_UNSHARE 0x2
#define CLOSE_RANGE_CLOEXEC 0x4

struct rlimit64 {
    uint64_t rlim_cur;
    uint64_t rlim_max;
};

#define FIONBIO 0x5421

void fd_apply_nonblock(struct vnode* node, bool nonblock);

#define CLONE_VM             0x00000100
#define CLONE_FS             0x00000200
#define CLONE_FILES          0x00000400
#define CLONE_SIGHAND        0x00000800
#define CLONE_VFORK          0x00004000
#define CLONE_PARENT         0x00008000
#define CLONE_THREAD         0x00010000
#define CLONE_NEWNS          0x00020000
#define CLONE_SYSVSEM        0x00040000
#define CLONE_SETTLS         0x00080000
#define CLONE_PARENT_SETTID  0x00100000
#define CLONE_CHILD_CLEARTID 0x00200000
#define CLONE_CHILD_SETTID   0x01000000
#define CLONE_CSIGNAL        0x000000FF

#ifndef ETIMEDOUT
#define ETIMEDOUT 110
#endif
#define CLONE_THREAD_REQUIRED (CLONE_VM | CLONE_SIGHAND | CLONE_THREAD)
#define CLONE_UNSUPPORTED (CLONE_VM | CLONE_SIGHAND | CLONE_PARENT | CLONE_THREAD | CLONE_NEWNS | CLONE_SYSVSEM)

struct timespec {
    long tv_sec;
    long tv_nsec;
};

typedef struct clone3_args {
    uint64_t flags;
    uint64_t pidfd;
    uint64_t child_tid;
    uint64_t parent_tid;
    uint64_t exit_signal;
    uint64_t stack;
    uint64_t stack_size;
    uint64_t tls;
    uint64_t set_tid;
    uint64_t set_tid_size;
    uint64_t cgroup;
} clone3_args_t;

struct linux_timespec {
    int64_t tv_sec;
    int64_t tv_nsec;
};

struct linux_timeval {
    int64_t tv_sec;
    int64_t tv_usec;
};

#define LINUX_NS_PER_USEC 1000ULL

struct linux_sysinfo {
    int64_t  uptime;
    uint64_t loads[3];
    uint64_t totalram;
    uint64_t freeram;
    uint64_t sharedram;
    uint64_t bufferram;
    uint64_t totalswap;
    uint64_t freeswap;
    uint16_t procs;
    uint16_t pad;
    uint32_t pad2;
    uint64_t totalhigh;
    uint64_t freehigh;
    uint32_t mem_unit;
};

#endif
