/*
 * rkisp1-3a: minimal auto exposure and auto white balance for rkisp1 cameras
 * used through plain V4L2 (no libcamera), e.g. Sailfish OS on PinePhone Pro.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * usage: WIDTH=w HEIGHT=h [TARGET=42] [VERBOSE=1] rkisp1-3a STATS PARAMS SENSOR
 * WIDTH and HEIGHT are the sensor size at the ISP input.
 *
 * It keeps the ISP statistics and parameters nodes open and sleeps until some
 * application streams from the matching capture node.
 */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/videodev2.h>
#include <linux/v4l2-controls.h>
#include <linux/rkisp1-config.h>

#define NBUF 4
#define MAX_SLOW 1              /* 1 keeps the full frame rate; 2 allows half of it in the dark */
#define AE_TARGET 42.0          /* linear mean, 0..255; override with TARGET */
#define MAX_DIGITAL 3.0         /* extra digital gain once everything else is used up */

struct node { int fd; enum v4l2_buf_type type; void *mem[NBUF]; };

static int xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do r = ioctl(fd, req, arg); while (r < 0 && errno == EINTR);
    return r;
}

static void die(const char *what) { perror(what); exit(1); }

static void open_node(struct node *n, const char *path, enum v4l2_buf_type type)
{
    struct v4l2_requestbuffers rb = { .count = NBUF, .type = type, .memory = V4L2_MEMORY_MMAP };

    n->type = type;
    n->fd = open(path, O_RDWR | O_NONBLOCK);
    if (n->fd < 0) die(path);
    if (xioctl(n->fd, VIDIOC_REQBUFS, &rb) < 0 || rb.count < NBUF) die("REQBUFS");
    for (unsigned i = 0; i < NBUF; i++) {
        struct v4l2_buffer b = { .index = i, .type = type, .memory = V4L2_MEMORY_MMAP };
        if (xioctl(n->fd, VIDIOC_QUERYBUF, &b) < 0) die("QUERYBUF");
        n->mem[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, n->fd, b.m.offset);
        if (n->mem[i] == MAP_FAILED) die("mmap");
    }
}

static int queue(struct node *n, unsigned i, unsigned used)
{
    struct v4l2_buffer b = { .index = i, .type = n->type, .memory = V4L2_MEMORY_MMAP, .bytesused = used };
    return xioctl(n->fd, VIDIOC_QBUF, &b);
}

static int dequeue(struct node *n)
{
    struct v4l2_buffer b = { .type = n->type, .memory = V4L2_MEMORY_MMAP };
    return xioctl(n->fd, VIDIOC_DQBUF, &b) < 0 ? -1 : (int)b.index;
}

static double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

struct sensor {
    int fd, smia;               /* smia: gain = 512 / (512 - code) */
    int exp_min, exp_max, gain_min, gain_max;
    int dgain;                  /* digital gain code for 1x, 0 if unsupported */
    int vblank, vblank_max;     /* default blanking, raised in the dark */
};

static void set_ctrl(int fd, unsigned id, int value)
{
    struct v4l2_control c = { .id = id, .value = value };
    xioctl(fd, VIDIOC_S_CTRL, &c);
}

static void sensor_range(struct sensor *s)
{
    struct v4l2_queryctrl q = { .id = V4L2_CID_VBLANK };
    if (xioctl(s->fd, VIDIOC_QUERYCTRL, &q) == 0) {
        s->vblank = q.default_value; s->vblank_max = q.maximum;
        set_ctrl(s->fd, V4L2_CID_VBLANK, s->vblank);    /* also resets the exposure range */
    }
    memset(&q, 0, sizeof q);
    q.id = V4L2_CID_EXPOSURE;
    if (xioctl(s->fd, VIDIOC_QUERYCTRL, &q) < 0) die("exposure control");
    s->exp_min = q.minimum; s->exp_max = q.maximum;
    memset(&q, 0, sizeof q);
    q.id = V4L2_CID_ANALOGUE_GAIN;
    if (xioctl(s->fd, VIDIOC_QUERYCTRL, &q) < 0) die("gain control");
    s->gain_max = q.maximum;
    struct v4l2_queryctrl d = { .id = V4L2_CID_DIGITAL_GAIN };
    if (xioctl(s->fd, VIDIOC_QUERYCTRL, &d) == 0 && d.maximum >= d.default_value * MAX_DIGITAL)
        s->dgain = d.default_value;
    s->smia = q.maximum < 512;
    s->gain_min = s->smia ? 0 : q.minimum > 0 ? q.minimum : q.default_value;
}

