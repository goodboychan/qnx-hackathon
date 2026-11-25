/*
 * udpblast: send UDP datagrams to the Pi at a fixed rate, from another Linux machine.
 * The same external traffic hits the Pi whichever OS it runs, so the network
 * interrupt and IP-stack load is identical for QNX and Linux.
 *
 *   cc -O2 -o udpblast tools/udpblast.c
 *   ./udpblast <ip> [-p port] [-r packets_per_s] [-s payload_bytes] [-d seconds]
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <ip> [-p port] [-r pps] [-s bytes] [-d seconds]\n", argv[0]);
        return 2;
    }
    const char *ip = argv[1];
    int port = 5005, size = 512, opt;
    double pps = 10000, seconds = 60;
    optind = 2;
    while ((opt = getopt(argc, argv, "p:r:s:d:")) != -1) {
        switch (opt) {
        case 'p': port = atoi(optarg); break;
        case 'r': pps = atof(optarg); break;
        case 's': size = atoi(optarg); break;
        case 'd': seconds = atof(optarg); break;
        default: return 2;
        }
    }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) };
    if (s < 0 || inet_pton(AF_INET, ip, &a.sin_addr) != 1) {
        fprintf(stderr, "bad address\n");
        return 1;
    }
    char *buf = calloc(1, size);
    const double start = now_s(), end = start + seconds;
    uint64_t sent = 0;
    double now = start;
    while (now < end) {
        if (sendto(s, buf, size, 0, (struct sockaddr *)&a, sizeof a) == size)
            sent++;
        const double due = start + (sent + 1) / pps;
        do {
            now = now_s();
        } while (now < due && now < end);
    }
    printf("udpblast: %llu packets, %.0f packets/s to %s:%d\n", (unsigned long long)sent, sent / (now - start), ip, port);
    return 0;
}
