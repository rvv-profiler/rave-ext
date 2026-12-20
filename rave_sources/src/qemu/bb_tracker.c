#include "bb_tracker.h"
#include "state.h"
#include "inst_trace.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint64_t bb_start_pc;
    uint64_t acc_vec_inst;
    uint64_t acc_insnt;
    uint64_t bb_last_pc;
    uint32_t last_bb_id;
    bool in_bb;
    GPtrArray *cur_blocks; /* Bloques TCG que componen el bloque basico actual */
} vcpu_bb_state_t;

static vcpu_bb_state_t *g_vcpu_states = NULL;
static size_t g_max_vcpus = 0;
static uint32_t g_session_id = 0;

/** Consideremos los bloques básicos como aquellas secuencias SESE, es decir,
 * single-entry single-exit. Por lo tanto, un bloque básico termina cuando se encuentra
 * una instrucción de salto, una instrucción de llamada, un retorno o una instrucción de fin de programa.
 * Si dos secuencias de instrucciones terminan en la misma instrucción de salto, pero tienen diferentes entradas,
 * se consideran bloques básicos diferentes.
*/

static GHashTable *g_bb_map = NULL;   /* clave: start_pc -> valor: bb_node_t* */                                                                                                        
static GPtrArray  *g_bb_nodes = NULL;
static GHashTable *g_bb_edges_map = NULL; /* clave: (src_id << 32) | dst_id -> valor: bb_edge_t* */
static GPtrArray  *g_bb_edges = NULL;
static GMutex      g_bb_lock;

void bb_tracker_init(size_t max_vcpus, uint32_t session_id) {
    g_max_vcpus = (max_vcpus > 0) ? max_vcpus : 64;
    g_session_id = session_id;
    g_vcpu_states = (vcpu_bb_state_t*)calloc(g_max_vcpus, sizeof(vcpu_bb_state_t));
    for (size_t v = 0; v < g_max_vcpus; ++v) {
        g_vcpu_states[v].last_bb_id = UINT32_MAX;
        g_vcpu_states[v].cur_blocks = g_ptr_array_new();
    }
    g_bb_map = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, NULL);
    g_bb_nodes = g_ptr_array_new();
    g_bb_edges_map = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, NULL);
    g_bb_edges = g_ptr_array_new();
    g_mutex_init(&g_bb_lock);
}

bb_terminator_t bb_tracker_classify_terminator(uint32_t op) {
    if ((op & 0x3) != 0x3) {
        uint16_t c = (uint16_t)(op & 0xFFFF);
        uint8_t quad   = c & 0x3;
        uint8_t funct3 = (c >> 13) & 0x7;

        if (quad == 0x1) {
            /* c.beqz y c.bnez */
            if (funct3 == 0x6 || funct3 == 0x7) return BB_END;
            /* c.j (en RV64 funct3 == 0x1 es c.addiw, no salto) */
            if (funct3 == 0x5) return BB_END;
        } else if (quad == 0x2) {
            /* c.jr, c.jalr, c.ebreak */
            uint8_t funct4 = (c >> 12) & 0xF;
            uint8_t rs1 = (c >> 7) & 0x1F;
            uint8_t rs2 = (c >> 2) & 0x1F;
            if (funct4 == 0x8 || funct4 == 0x9) {
                if (rs1 != 0 && rs2 == 0) return BB_END;
                if (funct4 == 0x9 && rs1 == 0 && rs2 == 0) return BB_END;
            }
        }
        return BB_TERM_CONTINUE;
    }
    /** Branch */
    if((op & 0b1111111) == 0b1100011) return BB_END;
    /** JAL */
    else if((op & 0b1111111) == 0b1101111) return BB_END;
    /** JALR */
    else if((op & 0b1111111) == 0b1100111) return BB_END;
    else if((op & 0b1111111) == 0b1110011) {  
        uint32_t funct3 = (op >> 12) & 0x7;
        /** TRAP/ECALL */
        if (funct3 == 0) return BB_END;
    } 
    return BB_TERM_CONTINUE;
}

static uint32_t resolve_bb_insn_idx(void *ctx, uint64_t target_pc) {
    const bb_node_t *node = (const bb_node_t *)ctx;
    if (!node || !node->tb_blocks) return 0;

    uint32_t idx = 0;
    for (guint b = 0; b < node->tb_blocks->len; ++b) {
        const tb_data_t *tb = (const tb_data_t *)g_ptr_array_index(node->tb_blocks, b);
        if (target_pc >= tb->pc && target_pc <= tb->end_pc && tb->insns) {
            uint64_t cur_pc = tb->pc;
            for (uint32_t i = 0; i < tb->n; ++i) {
                if (cur_pc == target_pc) {
                    return idx + i;
                }
                cur_pc += tb->insns[i].is_rvc ? 2 : 4;
            }
        }
        idx += tb->n;
    }
    return 0;
}