static double analogue_max(const struct sensor *s)
{
    return s->smia ? 512.0 / (512 - s->gain_max) : (double)s->gain_max / s->gain_min;
}

/* longest exposure: up to MAX_SLOW frame times */
static int max_lines(const struct sensor *s)
{
    int extra = s->vblank_max - s->vblank;
    return s->exp_max + (extra < s->exp_max * (MAX_SLOW - 1) ? extra : s->exp_max * (MAX_SLOW - 1));
}

static double max_gain(const struct sensor *s)
{
    return analogue_max(s) * (s->dgain ? MAX_DIGITAL : 1.0);
}

static void apply_exposure(const struct sensor *s, double total)
{
    double lines = clamp(total, s->exp_min, s->exp_max);
    /* gain first, up to 4x, then a slower frame rate, then the remaining gain */
    if (total > s->exp_max * 4.0)
        lines = clamp(total / 4.0, s->exp_max, max_lines(s));
    set_ctrl(s->fd, V4L2_CID_VBLANK, s->vblank + (lines > s->exp_max ? (int)lround(lines) - s->exp_max : 0));
    double wanted = clamp(total / lines, 1.0, max_gain(s));
    double gain = clamp(wanted, 1.0, analogue_max(s));
    int code = s->smia ? (int)lround(512 - 512 / gain) : (int)lround(gain * s->gain_min);
    set_ctrl(s->fd, V4L2_CID_EXPOSURE, (int)lround(lines));
    set_ctrl(s->fd, V4L2_CID_ANALOGUE_GAIN, code);
    if (s->dgain) set_ctrl(s->fd, V4L2_CID_DIGITAL_GAIN, (int)lround(s->dgain * wanted / gain));
}

static void fill_params(struct rkisp1_params_cfg *p, int w, int h, double r, double b)
{
    static const int seg[16] = { 64, 64, 64, 64, 128, 128, 128, 128,
                                 256, 256, 256, 512, 512, 512, 512, 512 };
    struct rkisp1_cif_isp_window win = { .h_offs = 0, .v_offs = 0, .h_size = w, .v_size = h };
    unsigned mods = RKISP1_CIF_ISP_MODULE_BLS | RKISP1_CIF_ISP_MODULE_AWB_GAIN
                  | RKISP1_CIF_ISP_MODULE_GOC | RKISP1_CIF_ISP_MODULE_AWB | RKISP1_CIF_ISP_MODULE_AEC;
    int x = 0;

    memset(p, 0, sizeof *p);
    p->module_en_update = p->module_ens = p->module_cfg_update = mods;

    /* black level 64 at 10 bits, expressed at 12 bits */
    p->others.bls_config.fixed_val.r = p->others.bls_config.fixed_val.b = 256;
    p->others.bls_config.fixed_val.gr = p->others.bls_config.fixed_val.gb = 256;

    p->others.awb_gain_config.gain_red = (int)lround(256 * r);
    p->others.awb_gain_config.gain_blue = (int)lround(256 * b);
    p->others.awb_gain_config.gain_green_r = p->others.awb_gain_config.gain_green_b = 256;

    p->others.goc_config.mode = RKISP1_CIF_ISP_GOC_MODE_LOGARITHMIC;
    for (int i = 0; i < RKISP1_CIF_ISP_GAMMA_OUT_MAX_SAMPLES_V10; i++) {
        p->others.goc_config.gamma_y[i] = (int)lround(1023 * pow(x / 4096.0, 1 / 2.2));
        if (i < 16) x += seg[i];
    }

    p->meas.awb_meas_config.awb_wnd = win;
    p->meas.awb_meas_config.awb_mode = RKISP1_CIF_ISP_AWB_MODE_YCBCR;
    p->meas.awb_meas_config.min_y = 16;
    p->meas.awb_meas_config.max_y = 250;
    p->meas.awb_meas_config.max_csum = 250;
    p->meas.awb_meas_config.min_c = 16;
    p->meas.awb_meas_config.awb_ref_cr = p->meas.awb_meas_config.awb_ref_cb = 128;

    p->meas.aec_config.mode = RKISP1_CIF_ISP_EXP_MEASURING_MODE_1;
    p->meas.aec_config.autostop = RKISP1_CIF_ISP_EXP_CTRL_AUTOSTOP_0;
    p->meas.aec_config.meas_window = win;
}

