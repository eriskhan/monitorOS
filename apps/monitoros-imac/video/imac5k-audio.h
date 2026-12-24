#ifndef MONITOROS_IMAC5K_AUDIO_H
#define MONITOROS_IMAC5K_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct monitoros_audio_sink;
struct sockaddr_in6;

/* NULL interface: any peer. Otherwise only IPv6 link-local peers whose scope
 * is that interface (resolved per call; thunderbolt0 comes and goes). */
bool monitoros_peer_allowed(const struct sockaddr_in6 *peer,
                            const char *interface);

/* node_name: PipeWire node.name to play to, or NULL for the default sink. */
int monitoros_audio_sink_create(struct monitoros_audio_sink **out_sink,
                                const char *node_name,
                                const char *peer_interface);

/* Builds the ALSA PCM name; returns -1 for names that are not node.name safe. */
int monitoros_audio_pcm_device(const char *node_name,
                               char *out, size_t out_size);
void monitoros_audio_sink_destroy(struct monitoros_audio_sink *sink);

bool monitoros_audio_sink_master_pts(
    const struct monitoros_audio_sink *sink,
    uint64_t *source_pts_nanos);

double monitoros_audio_sink_buffer_error_ms(
    const struct monitoros_audio_sink *sink);

int monitoros_audio_self_test(void);

#endif
