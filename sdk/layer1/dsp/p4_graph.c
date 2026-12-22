#include "p4synth/p4_graph.h"

#include <stdio.h>
#include <string.h>

void p4_graph_init(p4_graph_t *g)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->output_node = -1;
}

int p4_graph_add_node(p4_graph_t *g, const char *name, p4_graph_node_fn_t fn, void *user_ctx)
{
    if (!g || !fn) return -1;
    for (int i = 0; i < P4_GRAPH_MAX_NODES; i++) {
        if (!g->nodes[i].used) {
            memset(&g->nodes[i], 0, sizeof(g->nodes[i]));
            g->nodes[i].used = true;
            snprintf(g->nodes[i].name, sizeof(g->nodes[i].name), "%.19s", name ? name : "node");
            g->nodes[i].fn = fn;
            g->nodes[i].user_ctx = user_ctx;
            return i;
        }
    }
    return -1;
}

int p4_graph_connect(p4_graph_t *g, uint8_t src_node, uint8_t dst_node,
                     p4_graph_conn_mode_t mode, float gain)
{
    if (!g || src_node >= P4_GRAPH_MAX_NODES || dst_node >= P4_GRAPH_MAX_NODES) return -1;
    if (!g->nodes[src_node].used || !g->nodes[dst_node].used) return -1;
    for (int i = 0; i < P4_GRAPH_MAX_CONNS; i++) {
        if (!g->conns[i].used) {
            g->conns[i] = (p4_graph_conn_t){
                .used = true,
                .src_node = src_node,
                .dst_node = dst_node,
                .mode = mode,
                .gain = gain,
            };
            return i;
        }
    }
    return -1;
}

void p4_graph_disconnect(p4_graph_t *g, uint8_t conn_idx)
{
    if (!g || conn_idx >= P4_GRAPH_MAX_CONNS) return;
    g->conns[conn_idx].used = false;
}

void p4_graph_set_output(p4_graph_t *g, uint8_t node_id)
{
    if (!g || node_id >= P4_GRAPH_MAX_NODES) return;
    g->output_node = (int8_t)node_id;
}

void p4_graph_process(p4_graph_t *g, float *out_l, float *out_r, size_t n)
{
    if (!g || !out_l || !out_r || n == 0 || n > P4_AUDIO_MAX_BLOCK_FRAMES) return;

    /* 1. Clear all node input/mod accumulators */
    for (int i = 0; i < P4_GRAPH_MAX_NODES; i++) {
        if (!g->nodes[i].used) continue;
        memset(g->nodes[i].in_l, 0, n * sizeof(float));
        memset(g->nodes[i].in_r, 0, n * sizeof(float));
        memset(g->nodes[i].mod_in, 0, n * sizeof(float));
    }

    /* 2. Execute nodes in topological index order (feedback cables use previous block's out) */
    for (int i = 0; i < P4_GRAPH_MAX_NODES; i++) {
        p4_graph_node_t *nd = &g->nodes[i];
        if (!nd->used || !nd->fn) continue;

        /* Gather all incoming cables targeting node i */
        for (int c = 0; c < P4_GRAPH_MAX_CONNS; c++) {
            const p4_graph_conn_t *cn = &g->conns[c];
            if (!cn->used || cn->dst_node != i) continue;
            const p4_graph_node_t *src = &g->nodes[cn->src_node];
            if (!src->used) continue;

            const float gain = cn->gain;
            if (cn->mode == P4_CONN_ADD) {
                for (size_t k = 0; k < n; k++) {
                    nd->in_l[k] += src->out_l[k] * gain;
                    nd->in_r[k] += src->out_r[k] * gain;
                }
            } else if (cn->mode == P4_CONN_RING_MOD) {
                for (size_t k = 0; k < n; k++) {
                    float m = 1.0f - gain + gain * src->out_l[k];
                    nd->in_l[k] *= m;
                    nd->in_r[k] *= m;
                }
            } else if (cn->mode == P4_CONN_FM_MOD) {
                for (size_t k = 0; k < n; k++) {
                    nd->mod_in[k] += src->out_l[k] * gain;
                }
            }
        }

        nd->fn(nd->in_l, nd->in_r, nd->mod_in, nd->out_l, nd->out_r, n, nd->user_ctx);
    }

    /* 3. Copy designated output node into master stereo buffer */
    if (g->output_node >= 0 && g->output_node < P4_GRAPH_MAX_NODES &&
        g->nodes[g->output_node].used) {
        memcpy(out_l, g->nodes[g->output_node].out_l, n * sizeof(float));
        memcpy(out_r, g->nodes[g->output_node].out_r, n * sizeof(float));
    }
}