int main(int argc, char **argv)
{
    struct node st, pa;
    struct sensor s = { 0 };
    double total, wr = 1.8, wb = 1.8;
    unsigned free_params = (1u << NBUF) - 1, frame = 0;
    double target = atof(getenv("TARGET") ?: "0");
    int verbose = getenv("VERBOSE") != NULL;

    if (argc != 4) { fprintf(stderr, "usage: %s STATS PARAMS SENSOR\n", argv[0]); return 2; }
    s.fd = open(argv[3], O_RDWR);
    if (s.fd < 0) die(argv[3]);
    sensor_range(&s);
    if (target <= 0) target = AE_TARGET;
    total = s.exp_max * 4.0;

    open_node(&st, argv[1], V4L2_BUF_TYPE_META_CAPTURE);
    open_node(&pa, argv[2], V4L2_BUF_TYPE_META_OUTPUT);
    for (unsigned i = 0; i < NBUF; i++)
        if (queue(&st, i, 0) < 0) die("QBUF stats");

    int w = atoi(getenv("WIDTH") ?: "0"), h = atoi(getenv("HEIGHT") ?: "0");
    if (w <= 0 || h <= 0) { fprintf(stderr, "WIDTH and HEIGHT must be set\n"); return 2; }

    fill_params(pa.mem[0], w, h, wr, wb);
    if (queue(&pa, 0, sizeof(struct rkisp1_params_cfg)) < 0) die("QBUF params");
    free_params &= ~1u;
    if (xioctl(pa.fd, VIDIOC_STREAMON, &pa.type) < 0) die("STREAMON params");
    if (xioctl(st.fd, VIDIOC_STREAMON, &st.type) < 0) die("STREAMON stats");
    apply_exposure(&s, total);

    for (;;) {
        struct pollfd pfd = { .fd = st.fd, .events = POLLIN };
        int i;

        if (poll(&pfd, 1, -1) < 0) { if (errno == EINTR) continue; die("poll"); }
        if ((i = dequeue(&st)) < 0) {
            if (errno == EAGAIN) { usleep(20000); continue; }
            die("DQBUF stats");
        }
        struct rkisp1_stat_buffer buf = *(struct rkisp1_stat_buffer *)st.mem[i];
        queue(&st, i, 0);
        frame++;

        if ((buf.meas_type & RKISP1_CIF_ISP_STAT_AUTOEXP) && frame % 4 == 0) {
            double sum = 0, weight = 0;
            for (int k = 0; k < RKISP1_CIF_ISP_AE_MEAN_MAX_V10; k++) {      /* 5x5 grid */
                int centre = k / 5 >= 1 && k / 5 <= 3 && k % 5 >= 1 && k % 5 <= 3;
                double wt = centre ? 3 : 1;
                sum += wt * buf.params.ae.exp_mean[k]; weight += wt;
            }
            double mean = sum / weight;
            double step = clamp(target / (mean > 1 ? mean : 1), 0.5, 2.0);
            if (step < 0.93 || step > 1.07) {
                total = clamp(total * pow(step, 0.6), s.exp_min, max_lines(&s) * max_gain(&s));
                apply_exposure(&s, total);
            }
            if (verbose && frame % 32 == 0)
                fprintf(stderr, "mean %.1f total %.0f wr %.2f wb %.2f\n", mean, total, wr, wb);
        }
        if ((buf.meas_type & RKISP1_CIF_ISP_STAT_AWB) && buf.params.awb.awb_mean[0].cnt > 100) {
            const struct rkisp1_cif_isp_awb_meas *m = &buf.params.awb.awb_mean[0];
            double y = 1.1636 * (m->mean_y_or_g - 16.0);
            double cb = m->mean_cb_or_b - 128.0, cr = m->mean_cr_or_r - 128.0;
            double r = (y - 0.0623 * cb + 1.6008 * cr) / wr;
            double g = y - 0.4045 * cb - 0.7949 * cr;
            double b = (y + 1.9912 * cb - 0.0250 * cr) / wb;
            if (r > 1 && g > 1 && b > 1) {
                wr += 0.1 * (clamp(g / r, 0.8, 3.9) - wr);
                wb += 0.1 * (clamp(g / b, 0.8, 3.9) - wb);
            }
        }
        while ((i = dequeue(&pa)) >= 0) free_params |= 1u << i;
        if (free_params) {
            i = __builtin_ctz(free_params);
            fill_params(pa.mem[i], w, h, wr, wb);
            if (queue(&pa, i, sizeof(struct rkisp1_params_cfg)) == 0) free_params &= ~(1u << i);
        }
    }
}
