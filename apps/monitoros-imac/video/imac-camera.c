/*
 * monitorOS iMac camera bridge.
 *
 * Serves one V4L2 camera to one client over TCP. The camera is opened only
 * while a client is connected, so the camera light stays off otherwise.
 *
 * Wire format, per frame: a 48 byte big-endian header, then the payload.
 *   0  magic        "MOSCAM01"
 *   8  header_size  u32 (48)
 *  12  frame_id     u64
 *  20  timestamp_ns u64 (CLOCK_MONOTONIC capture time on the iMac)
 *  28  width        u32
 *  32  height       u32
 *  36  codec        u32 (1 = MJPEG, 2 = YUYV 4:2:2 packed)
 *  40  stride       u32 (bytes per row for YUYV, 0 for MJPEG)
 *  44  payload_size u32
 */
#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define CAMERA_MAGIC "MOSCAM01"
#define CAMERA_HEADER_SIZE 48u
#define CAMERA_CODEC_MJPEG 1u
#define CAMERA_CODEC_YUYV 2u
#define CAMERA_MAX_PAYLOAD (16u * 1024u * 1024u)
#define CAMERA_BUFFERS 4u
#define DEFAULT_BIND "[::]:5205"
#define DEFAULT_DEVICE "/dev/video0"
#define DEFAULT_INTERFACE "thunderbolt0"

struct camera_header {
    uint64_t frame_id;
    uint64_t timestamp_ns;
    uint32_t width;
    uint32_t height;
    uint32_t codec;
    uint32_t stride;
    uint32_t payload_size;
};

struct options {
    const char *device;
    const char *bind;
    const char *interface; /* NULL or "" accepts any peer */
    uint32_t width;
    uint32_t height;
    uint32_t fps;
};

struct mapped_buffer {
    void *start;
    size_t length;
};

static volatile sig_atomic_t stop_requested = 0;

static void handle_signal(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static void write_be32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4u; ++i) {
        bytes[i] = (uint8_t)(value >> ((3u - i) * 8u));
    }
}

static void write_be64(uint8_t *bytes, uint64_t value)
{
    for (unsigned i = 0; i < 8u; ++i) {
        bytes[i] = (uint8_t)(value >> ((7u - i) * 8u));
    }
}

static uint32_t read_be32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

static uint64_t read_be64(const uint8_t *bytes)
{
    uint64_t value = 0u;
    for (unsigned i = 0; i < 8u; ++i) {
        value = (value << 8) | bytes[i];
    }
    return value;
}

static void encode_header(const struct camera_header *header,
                          uint8_t bytes[CAMERA_HEADER_SIZE])
{
    memcpy(bytes, CAMERA_MAGIC, 8u);
    write_be32(bytes + 8, CAMERA_HEADER_SIZE);
    write_be64(bytes + 12, header->frame_id);
    write_be64(bytes + 20, header->timestamp_ns);
    write_be32(bytes + 28, header->width);
    write_be32(bytes + 32, header->height);
    write_be32(bytes + 36, header->codec);
    write_be32(bytes + 40, header->stride);
    write_be32(bytes + 44, header->payload_size);
}

/* The receiver uses the same rules; kept here for the self-test contract. */
static int decode_header(const uint8_t bytes[CAMERA_HEADER_SIZE],
                         struct camera_header *header)
{
    if (memcmp(bytes, CAMERA_MAGIC, 8u) != 0 ||
        read_be32(bytes + 8) != CAMERA_HEADER_SIZE) {
        return -1;
    }
    header->frame_id = read_be64(bytes + 12);
    header->timestamp_ns = read_be64(bytes + 20);
    header->width = read_be32(bytes + 28);
    header->height = read_be32(bytes + 32);
    header->codec = read_be32(bytes + 36);
    header->stride = read_be32(bytes + 40);
    header->payload_size = read_be32(bytes + 44);
    if (header->width == 0u || header->height == 0u ||
        header->payload_size == 0u ||
        header->payload_size > CAMERA_MAX_PAYLOAD) {
        return -1;
    }
    if (header->codec == CAMERA_CODEC_YUYV) {
        return header->stride >= header->width * 2u &&
                       (uint64_t)header->stride * header->height ==
                           header->payload_size
                   ? 0
                   : -1;
    }
    return header->codec == CAMERA_CODEC_MJPEG && header->stride == 0u ? 0 : -1;
}

