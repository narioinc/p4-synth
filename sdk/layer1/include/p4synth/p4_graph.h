#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_graph.h
 * @brief Audio-Rate Modular DSP Patchbay & Node Graph (up to 12 nodes, 24 cables).
 *
 * Connects arbitrary Core 1 DSP node callbacks via additive audio sums,
 * audio-rate ring modulation, or audio-rate FM/modulation buses with zero alloc.
 */

#define P4_GRAPH_MAX_NODES 12
#define P4_GRAPH_MAX_CONNS 24

typedef enum {
    P4_CONN_ADD = 0,       /*!< Audio sum: dst_in += src_out * gain */
    P4_CONN_RING_MOD,      /*!< Audio-rate Ring Mod / AM: dst_in *= (1 - gain + gain * src_out) */
    P4_CONN_FM_MOD,        /*!< Audio-rate modulation bus: dst_mod += src_out * gain */
} p4_graph_conn_mode_t;

typedef void (*p4_graph_node_fn_t)(const float *in_l, const float *in_r,
                                   const float *mod_in,
                                   float *out_l, float *out_r,
                                   size_t n, void *user_ctx);

typedef struct {
    bool               used;
    char               name[20];
    p4_graph_node_fn_t fn;
    void              *user_ctx;
    float              in_l[P4_AUDIO_MAX_BLOCK_FRAMES];
    float              in_r[P4_AUDIO_MAX_BLOCK_FRAMES];
    float              mod_in[P4_AUDIO_MAX_BLOCK_FRAMES];
    float              out_l[P4_AUDIO_MAX_BLOCK_FRAMES];
    float              out_r[P4_AUDIO_MAX_BLOCK_FRAMES];
} p4_graph_node_t;

typedef struct {
    bool                 used;
    uint8_t              src_node;
    uint8_t              dst_node;
    p4_graph_conn_mode_t mode;
    float                gain;
} p4_graph_conn_t;

typedef struct {
    p4_graph_node_t nodes[P4_GRAPH_MAX_NODES];
    p4_graph_conn_t conns[P4_GRAPH_MAX_CONNS];
    int8_t          output_node;
} p4_graph_t;

/**
 * @brief Initialize an audio-rate modular DSP patchbay / node graph (zero-alloc on Core 1).
 */
void p4_graph_init(p4_graph_t *g);

/**
 * @brief Register a DSP node callback in the patchbay. Returns node ID (0..11) or -1.
 */
int  p4_graph_add_node(p4_graph_t *g, const char *name, p4_graph_node_fn_t fn, void *user_ctx);

/**
 * @brief Patch an audio-rate cable from src_node -> dst_node (ADD, RING_MOD, or FM_MOD).
 */
int  p4_graph_connect(p4_graph_t *g, uint8_t src_node, uint8_t dst_node,
                      p4_graph_conn_mode_t mode, float gain);

/**
 * @brief Remove a cable by connection index.
 */
void p4_graph_disconnect(p4_graph_t *g, uint8_t conn_idx);

/**
 * @brief Select which node drives the master stereo audio output.
 */
void p4_graph_set_output(p4_graph_t *g, uint8_t node_id);

/**
 * @brief Execute all nodes and audio-rate patch cables for one block on Core 1.
 */
void p4_graph_process(p4_graph_t *g, float *out_l, float *out_r, size_t n);

#ifdef __cplusplus
}
#endif
