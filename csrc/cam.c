/* V4L2 capture for one pinned USB camera. All functions return 0 or -errno.
 *
 * C is used only because the V4L2 structs and ioctl numbers come from kernel
 * headers. Policy (which camera, how many frames, what they mean) is in Blood.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define MAX_BUFS 4

struct cam {
    int fd;
    int streaming;
    uint32_t width, height, stride, size;
    uint32_t nbufs;
    struct { void *ptr; size_t len; } bufs[MAX_BUFS];
};

static int xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do r = ioctl(fd, req, arg); while (r < 0 && errno == EINTR);
    return r < 0 ? -errno : 0;
}

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int read_number(const char *dir, const char *name, const char *format, unsigned *out)
{
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path)
        return -ENAMETOOLONG;
    FILE *f = fopen(path, "re");
    if (!f) return -errno;
    int n = fscanf(f, format, out);
    fclose(f);
    return n == 1 ? 0 : -EINVAL;
}

/* Identify the device behind the open fd, not the path, so a renamed or
 * replaced node cannot pass. v4l2loopback devices have no USB parent. */
static int check_usb_id(int fd, uint32_t vid, uint32_t pid)
{
    struct stat st;
    if (fstat(fd, &st) < 0) return -errno;
    if (!S_ISCHR(st.st_mode)) return -ENODEV;

    char link[64], dir[PATH_MAX];
    snprintf(link, sizeof link, "/sys/dev/char/%u:%u/device",
             major(st.st_rdev), minor(st.st_rdev));
    /* "device" is the USB interface; its parent is the USB device. */
    if (!realpath(link, dir)) return -ENODEV;
    char *slash = strrchr(dir, '/');
    if (!slash || slash == dir) return -ENODEV;
    *slash = '\0';

    unsigned v, p;
    if (read_number(dir, "idVendor", "%4x", &v) || read_number(dir, "idProduct", "%4x", &p))
        return -ENODEV;
    return v == vid && p == pid ? 0 : -ENODEV;
}

int32_t kindred_cam_close(uint64_t handle)
{
    struct cam *c = (struct cam *)(uintptr_t)handle;
    if (!c) return -EBADF;
    if (c->streaming) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(c->fd, VIDIOC_STREAMOFF, &type);
    }
    for (uint32_t i = 0; i < c->nbufs; i++)
        munmap(c->bufs[i].ptr, c->bufs[i].len);
    if (c->fd >= 0) close(c->fd);
    free(c);
    return 0;
}

