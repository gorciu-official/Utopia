#include <drivers/framebuffer.h>
#include <fs/filesystem.h>
#include <fs/devtmpfs.h>
#include <fs/sysfs.h>
#include <exec/process.h>
#include <lib/screen.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOPUT_VSCREENINFO 0x4601
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOGETCMAP         0x4604
#define FBIOPUTCMAP         0x4605
#define FBIOPAN_DISPLAY     0x4606
#define FBIOBLANK           0x4611

#define FB_TYPE_PACKED_PIXELS 0
#define FB_VISUAL_TRUECOLOR   2
#define FB_ACCEL_NONE         0
#define FB_BLANK_UNBLANK      0
#define FB_ACTIVATE_NOW       0
#define FB_VMODE_NONINTERLACED 0

#define FBDEV_PAGE 0x1000ULL

struct fb_fix_screeninfo {
    char     id[16];
    uint64_t smem_start;
    uint32_t smem_len;
    uint32_t type;
    uint32_t type_aux;
    uint32_t visual;
    uint16_t xpanstep;
    uint16_t ypanstep;
    uint16_t ywrapstep;
    uint32_t line_length;
    uint64_t mmio_start;
    uint32_t mmio_len;
    uint32_t accel;
    uint16_t capabilities;
    uint16_t reserved[2];
};

struct fb_bitfield {
    uint32_t offset;
    uint32_t length;
    uint32_t msb_right;
};

struct fb_var_screeninfo {
    uint32_t xres, yres;
    uint32_t xres_virtual, yres_virtual;
    uint32_t xoffset, yoffset;
    uint32_t bits_per_pixel;
    uint32_t grayscale;
    struct fb_bitfield red, green, blue, transp;
    uint32_t nonstd;
    uint32_t activate;
    uint32_t height, width;
    uint32_t accel_flags;
    uint32_t pixclock;
    uint32_t left_margin, right_margin, upper_margin, lower_margin;
    uint32_t hsync_len, vsync_len;
    uint32_t sync;
    uint32_t vmode;
    uint32_t rotate;
    uint32_t colorspace;
    uint32_t reserved[4];
};

static uint64_t fbdev_size(void) {
    return (uint64_t)framebuffer_get_pitch() * framebuffer_get_height();
}

static void fbdev_fill_var(struct fb_var_screeninfo* v) {
    framebuffer_format_t fmt;
    framebuffer_get_format(&fmt);

    memset(v, 0, sizeof(*v));
    v->xres = v->xres_virtual = framebuffer_get_width();
    v->yres = v->yres_virtual = framebuffer_get_height();
    v->bits_per_pixel = framebuffer_get_bpp();

    v->red.offset   = fmt.red_shift;   v->red.length   = fmt.red_size;
    v->green.offset = fmt.green_shift; v->green.length = fmt.green_size;
    v->blue.offset  = fmt.blue_shift;  v->blue.length  = fmt.blue_size;

    v->activate = FB_ACTIVATE_NOW;
    v->height = v->width = 0xFFFFFFFFu;
    v->accel_flags = FB_ACCEL_NONE;
    v->vmode = FB_VMODE_NONINTERLACED;
}

static void fbdev_fill_fix(struct fb_fix_screeninfo* f) {
    memset(f, 0, sizeof(*f));
    memcpy(f->id, "idk what this is", 17);
    f->smem_start = framebuffer_get_phys();
    f->smem_len = (uint32_t)fbdev_size();
    f->type = FB_TYPE_PACKED_PIXELS;
    f->visual = FB_VISUAL_TRUECOLOR;
    f->line_length = framebuffer_get_pitch();
    f->accel = FB_ACCEL_NONE;
}

static int fbdev_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)node;
    uint64_t total = fbdev_size();

    if (offset >= total) {
        *bytes_read = 0;
        return 0;
    }
    if (size > total - offset)
        size = total - offset;

    memcpy(buffer, (uint8_t*)framebuffer_get_addr() + offset, size);
    *bytes_read = size;
    return 0;
}