/* Native MJPEG first (small, the camera did the work), then raw YUYV. */
static uint32_t choose_pixel_format(const uint32_t *formats, size_t count)
{
    const uint32_t preferred[] = {V4L2_PIX_FMT_MJPEG, V4L2_PIX_FMT_YUYV};
    for (size_t p = 0; p < sizeof(preferred) / sizeof(preferred[0]); ++p) {
        for (size_t i = 0; i < count; ++i) {
            if (formats[i] == preferred[p]) {
                return preferred[p];
            }
        }
    }
    return 0u;
}

/* monitorOS sources connect over IPv6 link-local on the Thunderbolt link. */
static bool peer_allowed(const struct sockaddr_in6 *peer,
                         unsigned interface_index)
{
    if (interface_index == 0u) {
        return true;
    }
    return peer->sin6_family == AF_INET6 &&
           IN6_IS_ADDR_LINKLOCAL(&peer->sin6_addr) &&
           peer->sin6_scope_id == interface_index;
}

static int xioctl(int fd, unsigned long request, void *argument)
{
    int result;
    do {
        result = ioctl(fd, request, argument);
    } while (result < 0 && errno == EINTR);
    return result;
}

static uint64_t monotonic_nanos(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
}

static int send_all(int fd, const void *data, size_t length)
{
    const uint8_t *bytes = data;
    while (length > 0u) {
        const ssize_t sent = send(fd, bytes, length, MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR && !stop_requested) {
                continue;
            }
            return -1;
        }
        bytes += sent;
        length -= (size_t)sent;
    }
    return 0;
}

static int create_listener(const char *bind_address)
{
    char host[NI_MAXHOST];
    const char *closing = bind_address[0] == '[' ? strchr(bind_address, ']') : NULL;
    if (closing == NULL || closing[1] != ':' || closing[2] == '\0' ||
        (size_t)(closing - bind_address - 1) >= sizeof(host)) {
        fprintf(stderr, "camera: invalid --bind %s; expected [IPv6]:PORT\n",
                bind_address);
        return -1;
    }
    memcpy(host, bind_address + 1, (size_t)(closing - bind_address - 1));
    host[closing - bind_address - 1] = '\0';

    const struct addrinfo hints = {
        .ai_family = AF_INET6,
        .ai_socktype = SOCK_STREAM,
        .ai_flags = AI_NUMERICHOST | AI_NUMERICSERV | AI_PASSIVE,
    };
    struct addrinfo *address = NULL;
    const int resolved = getaddrinfo(host, closing + 2, &hints, &address);
    if (resolved != 0) {
        fprintf(stderr, "camera: invalid --bind %s: %s\n", bind_address,
                gai_strerror(resolved));
        return -1;
    }

    const int fd = socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const int one = 1;
    if (fd < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) != 0 ||
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof(one)) != 0 ||
        bind(fd, address->ai_addr, address->ai_addrlen) != 0 ||
        listen(fd, 1) != 0) {
        fprintf(stderr, "camera: listen on %s failed: %s\n", bind_address,
                strerror(errno));
        if (fd >= 0) {
            close(fd);
        }
        freeaddrinfo(address);
        return -1;
    }
    freeaddrinfo(address);
    return fd;
}

static void close_camera(int fd, struct mapped_buffer *buffers, unsigned count)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    (void)xioctl(fd, VIDIOC_STREAMOFF, &type);
    for (unsigned i = 0; i < count; ++i) {
        if (buffers[i].start != NULL && buffers[i].start != MAP_FAILED) {
            munmap(buffers[i].start, buffers[i].length);
        }
    }
    close(fd);
}

