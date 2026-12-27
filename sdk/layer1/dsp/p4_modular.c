#include "p4synth/p4_modular.h"
#include "p4synth/p4_fastmath.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"

p4_mod_graph_t *p4_modular_create(uint8_t num_voices)
{
    size_t sz = (sizeof(p4_mod_graph_t) + 63u) & ~63u;
    p4_mod_graph_t *g = (p4_mod_graph_t *)heap_caps_aligned_calloc(64, 1, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g) {
        g = (p4_mod_graph_t *)heap_caps_aligned_calloc(64, 1, sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (g) p4_modular_init(g, num_voices);
    return g;
}

void p4_modular_destroy(p4_mod_graph_t *g)
{
    if (g) heap_caps_free(g);
}

void p4_modular_init(p4_mod_graph_t *g, uint8_t num_voices)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    if (num_voices < 1) num_voices = 1;
    if (num_voices > P4_MOD_MAX_VOICES) num_voices = P4_MOD_MAX_VOICES;
    g->num_voices = num_voices;
    g->active_plan = 0;
    g->staging_plan = 1;
    for (int v = 0; v < P4_MOD_MAX_VOICES; v++) {
        g->voice_active[v] = (v == 0);
    }
}

int p4_modular_add_module(p4_mod_graph_t *g, const char *name, bool is_poly,
                      uint8_t num_in, uint8_t num_out,
                      p4_mod_fn_t fn, void *user_ctx)
{
    if (!g || !fn) return -1;
    if (num_in > P4_MOD_MAX_IN) num_in = P4_MOD_MAX_IN;
    if (num_out > P4_MOD_MAX_OUT) num_out = P4_MOD_MAX_OUT;
    for (int i = 0; i < P4_MOD_MAX_MODULES; i++) {
        if (!g->mods[i].used) {
            memset(&g->mods[i], 0, sizeof(g->mods[i]));
            g->mods[i].used = true;
            g->mods[i].is_poly = is_poly;
            snprintf(g->mods[i].name, sizeof(g->mods[i].name), "%.15s", name ? name : "MOD");
            g->mods[i].num_in = num_in;
            g->mods[i].num_out = num_out;
            g->mods[i].fn = fn;
            g->mods[i].user_ctx = user_ctx;
            return i;
        }
    }
    return -1;
}

int p4_modular_connect(p4_mod_graph_t *g, uint8_t src_mod, uint8_t src_port,
                   uint8_t dst_mod, uint8_t dst_port, float gain, uint8_t color_idx)
{
    if (!g || src_mod >= P4_MOD_MAX_MODULES || dst_mod >= P4_MOD_MAX_MODULES) return -1;
    if (!g->mods[src_mod].used || !g->mods[dst_mod].used) return -1;
    if (src_port >= g->mods[src_mod].num_out || dst_port >= g->mods[dst_mod].num_in) return -1;

    p4_mod_plan_t *st = &g->plans[g->staging_plan];
    /* Avoid duplicate cable on exact same jack pair; update gain instead */
    for (int i = 0; i < P4_MOD_MAX_CABLES; i++) {
        if (st->cables[i].used &&
            st->cables[i].src_mod == src_mod && st->cables[i].src_port == src_port &&
            st->cables[i].dst_mod == dst_mod && st->cables[i].dst_port == dst_port) {
            st->cables[i].gain = gain;
            st->cables[i].color_idx = color_idx;
            return i;
        }
    }

    for (int i = 0; i < P4_MOD_MAX_CABLES; i++) {
        if (!st->cables[i].used) {
            st->cables[i] = (p4_mod_cable_t){
                .used = true,
                .src_mod = src_mod,
                .src_port = src_port,
                .dst_mod = dst_mod,
                .dst_port = dst_port,
                .gain = gain,
                .color_idx = color_idx,
            };
            return i;
        }
    }
    return -1;
}

void p4_modular_disconnect(p4_mod_graph_t *g, int cable_idx)
{
    if (!g || cable_idx < 0 || cable_idx >= P4_MOD_MAX_CABLES) return;
    g->plans[g->staging_plan].cables[cable_idx].used = false;
}

void p4_modular_set_cable_gain(p4_mod_graph_t *g, int cable_idx, float gain)
{
    if (!g || cable_idx < 0 || cable_idx >= P4_MOD_MAX_CABLES) return;
    if (gain < -1.0f) gain = -1.0f;
    if (gain > 1.0f) gain = 1.0f;
    if (g->plans[g->staging_plan].cables[cable_idx].used) {
        g->plans[g->staging_plan].cables[cable_idx].gain = gain;
    }
}

void p4_modular_clear_cables(p4_mod_graph_t *g)
{
    if (!g) return;
    memset(g->plans[g->staging_plan].cables, 0, sizeof(g->plans[g->staging_plan].cables));
}

void p4_modular_commit(p4_mod_graph_t *g)
{
    if (!g) return;
    p4_mod_plan_t *st = &g->plans[g->staging_plan];

    /* Build adjacency and in-degree for Kahn's topological sort */
    bool adj[P4_MOD_MAX_MODULES][P4_MOD_MAX_MODULES];
    uint8_t indeg[P4_MOD_MAX_MODULES];
    bool visited[P4_MOD_MAX_MODULES];
    memset(adj, 0, sizeof(adj));
    memset(indeg, 0, sizeof(indeg));
    memset(visited, 0, sizeof(visited));

    uint8_t cnt = 0;
    for (int i = 0; i < P4_MOD_MAX_CABLES; i++) {
        const p4_mod_cable_t *c = &st->cables[i];
        if (!c->used) continue;
        cnt++;
        if (c->src_mod != c->dst_mod && !adj[c->src_mod][c->dst_mod]) {
            adj[c->src_mod][c->dst_mod] = true;
            indeg[c->dst_mod]++;
        }
    }
    st->cable_count = cnt;

    uint8_t order_len = 0;
    uint8_t total_mods = 0;
    for (int i = 0; i < P4_MOD_MAX_MODULES; i++) {
        if (g->mods[i].used) total_mods++;
    }

    while (order_len < total_mods) {
        int picked = -1;
        /* Prefer zero in-degree node in module-registration order */
        for (int i = 0; i < P4_MOD_MAX_MODULES; i++) {
            if (g->mods[i].used && !visited[i] && indeg[i] == 0) {
                picked = i;
                break;
            }
        }
        /* Cycle breaker: pick lowest-index unvisited module (back-edge uses prev block) */
        if (picked < 0) {
            for (int i = 0; i < P4_MOD_MAX_MODULES; i++) {
                if (g->mods[i].used && !visited[i]) {
                    picked = i;
                    break;
                }
            }
        }
        if (picked < 0) break;
        visited[picked] = true;
        st->exec_order[order_len++] = (uint8_t)picked;
        for (int dst = 0; dst < P4_MOD_MAX_MODULES; dst++) {
            if (adj[picked][dst] && indeg[dst] > 0) {
                indeg[dst]--;
            }
        }
    }
    st->exec_count = order_len;

    /* Atomically swap staging -> active, then mirror active -> new staging */
    uint8_t next_active = g->staging_plan;
    uint8_t next_staging = g->active_plan;
    __sync_synchronize();
    g->active_plan = next_active;
    g->staging_plan = next_staging;
    /* Copy committed plan into the next staging buffer so incremental edits stay in sync */
    memcpy(&g->plans[next_staging], &g->plans[next_active], sizeof(p4_mod_plan_t));
}

const p4_mod_plan_t *p4_modular_get_active_plan(const p4_mod_graph_t *g)
{
    if (!g) return NULL;
    return &g->plans[g->active_plan];
}

void p4_modular_set_voice_active(p4_mod_graph_t *g, int voice, bool active)
{
    if (!g || voice < 0 || voice >= P4_MOD_MAX_VOICES) return;
    g->voice_active[voice] = active;
}

void p4_modular_set_num_voices(p4_mod_graph_t *g, uint8_t num_voices)
{
    if (!g) return;
    if (num_voices < 1) num_voices = 1;
    if (num_voices > P4_MOD_MAX_VOICES) num_voices = P4_MOD_MAX_VOICES;
    g->num_voices = num_voices;
}

static void IRAM_ATTR gather_inputs(p4_mod_graph_t *g, const p4_mod_plan_t *plan,
                          uint8_t mod_id, int voice, bool dst_is_poly,
                          bool in_connected[P4_MOD_MAX_IN], size_t n)
{
    const uint8_t num_in = g->mods[mod_id].num_in;
    for (uint8_t p = 0; p < num_in; p++) {
        in_connected[p] = false;
        memset(g->in_scratch[p], 0, n * sizeof(float));
    }

    const int nv = g->num_voices;
    for (int c = 0; c < P4_MOD_MAX_CABLES; c++) {
        const p4_mod_cable_t *cb = &plan->cables[c];
        if (!cb->used || cb->dst_mod != mod_id) continue;
        if (cb->dst_port >= num_in) continue;

        in_connected[cb->dst_port] = true;
        float gain = g->cable_gain_cur[c];
        if (fabsf(gain) < 1e-5f) continue;
        float *dst = g->in_scratch[cb->dst_port];
        bool src_poly = g->mods[cb->src_mod].is_poly;

        if (dst_is_poly) {
            int sv = src_poly ? voice : 0;
            p4_dsp_mac_f32(dst, g->out_buf[cb->src_mod][cb->src_port][sv], gain, n);
        } else {
            if (src_poly) {
                /* Sum all active polyphonic voices into this global module input */
                for (int v = 0; v < nv; v++) {
                    if (!g->voice_active[v]) continue;
                    p4_dsp_mac_f32(dst, g->out_buf[cb->src_mod][cb->src_port][v], gain, n);
                }
            } else {
                p4_dsp_mac_f32(dst, g->out_buf[cb->src_mod][cb->src_port][0], gain, n);
            }
        }
    }
}

void IRAM_ATTR p4_modular_process(p4_mod_graph_t *g, size_t n)
{
    if (!g || n == 0 || n > P4_AUDIO_MAX_BLOCK_FRAMES) return;
    const p4_mod_plan_t *plan = &g->plans[g->active_plan];

    /* Smooth cable gains (~5 ms one-pole slew at 64-frame blocks) to prevent clicks */
    for (int c = 0; c < P4_MOD_MAX_CABLES; c++) {
        float target = plan->cables[c].used ? plan->cables[c].gain : 0.0f;
        g->cable_gain_cur[c] += (target - g->cable_gain_cur[c]) * 0.35f;
    }

    const float *in_ptrs[P4_MOD_MAX_IN];
    for (int p = 0; p < P4_MOD_MAX_IN; p++) in_ptrs[p] = g->in_scratch[p];

    const int nv = g->num_voices;
    for (uint8_t step = 0; step < plan->exec_count; step++) {
        uint8_t id = plan->exec_order[step];
        const p4_mod_desc_t *m = &g->mods[id];
        if (!m->used || !m->fn) continue;

        bool in_conn[P4_MOD_MAX_IN];
        float *out_ptrs[P4_MOD_MAX_OUT];

        if (m->is_poly) {
            for (int v = 0; v < nv; v++) {
                for (uint8_t p = 0; p < m->num_out; p++) {
                    out_ptrs[p] = g->out_buf[id][p][v];
                }
                if (!g->voice_active[v]) {
                    for (uint8_t p = 0; p < m->num_out; p++) {
                        memset(out_ptrs[p], 0, n * sizeof(float));
                    }
                    continue;
                }
                gather_inputs(g, plan, id, v, true, in_conn, n);
                m->fn(v, in_ptrs, in_conn, out_ptrs, n, m->user_ctx);
            }
        } else {
            for (uint8_t p = 0; p < m->num_out; p++) {
                out_ptrs[p] = g->out_buf[id][p][0];
            }
            gather_inputs(g, plan, id, 0, false, in_conn, n);
            m->fn(0, in_ptrs, in_conn, out_ptrs, n, m->user_ctx);
        }
    }
}