void bb_tracker_on_tb_exec(unsigned int vcpu_index, tb_data_t *tb_data) {
    if (vcpu_index >= g_max_vcpus) return;
    
    vcpu_bb_state_t *st = &g_vcpu_states[vcpu_index];
    if(!st->in_bb) {
        st->acc_insnt = 0;
        st->acc_vec_inst = 0;
        st->in_bb = true;
        st->bb_start_pc = tb_data->pc;
        g_ptr_array_set_size(st->cur_blocks, 0);
    }

    g_ptr_array_add(st->cur_blocks, tb_data);
    st->acc_insnt += tb_data->n;
    st->acc_vec_inst += tb_data->vec_inst;
    if(bb_tracker_classify_terminator(tb_data->opcode) == BB_END) {
        st->bb_last_pc = tb_data->end_pc;
        st->in_bb = false;

        gpointer key = GSIZE_TO_POINTER(st->bb_start_pc);
        g_mutex_lock(&g_bb_lock);
        bb_node_t *node = (bb_node_t *)g_hash_table_lookup(g_bb_map, key);
        if(node == NULL){ // Nuevo bloque básico no guardado
            node = (bb_node_t *)malloc(sizeof(bb_node_t));
            node->id = g_bb_nodes->len;
            node->start_pc = st->bb_start_pc;
            node->end_pc = st->bb_last_pc;
            node->num_insns = st->acc_insnt;
            node->num_vec_insns = st->acc_vec_inst;
            node->exec_count = 1;
            node->tb_blocks = g_ptr_array_new();
            for (guint b = 0; b < st->cur_blocks->len; ++b) {
                g_ptr_array_add(node->tb_blocks, g_ptr_array_index(st->cur_blocks, b));
            }

            g_hash_table_insert(g_bb_map, key, node);
            g_ptr_array_add(g_bb_nodes, node);
        } else {
            node->exec_count++;
        }

        /* --- Registro de Aristas (last_bb_id -> current_node->id) --- */
        if (st->last_bb_id != UINT32_MAX) {
            uint64_t edge_key = ((uint64_t)st->last_bb_id << 32) | (uint64_t)node->id;
            gpointer e_key = GSIZE_TO_POINTER(edge_key);
            bb_edge_t *edge = (bb_edge_t *)g_hash_table_lookup(g_bb_edges_map, e_key);
            if (edge == NULL) {
                edge = (bb_edge_t *)malloc(sizeof(bb_edge_t));
                edge->src_id = st->last_bb_id;
                edge->dst_id = node->id;
                edge->count = 1;
                g_hash_table_insert(g_bb_edges_map, e_key, edge);
                g_ptr_array_add(g_bb_edges, edge);
            } else {
                edge->count++;
            }
        }
        st->last_bb_id = node->id;

        g_mutex_unlock(&g_bb_lock);

        if (INST_TRACE_ENABLED) {
            inst_trace_emit_bb(node->id, resolve_bb_insn_idx, node);
        }
    }
}

static void free_tb_data_once(tb_data_t *tb, GHashTable *freed_tbs) {
    if (!tb || g_hash_table_contains(freed_tbs, tb)) {
        return;
    }
    g_hash_table_add(freed_tbs, tb);
    if (tb->insns) {
        for (uint32_t k = 0; k < tb->n; ++k) {
            free(tb->insns[k].asm_str);
        }
        free(tb->insns);
    }
    free(tb);
}

void bb_tracker_cleanup(void) {
    const char *out_path = (BB_JSON_NAME != NULL) ? BB_JSON_NAME : "rave_bb.json";
    bb_tracker_dump_json(out_path);

    GHashTable *freed_tbs = g_hash_table_new(g_direct_hash, g_direct_equal);

    if (g_bb_nodes) {
        for(size_t i = 0; i < g_bb_nodes->len; ++i) {
            bb_node_t *node = (bb_node_t *)g_ptr_array_index(g_bb_nodes, i);
            if (node->tb_blocks) {
                for (guint j = 0; j < node->tb_blocks->len; ++j) {
                    tb_data_t *tb = (tb_data_t *)g_ptr_array_index(node->tb_blocks, j);
                    free_tb_data_once(tb, freed_tbs);
                }
                g_ptr_array_free(node->tb_blocks, true);
            }
            free(node);
        }
        g_ptr_array_free(g_bb_nodes, true);
        g_bb_nodes = NULL;
    }
    if (g_bb_map) {
        g_hash_table_destroy(g_bb_map);
        g_bb_map = NULL;
    }

    if (g_bb_edges) {
        for(size_t i = 0; i < g_bb_edges->len; ++i) {
            bb_edge_t *edge = (bb_edge_t *)g_ptr_array_index(g_bb_edges, i);
            free(edge);
        }
        g_ptr_array_free(g_bb_edges, true);
        g_bb_edges = NULL;
    }
    if (g_bb_edges_map) {
        g_hash_table_destroy(g_bb_edges_map);
        g_bb_edges_map = NULL;
    }

    g_mutex_clear(&g_bb_lock);
    if (g_vcpu_states) {
        for (size_t v = 0; v < g_max_vcpus; ++v) {
            if (g_vcpu_states[v].cur_blocks) {
                for (guint j = 0; j < g_vcpu_states[v].cur_blocks->len; ++j) {
                    tb_data_t *tb = (tb_data_t *)g_ptr_array_index(g_vcpu_states[v].cur_blocks, j);
                    free_tb_data_once(tb, freed_tbs);
                }
                g_ptr_array_free(g_vcpu_states[v].cur_blocks, true);
            }
        }
        free(g_vcpu_states);
        g_vcpu_states = NULL;
    }
    g_hash_table_destroy(freed_tbs);
}