/* Streams until the client goes away. Returns after closing the camera. */
static void stream_to_client(const struct options *options, int client_fd)
{
    const int fd = open(options->device, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "camera: open %s failed: %s\n", options->device,
                strerror(errno));
        return;
    }

    struct mapped_buffer buffers[CAMERA_BUFFERS] = {{0}};
    unsigned buffer_count = 0u;

    struct v4l2_capability capability = {0};
    if (xioctl(fd, VIDIOC_QUERYCAP, &capability) != 0 ||
        !(capability.device_caps & V4L2_CAP_VIDEO_CAPTURE) ||
        !(capability.device_caps & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "camera: %s is not a streaming capture device\n",
                options->device);
        close(fd);
        return;
    }

    uint32_t formats[64];
    size_t format_count = 0u;
    for (struct v4l2_fmtdesc description = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
         format_count < 64u && xioctl(fd, VIDIOC_ENUM_FMT, &description) == 0;
         ++description.index) {
        formats[format_count++] = description.pixelformat;
    }
    const uint32_t pixel_format = choose_pixel_format(formats, format_count);
    if (pixel_format == 0u) {
        fprintf(stderr, "camera: %s offers neither MJPEG nor YUYV\n",
                options->device);
        close(fd);
        return;
    }

    struct v4l2_format format = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    format.fmt.pix.width = options->width;
    format.fmt.pix.height = options->height;
    format.fmt.pix.pixelformat = pixel_format;
    format.fmt.pix.field = V4L2_FIELD_NONE;
    if (xioctl(fd, VIDIOC_S_FMT, &format) != 0 ||
        format.fmt.pix.pixelformat != pixel_format) {
        fprintf(stderr, "camera: VIDIOC_S_FMT failed: %s\n", strerror(errno));
        close(fd);
        return;
    }

    struct v4l2_streamparm parameters = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    parameters.parm.capture.timeperframe.numerator = 1u;
    parameters.parm.capture.timeperframe.denominator = options->fps;
    (void)xioctl(fd, VIDIOC_S_PARM, &parameters); /* best effort */

    struct v4l2_requestbuffers request = {
        .count = CAMERA_BUFFERS,
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .memory = V4L2_MEMORY_MMAP,
    };
    if (xioctl(fd, VIDIOC_REQBUFS, &request) != 0 || request.count == 0u) {
        fprintf(stderr, "camera: VIDIOC_REQBUFS failed: %s\n", strerror(errno));
        close(fd);
        return;
    }
    if (request.count > CAMERA_BUFFERS) {
        request.count = CAMERA_BUFFERS;
    }

    for (; buffer_count < request.count; ++buffer_count) {
        struct v4l2_buffer buffer = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
            .index = buffer_count,
        };
        if (xioctl(fd, VIDIOC_QUERYBUF, &buffer) != 0) {
            break;
        }
        buffers[buffer_count].length = buffer.length;
        buffers[buffer_count].start = mmap(NULL, buffer.length,
                                           PROT_READ | PROT_WRITE, MAP_SHARED,
                                           fd, buffer.m.offset);
        if (buffers[buffer_count].start == MAP_FAILED ||
            xioctl(fd, VIDIOC_QBUF, &buffer) != 0) {
            ++buffer_count;
            fprintf(stderr, "camera: buffer setup failed: %s\n", strerror(errno));
            close_camera(fd, buffers, buffer_count);
            return;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (buffer_count != request.count || xioctl(fd, VIDIOC_STREAMON, &type) != 0) {
        fprintf(stderr, "camera: VIDIOC_STREAMON failed: %s\n", strerror(errno));
        close_camera(fd, buffers, buffer_count);
        return;
    }

    const bool mjpeg = pixel_format == V4L2_PIX_FMT_MJPEG;
    printf("camera: streaming %s %ux%u %s to client\n", options->device,
           format.fmt.pix.width, format.fmt.pix.height, mjpeg ? "MJPEG" : "YUYV");
    fflush(stdout);

    uint64_t frame_id = 0u;
    while (!stop_requested) {
        struct pollfd descriptors[2] = {
            {.fd = fd, .events = POLLIN},
            {.fd = client_fd, .events = POLLRDHUP},
        };
        const int ready = poll(descriptors, 2, 2000);
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready <= 0) {
            fprintf(stderr, "camera: no frame within 2s\n");
            break;
        }
        if (descriptors[1].revents & (POLLRDHUP | POLLHUP | POLLERR)) {
            break;
        }
        if (!(descriptors[0].revents & POLLIN)) {
            continue;
        }

        struct v4l2_buffer buffer = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
        };
        if (xioctl(fd, VIDIOC_DQBUF, &buffer) != 0) {
            if (errno == EAGAIN) {
                continue;
            }
            fprintf(stderr, "camera: VIDIOC_DQBUF failed: %s\n", strerror(errno));
            break;
        }

        const struct camera_header header = {
            .frame_id = frame_id++,
            .timestamp_ns = monotonic_nanos(),
            .width = format.fmt.pix.width,
            .height = format.fmt.pix.height,
            .codec = mjpeg ? CAMERA_CODEC_MJPEG : CAMERA_CODEC_YUYV,
            .stride = mjpeg ? 0u : format.fmt.pix.bytesperline,
            .payload_size = mjpeg ? buffer.bytesused
                                  : format.fmt.pix.bytesperline *
                                        format.fmt.pix.height,
        };
        uint8_t bytes[CAMERA_HEADER_SIZE];
        encode_header(&header, bytes);
        struct camera_header check;
        const bool valid = buffer.index < buffer_count &&
                           header.payload_size <= buffers[buffer.index].length &&
                           decode_header(bytes, &check) == 0;
        const bool sent = !valid || (send_all(client_fd, bytes, sizeof(bytes)) == 0 &&
                                     send_all(client_fd, buffers[buffer.index].start,
                                              header.payload_size) == 0);
        if (xioctl(fd, VIDIOC_QBUF, &buffer) != 0 || !sent) {
            break;
        }
    }

    close_camera(fd, buffers, buffer_count);
    printf("camera: client gone after %llu frames; camera closed\n",
           (unsigned long long)frame_id);
    fflush(stdout);
}