static int setup(struct cam *c, uint32_t vid, uint32_t pid)
{
    int r = check_usb_id(c->fd, vid, pid);
    if (r) return r;

    struct v4l2_capability cap = {0};
    if ((r = xioctl(c->fd, VIDIOC_QUERYCAP, &cap))) return r;
    if (strcmp((const char *)cap.driver, "uvcvideo") != 0) return -ENODEV;
    uint32_t need = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
    if (!(cap.capabilities & V4L2_CAP_DEVICE_CAPS) || (cap.device_caps & need) != need)
        return -ENODEV;

    struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
    f.fmt.pix.width = c->width;
    f.fmt.pix.height = c->height;
    f.fmt.pix.pixelformat = V4L2_PIX_FMT_GREY;
    f.fmt.pix.field = V4L2_FIELD_NONE;
    if ((r = xioctl(c->fd, VIDIOC_S_FMT, &f))) return r;

    struct v4l2_requestbuffers rb = {
        .count = MAX_BUFS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
    if ((r = xioctl(c->fd, VIDIOC_REQBUFS, &rb))) return r;
    if (rb.count < 2) return -ENOMEM;

    /* The driver may substitute a format, and another process can change it until
     * buffers exist. Read it back now that it is locked; accept only what was asked for. */
    memset(&f, 0, sizeof f);
    f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if ((r = xioctl(c->fd, VIDIOC_G_FMT, &f))) return r;
    if (f.fmt.pix.pixelformat != V4L2_PIX_FMT_GREY || f.fmt.pix.width != c->width ||
        f.fmt.pix.height != c->height || f.fmt.pix.field != V4L2_FIELD_NONE ||
        f.fmt.pix.bytesperline < c->width ||
        f.fmt.pix.sizeimage < (uint64_t)f.fmt.pix.bytesperline * c->height)
        return -EPROTO;
    c->stride = f.fmt.pix.bytesperline;
    c->size = c->stride * c->height;

    uint32_t count = rb.count < MAX_BUFS ? rb.count : MAX_BUFS;

    for (uint32_t i = 0; i < count; i++) {
        struct v4l2_buffer b = {
            .index = i, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
        if ((r = xioctl(c->fd, VIDIOC_QUERYBUF, &b))) return r;
        if (b.length < c->size) return -EPROTO;
        void *p = mmap(NULL, b.length, PROT_READ, MAP_SHARED, c->fd, b.m.offset);
        if (p == MAP_FAILED) return -errno;
        c->bufs[i].ptr = p;
        c->bufs[i].len = b.length;
        c->nbufs = i + 1;
        if ((r = xioctl(c->fd, VIDIOC_QBUF, &b))) return r;
    }

    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if ((r = xioctl(c->fd, VIDIOC_STREAMON, &type))) return r;
    c->streaming = 1;
    /* Device numbers can be reused during hotplug, so check identity again on the live stream. */
    return check_usb_id(c->fd, vid, pid);
}

/* 1 if /dev/videoN is stream `index` of this USB camera, read from sysfs without opening it: just
 * opening a camera node powers the camera up, and setting it up changes the other streams.
 * Only a hint about what to open. kindred_cam_open checks the opened device itself. */
int32_t kindred_cam_candidate(uint32_t n, uint32_t vid, uint32_t pid, uint32_t index)
{
    char dir[64];
    unsigned v, p, i;
    snprintf(dir, sizeof dir, "/sys/class/video4linux/video%u", n);
    return read_number(dir, "index", "%4u", &i) == 0 && i == index &&
           read_number(dir, "device/../idVendor", "%4x", &v) == 0 && v == vid &&
           read_number(dir, "device/../idProduct", "%4x", &p) == 0 && p == pid;
}

int32_t kindred_cam_open(const uint8_t *path, size_t path_len, uint32_t vid, uint32_t pid,
                         uint32_t width, uint32_t height, uint64_t *out)
{
    *out = 0;
    char p[PATH_MAX];
    if (path_len == 0 || path_len >= sizeof p || memchr(path, 0, path_len)) return -EINVAL;
    if (width == 0 || height == 0 || width > 4096 || height > 4096) return -EINVAL;
    memcpy(p, path, path_len);
    p[path_len] = '\0';

    struct cam *c = calloc(1, sizeof *c);
    if (!c) return -ENOMEM;
    c->width = width;
    c->height = height;
    c->fd = open(p, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    int r = c->fd < 0 ? -errno : setup(c, vid, pid);
    if (r) {
        kindred_cam_close((uint64_t)(uintptr_t)c);
        return r;
    }
    *out = (uint64_t)(uintptr_t)c;
    return 0;
}

/* Copy the next good frame, tightly packed, into out (width * height bytes).
 * timeout_ms bounds the whole call, including skipped corrupt frames, except for
 * time the driver itself spends inside an ioctl. */
int32_t kindred_cam_next(uint64_t handle, uint8_t *out, size_t out_len, int32_t timeout_ms,
                         uint32_t *sequence, uint64_t *time_us)
{
    struct cam *c = (struct cam *)(uintptr_t)handle;
    if (!c) return -EBADF;
    if (out_len != (size_t)c->width * c->height || timeout_ms < 0) return -EINVAL;
    int64_t deadline = now_ms() + timeout_ms;

    for (;;) {
        int64_t left = deadline - now_ms();
        if (left < 0) return -ETIMEDOUT;
        struct pollfd pfd = { .fd = c->fd, .events = POLLIN };
        int n = poll(&pfd, 1, (int)left);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (n == 0) return -ETIMEDOUT;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return -ENODEV;

        struct v4l2_buffer b = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
        if (ioctl(c->fd, VIDIOC_DQBUF, &b) < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            return -errno;
        }
        if (b.index >= c->nbufs) return -EPROTO;
        /* Freshness is judged against this clock, so any other one is useless. */
        if ((b.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) != V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC) return -EPROTO;

        int late = now_ms() > deadline;
        int good = !late && !(b.flags & V4L2_BUF_FLAG_ERROR) && b.bytesused >= c->size;
        if (good) {
            const uint8_t *src = c->bufs[b.index].ptr;
            for (uint32_t y = 0; y < c->height; y++)
                memcpy(out + (size_t)y * c->width, src + (size_t)y * c->stride, c->width);
            *sequence = b.sequence;
            *time_us = (uint64_t)b.timestamp.tv_sec * 1000000u + (uint64_t)b.timestamp.tv_usec;
        }
        /* The copy is finished before the kernel gets the buffer back. */
        int r = xioctl(c->fd, VIDIOC_QBUF, &b);
        if (r) return r;
        if (late) return -ETIMEDOUT;
        if (good) return 0;
    }
}

/* 1 if /dev/videoN is an infrared stream of a USB camera: it offers 8-bit grey and nothing else.
 * Fills vid, pid, stream index, width and height, taking the largest size up to 640x640. Opens the
 * device but does not start it. 0 if it is something else or cannot be opened. */
int32_t kindred_cam_detect(uint32_t n, uint32_t *out, size_t len)
{
    char path[32], dir[64];
    unsigned v, p, i;
    if (len != 5) return -EINVAL;
    snprintf(dir, sizeof dir, "/sys/class/video4linux/video%u", n);
    if (read_number(dir, "index", "%4u", &i) || read_number(dir, "device/../idVendor", "%4x", &v) ||
        read_number(dir, "device/../idProduct", "%4x", &p))
        return 0;
    snprintf(path, sizeof path, "/dev/video%u", n);
    int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return 0;

    struct v4l2_capability cap = {0};
    int ok = check_usb_id(fd, v, p) == 0 && xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 &&
             strcmp((const char *)cap.driver, "uvcvideo") == 0 && (cap.device_caps & V4L2_CAP_VIDEO_CAPTURE);
    int grey = 0, other = 0;
    for (uint32_t k = 0; ok && k < 64; k++) {
        struct v4l2_fmtdesc d = { .index = k, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
        if (xioctl(fd, VIDIOC_ENUM_FMT, &d)) break;
        if (d.pixelformat == V4L2_PIX_FMT_GREY) grey = 1; else other = 1;
    }
    uint32_t w = 0, h = 0;
    for (uint32_t k = 0; ok && grey && !other && k < 64; k++) {
        struct v4l2_frmsizeenum s = { .index = k, .pixel_format = V4L2_PIX_FMT_GREY };
        if (xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &s) || s.type != V4L2_FRMSIZE_TYPE_DISCRETE) break;
        uint32_t sw = s.discrete.width, sh = s.discrete.height;
        if (sw >= 160 && sh >= 160 && sw <= 640 && sh <= 640 && sw * sh > w * h) w = sw, h = sh;
    }
    close(fd);
    if (!w) return 0;
    out[0] = v; out[1] = p; out[2] = i; out[3] = w; out[4] = h;
    return 1;
}