void bb_tracker_dump_json(const char *filepath) {
    FILE *f = fopen(filepath, "w");
    if (!f) return;

    fprintf(f, "{\n");
    fprintf(f, "  \"generator\": \"RAVE\",\n");
    fprintf(f, "  \"session_id\": \"%u\",\n", g_session_id);
    fprintf(f, "  \"schema_version\": \"1.0.0\",\n");
    if (BINARY_NAME) {
        fprintf(f, "  \"binary\": \"%s\",\n", BINARY_NAME);
    } else {
        fprintf(f, "  \"binary\": null,\n");
    }
    fprintf(f, "  \"summary\": {\n");
    fprintf(f, "    \"total_unique_bbs\": %u,\n", g_bb_nodes ? g_bb_nodes->len : 0);
    fprintf(f, "    \"total_edges\": %u\n", g_bb_edges ? g_bb_edges->len : 0);
    fprintf(f, "  },\n");
    fprintf(f, "  \"nodes\": [\n");

    for (guint i = 0; i < (g_bb_nodes ? g_bb_nodes->len : 0); ++i) {
        bb_node_t *n = (bb_node_t *)g_ptr_array_index(g_bb_nodes, i);
        uint64_t scalar = (n->num_insns >= n->num_vec_insns) ? (n->num_insns - n->num_vec_insns) : 0;
        double v_ratio = (n->num_insns > 0) ? ((double)n->num_vec_insns / n->num_insns) : 0.0;

        fprintf(f, "    {\n");
        fprintf(f, "      \"id\": %u,\n", n->id);
        fprintf(f, "      \"pc\": {\n");
        fprintf(f, "        \"start\": \"0x%lx\",\n", n->start_pc);
        fprintf(f, "        \"end\": \"0x%lx\"\n", n->end_pc);
        fprintf(f, "      },\n");
        fprintf(f, "      \"metrics\": {\n");
        fprintf(f, "        \"instructions\": {\n");
        fprintf(f, "          \"total\": %lu,\n", n->num_insns);
        fprintf(f, "          \"scalar\": %lu,\n", scalar);
        fprintf(f, "          \"vector\": %lu,\n", n->num_vec_insns);
        fprintf(f, "          \"vector_ratio\": %.4f\n", v_ratio);
        fprintf(f, "        },\n");
        fprintf(f, "        \"execution_count\": %lu\n", n->exec_count);
        fprintf(f, "      },\n");
        fprintf(f, "      \"instructions\": [\n");

        uint64_t insn_idx = 0;
        if (n->tb_blocks) {
            for (guint b = 0; b < n->tb_blocks->len; ++b) {
                tb_data_t *tb = (tb_data_t *)g_ptr_array_index(n->tb_blocks, b);
                if (tb && tb->insns) {
                    for (uint32_t j = 0; j < tb->n; ++j) {
                        bb_insn_meta_t *im = &tb->insns[j];
                        fprintf(f, "        [\"%s\", %u, [", im->asm_str ? im->asm_str : "", im->uf_id);

                        /* dst */
                        if (im->dst_id >= 0) fprintf(f, "%d", im->dst_id);
                        fprintf(f, "], [");

                        /* srcs */
                        int first_src = 1;
                        if (im->src1_id >= 0) { fprintf(f, "%d", im->src1_id); first_src = 0; }
                        if (im->src2_id >= 0) { if (!first_src) fprintf(f, ", "); fprintf(f, "%d", im->src2_id); first_src = 0; }
                        if (im->src3_id >= 0) { if (!first_src) fprintf(f, ", "); fprintf(f, "%d", im->src3_id); }

                        fprintf(f, "]]");
                        insn_idx++;
                        fprintf(f, "%s\n", (insn_idx < n->num_insns) ? "," : "");
                    }
                }
            }
        }
        fprintf(f, "      ]\n");
        fprintf(f, "    }%s\n", (i + 1 < g_bb_nodes->len) ? "," : "");
    }

    fprintf(f, "  ],\n");
    fprintf(f, "  \"edges\": [\n");

    for (guint i = 0; i < (g_bb_edges ? g_bb_edges->len : 0); ++i) {
        bb_edge_t *e = (bb_edge_t *)g_ptr_array_index(g_bb_edges, i);
        fprintf(f, "    {\n");
        fprintf(f, "      \"src\": %u,\n", e->src_id);
        fprintf(f, "      \"dst\": %u,\n", e->dst_id);
        fprintf(f, "      \"count\": %lu\n", e->count);
        fprintf(f, "    }%s\n", (i + 1 < g_bb_edges->len) ? "," : "");
    }

    fprintf(f, "  ]\n");
    fprintf(f, "}\n");
    fclose(f);
}