static int self_test(void)
{
    const struct camera_header original = {
        .frame_id = 7u, .timestamp_ns = 123456789u, .width = 1280u,
        .height = 720u, .codec = CAMERA_CODEC_YUYV, .stride = 2560u,
        .payload_size = 2560u * 720u,
    };
    uint8_t bytes[CAMERA_HEADER_SIZE];
    encode_header(&original, bytes);
    struct camera_header decoded;
    if (decode_header(bytes, &decoded) != 0 ||
        decoded.frame_id != original.frame_id ||
        decoded.timestamp_ns != original.timestamp_ns ||
        decoded.width != original.width || decoded.height != original.height ||
        decoded.codec != original.codec || decoded.stride != original.stride ||
        decoded.payload_size != original.payload_size ||
        memcmp(bytes, "MOSCAM01\x00\x00\x00\x30", 12u) != 0) {
        fputs("camera self-test failed: header round trip\n", stderr);
        return 1;
    }

    struct camera_header bad = original;
    bad.stride = 100u;
    encode_header(&bad, bytes);
    if (decode_header(bytes, &decoded) == 0) {
        fputs("camera self-test failed: short YUYV stride accepted\n", stderr);
        return 1;
    }
    bad = original;
    bad.codec = CAMERA_CODEC_MJPEG;
    bad.stride = 0u;
    bad.payload_size = CAMERA_MAX_PAYLOAD + 1u;
    encode_header(&bad, bytes);
    if (decode_header(bytes, &decoded) == 0) {
        fputs("camera self-test failed: oversized payload accepted\n", stderr);
        return 1;
    }
    bytes[0] = 'X';
    bad.payload_size = 1000u;
    encode_header(&bad, bytes);
    bytes[7] = '2';
    if (decode_header(bytes, &decoded) == 0) {
        fputs("camera self-test failed: wrong magic accepted\n", stderr);
        return 1;
    }

    const uint32_t both[] = {V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_MJPEG};
    const uint32_t yuyv[] = {V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_YUYV};
    const uint32_t none[] = {V4L2_PIX_FMT_NV12};
    if (choose_pixel_format(both, 2) != V4L2_PIX_FMT_MJPEG ||
        choose_pixel_format(yuyv, 2) != V4L2_PIX_FMT_YUYV ||
        choose_pixel_format(none, 1) != 0u) {
        fputs("camera self-test failed: format preference\n", stderr);
        return 1;
    }

    struct sockaddr_in6 peer = {.sin6_family = AF_INET6, .sin6_scope_id = 5u};
    inet_pton(AF_INET6, "fe80::1", &peer.sin6_addr);
    struct sockaddr_in6 other = peer;
    other.sin6_scope_id = 2u;
    struct sockaddr_in6 global = peer;
    inet_pton(AF_INET6, "2001:db8::1", &global.sin6_addr);
    if (!peer_allowed(&peer, 5u) || peer_allowed(&other, 5u) ||
        peer_allowed(&global, 5u) || !peer_allowed(&global, 0u)) {
        fputs("camera self-test failed: interface scope filter\n", stderr);
        return 1;
    }

    puts("imac-camera self-test passed");
    return 0;
}

