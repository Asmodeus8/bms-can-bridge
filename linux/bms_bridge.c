#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "bridge.h"

static volatile sig_atomic_t running = 1;

static void on_signal(int sig)
{
    (void)sig;
    running = 0;
}

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static int open_can(const char *ifname)
{
    int s = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (s < 0) return -1;
    struct ifreq ifr = {0};
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    if (ioctl(s, SIOCGIFINDEX, &ifr) < 0) {
        close(s);
        return -1;
    }
    struct sockaddr_can addr = {.can_family = AF_CAN, .can_ifindex = ifr.ifr_ifindex};
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) < 0) {
        close(s);
        return -1;
    }
    struct can_filter f = {.can_id = PYLON_ID_INVERTER, .can_mask = CAN_SFF_MASK};
    setsockopt(s, SOL_CAN_RAW, CAN_RAW_FILTER, &f, sizeof f);
    fcntl(s, F_SETFL, O_NONBLOCK);
    return s;
}

static int open_uart(const char *path)
{
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return -1;
    struct termios t;
    if (tcgetattr(fd, &t) == 0) {
        cfmakeraw(&t);
        cfsetispeed(&t, B9600);
        cfsetospeed(&t, B9600);
        t.c_cflag |= CLOCAL | CREAD;
        tcsetattr(fd, TCSANOW, &t);
    }
    tcflush(fd, TCIOFLUSH);
    return fd;
}

static void usage(const char *argv0)
{
    fprintf(stderr, "usage: %s -c <can-if> -u <uart> [-n cells] [-C max-charge-A] [-D max-discharge-A] [-A absorb-seconds]\n", argv0);
}

int main(int argc, char **argv)
{
    const char *can_if = NULL, *uart = NULL;
    int cells = 16;
    float max_c = 100, max_d = 120, absorb_s = 60;
    int opt;
    while ((opt = getopt(argc, argv, "c:u:n:C:D:A:h")) != -1) {
        switch (opt) {
        case 'c': can_if = optarg; break;
        case 'u': uart = optarg; break;
        case 'n': cells = atoi(optarg); break;
        case 'C': max_c = strtof(optarg, NULL); break;
        case 'D': max_d = strtof(optarg, NULL); break;
        case 'A': absorb_s = strtof(optarg, NULL); break;
        default: usage(argv[0]); return 2;
        }
    }
    if (!can_if || !uart || cells < 4 || cells > 24) {
        usage(argv[0]);
        return 2;
    }
    int can = open_can(can_if);
    if (can < 0) {
        fprintf(stderr, "can %s: %s\n", can_if, strerror(errno));
        return 1;
    }
    int ser = open_uart(uart);
    if (ser < 0) {
        fprintf(stderr, "uart %s: %s\n", uart, strerror(errno));
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    setvbuf(stdout, NULL, _IOLBF, 0);

    limits_cfg_t cfg;
    limits_default(&cfg, (uint8_t)cells, max_c, max_d);
    cfg.absorb_ms = (uint32_t)(absorb_s * 1000);
    static bridge_t b;
    bridge_init(&b, &cfg, now_ms());
    fprintf(stderr, "bms-bridge: %s <-> %s, %d cells, %.0f/%.0f A\n", uart, can_if, cells, max_c, max_d);

    while (running) {
        struct pollfd p[2] = {{.fd = ser, .events = POLLIN}, {.fd = can, .events = POLLIN}};
        poll(p, 2, 10);
        uint32_t t = now_ms();
        if (p[0].revents & POLLIN) {
            uint8_t buf[64];
            ssize_t n = read(ser, buf, sizeof buf);
            if (n > 0) bridge_uart_rx(&b, buf, (size_t)n, t);
        }
        if (p[1].revents & POLLIN) {
            struct can_frame cf;
            while (read(can, &cf, sizeof cf) == (ssize_t)sizeof cf) {
                can_frame_t f = {.id = cf.can_id & CAN_SFF_MASK, .len = cf.len};
                memcpy(f.data, cf.data, sizeof f.data);
                bridge_can_rx(&b, &f, t);
            }
        }
        uint8_t req[DALY_FRAME_LEN];
        if (bridge_poll(&b, t, req) && write(ser, req, sizeof req) != (ssize_t)sizeof req) {
            fprintf(stderr, "uart write: %s\n", strerror(errno));
        }
        can_frame_t out[PYLON_FRAMES];
        int n = bridge_tick(&b, t, out);
        for (int i = 0; i < n; i++) {
            struct can_frame cf = {.can_id = out[i].id, .len = out[i].len};
            memcpy(cf.data, out[i].data, out[i].len);
            if (write(can, &cf, sizeof cf) != (ssize_t)sizeof cf) fprintf(stderr, "can write: %s\n", strerror(errno));
        }
        if (n) {
            char json[512];
            bridge_json(&b, t, json, sizeof json);
            puts(json);
        }
    }
    close(ser);
    close(can);
    return 0;
}