static int fbdev_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)node;
    uint64_t total = fbdev_size();

    *bytes_written = 0;
    if (size == 0)
        return 0;
    if (offset > total)
        return -VFS_EFBIG;
    if (offset == total)
        return -VFS_ENOSPC;
    if (size > total - offset)
        size = total - offset;

    memcpy((uint8_t*)framebuffer_get_addr() + offset, buffer, size);
    *bytes_written = size;
    return 0;
}

static int fbdev_ioctl(vnode_t* node, process_t* proc, unsigned long cmd, void* arg) {
    (void)node;

    switch (cmd) {
    case FBIOGET_FSCREENINFO: {
        struct fb_fix_screeninfo fix;
        fbdev_fill_fix(&fix);
        if (!arg || copy_to_user(proc, arg, &fix, sizeof(fix)) != 0)
            return -VFS_EFAULT;
        return 0;
    }
    case FBIOGET_VSCREENINFO: {
        struct fb_var_screeninfo var;
        fbdev_fill_var(&var);
        if (!arg || copy_to_user(proc, arg, &var, sizeof(var)) != 0)
            return -VFS_EFAULT;
        return 0;
    }
    case FBIOPUT_VSCREENINFO: {
        struct fb_var_screeninfo req, cur;
        if (!arg || copy_from_user(proc, &req, arg, sizeof(req)) != 0)
            return -VFS_EFAULT;

        fbdev_fill_var(&cur);
        if (req.xres != cur.xres || req.yres != cur.yres ||
            req.xres_virtual != cur.xres_virtual || req.yres_virtual != cur.yres_virtual ||
            req.bits_per_pixel != cur.bits_per_pixel || req.xoffset || req.yoffset)
            return -VFS_EINVAL;

        if (copy_to_user(proc, arg, &cur, sizeof(cur)) != 0)
            return -VFS_EFAULT;
        return 0;
    }
    case FBIOPAN_DISPLAY: {
        struct fb_var_screeninfo req;
        if (!arg || copy_from_user(proc, &req, arg, sizeof(req)) != 0)
            return -VFS_EFAULT;
        if (req.xoffset || req.yoffset)
            return -VFS_EINVAL;
        return 0;
    }
    case FBIOGETCMAP:
    case FBIOPUTCMAP:
        return arg ? 0 : -VFS_EFAULT;
    case FBIOBLANK:
        return (uint64_t)arg == FB_BLANK_UNBLANK ? 0 : -VFS_EINVAL;
    default:
        return -VFS_ENOTTY;
    }
}

static void fbdev_claim_display(void) {
    process_t* proc = process_get_current();

    if (proc && !framebuffer_is_graphics())
        framebuffer_set_graphics(true, proc->pid);
}

static int fbdev_mmap(vnode_t* node, uint64_t offset, uint64_t length, uint64_t* phys_out) {
    (void)node;
    uint64_t total = (fbdev_size() + FBDEV_PAGE - 1) & ~(FBDEV_PAGE - 1);

    if (offset >= total || length > total - offset)
        return -VFS_EINVAL;

    *phys_out = framebuffer_get_phys() + offset;
    fbdev_claim_display();
    return 0;
}

static const vnode_ops_t fbdev_ops = {
    .read  = fbdev_read,
    .write = fbdev_write,
    .ioctl = fbdev_ioctl,
    .mmap  = fbdev_mmap,
};

static vnode_t fbdev_node = {
    .ops = &fbdev_ops,
    .type = VNODE_TYPE_CHR,
    .write_combining = true,
};

void fbdev_register(void) {
    uint8_t bpp = framebuffer_get_bpp();

    if (!framebuffer_get_addr() || (bpp != 24 && bpp != 32))
        return;

    if (framebuffer_get_phys() & (FBDEV_PAGE - 1)) {
        printk(KMT_LOG, "Framebuffer", "Framebuffer is not page aligned, not exposing /dev/fb0.");
        return;
    }

    fbdev_node.size = fbdev_size();
    devtmpfs_register("fb0", &fbdev_node);
    sysfs_register_platform_class_device("graphics", "fb0");
}