static int parse_u32(const char *text, uint32_t minimum, uint32_t maximum,
                     uint32_t *out)
{
    char *end = NULL;
    errno = 0;
    const unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < minimum ||
        value > maximum) {
        return -1;
    }
    *out = (uint32_t)value;
    return 0;
}

static void usage(const char *program)
{
    printf("usage: %s [--device PATH] [--bind [IPv6]:PORT] [--interface NAME|any]\n"
           "          [--width N] [--height N] [--fps N] [--self-test]\n\n"
           "serves a V4L2 camera as MOSCAM01 frames (MJPEG or YUYV)\n"
           "defaults: %s %s %s 1280x720@30\n"
           "--interface limits clients to IPv6 link-local peers on that link\n",
           program, DEFAULT_DEVICE, DEFAULT_BIND, DEFAULT_INTERFACE);
}

int main(int argc, char **argv)
{
    struct options options = {
        .device = DEFAULT_DEVICE,
        .bind = DEFAULT_BIND,
        .interface = DEFAULT_INTERFACE,
        .width = 1280u,
        .height = 720u,
        .fps = 30u,
    };

    for (int i = 1; i < argc; ++i) {
        const char *argument = argv[i];
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        int parsed = 0;
        if (strcmp(argument, "--self-test") == 0) {
            return self_test();
        } else if (strcmp(argument, "--help") == 0 || strcmp(argument, "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (value == NULL) {
            parsed = -1;
        } else if (strcmp(argument, "--device") == 0) {
            options.device = value;
        } else if (strcmp(argument, "--bind") == 0) {
            options.bind = value;
        } else if (strcmp(argument, "--interface") == 0) {
            options.interface = strcmp(value, "any") == 0 ? NULL : value;
        } else if (strcmp(argument, "--width") == 0) {
            parsed = parse_u32(value, 16u, 7680u, &options.width);
        } else if (strcmp(argument, "--height") == 0) {
            parsed = parse_u32(value, 16u, 4320u, &options.height);
        } else if (strcmp(argument, "--fps") == 0) {
            parsed = parse_u32(value, 1u, 120u, &options.fps);
        } else {
            parsed = -1;
        }
        if (parsed != 0) {
            fprintf(stderr, "camera: invalid argument %s\n", argument);
            usage(argv[0]);
            return 64;
        }
        ++i;
    }

    struct sigaction action = {.sa_handler = handle_signal};
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    const int listener = create_listener(options.bind);
    if (listener < 0) {
        return 1;
    }
    printf("camera: listening on %s for %s (clients on %s), camera idle\n",
           options.bind, options.device,
           options.interface != NULL ? options.interface : "any interface");
    fflush(stdout);

    while (!stop_requested) {
        struct sockaddr_in6 peer = {0};
        socklen_t peer_length = sizeof(peer);
        const int client = accept4(listener, (struct sockaddr *)&peer,
                                   &peer_length, SOCK_CLOEXEC);
        if (client < 0) {
            if (errno != EINTR) {
                fprintf(stderr, "camera: accept failed: %s\n", strerror(errno));
            }
            continue;
        }

        /* Resolve per connection: thunderbolt0 comes and goes with the cable. */
        const unsigned index = options.interface != NULL
                                   ? if_nametoindex(options.interface)
                                   : 0u;
        if (options.interface != NULL && (index == 0u || !peer_allowed(&peer, index))) {
            fprintf(stderr, "camera: refused client not on %s link-local\n",
                    options.interface);
            close(client);
            continue;
        }

        /* A stalled receiver must not hold the camera open forever. */
        const struct timeval timeout = {.tv_sec = 2};
        (void)setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        stream_to_client(&options, client);
        close(client);
    }

    close(listener);
    return 0;
}
