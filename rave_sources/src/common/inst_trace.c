/*********************************************************/
// Copyright (C) 2026 Barcelona Supercomputing Center-Centro Nacional de Supercomputación
// SPDX-License-Identifier: BSD-3-Clause
/*********************************************************/
#include "inst_trace.h"
#include "threading.h"
#include "state.h"
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

enum {
	REC_HEADER = 1, // 0x01: Cabecera autodescriptiva al inicio del fichero 
	REC_BB_EXEC, 
	REC_VTYPE, 
	REC_SCALAR,
	REC_MASK,
	REC_EOF = 255
};

typedef struct {
    uint64_t size; // To keep up the size of the buffer without having to reset everytime.
    uint64_t curr; // To keep track of the number of elements active in the buffer currently
    uint64_t* pc;
    uint64_t* value;
} buff_rec_scalar_t;

static inline void insertar_buff_rec_scalar(uint64_t pc, uint64_t value, buff_rec_scalar_t* buff) {
    if (buff->size <= buff->curr) {
        uint64_t new_size = (buff->size == 0) ? 8 : (buff->size + 8);
        uint64_t *new_pc = (uint64_t *)realloc(buff->pc, new_size * sizeof(uint64_t));
        uint64_t *new_val = (uint64_t *)realloc(buff->value, new_size * sizeof(uint64_t));
        if (!new_pc || !new_val) {
            if (new_pc) buff->pc = new_pc;
            if (new_val) buff->value = new_val;
            return;
        }
        buff->pc = new_pc;
        buff->value = new_val;
        buff->size = new_size;
    }
    buff->pc[buff->curr] = pc;
    buff->value[buff->curr] = value;
    buff->curr++;
}

static inline void pop(uint64_t i, uint64_t* pc, uint64_t* value, const buff_rec_scalar_t* buff){
    *pc = buff->pc[i];
    *value = buff->value[i];
}

static buff_rec_scalar_t g_scalar_buff = {0};

#define INST_TRACE_BIN_MAGIC        0x59444552U /* "REDY" en Little-Endian */
#define INST_TRACE_BIN_VERSION      0x01U
#define INST_TRACE_INIT_VTYPE       0x0100U     /* For the moment vill=1 */

static uint64_t total_bb_execs = 0;

static inline void write_words(FILE *f, const uint32_t *words, size_t count) {
	fwrite(words, sizeof(uint32_t), count, f);
}

void inst_trace_init(uint32_t session_id) {
	if (!INST_TRACE_ENABLED) return;

    if (INST_TRACE_NAME == NULL){
        fprintf(stderr, "RAVE Warning: INST_TRACE_NAME is not defined.\n");
        return;
    }

	FD_INST_TRACE = fopen(INST_TRACE_NAME, "wb");
	if (FD_INST_TRACE == NULL) {
		fprintf(stderr, "RAVE Error: Could not open binary instruction trace file '%s'.\n", INST_TRACE_NAME);
		return;
	}

	total_bb_execs = 0;

	uint32_t hdr[4] = {
		INST_TRACE_BIN_MAGIC,
		((uint32_t)REC_HEADER << 24) | ((INST_TRACE_BIN_VERSION & 0xFFU) << 16) | ((uint32_t)RAVE_VLMAX & 0xFFFFU),
		(((uint32_t)RAVE_ELEN & 0xFFU) << 24) | (0U << 16) | (INST_TRACE_INIT_VTYPE & 0xFFFFU),
		session_id
	}; 
    /** For the moment, the cpu_id is set to 0, as we don't have a way to get it from QEMU at the begining. 
     * Though, we may have to change this in the future if we want to support multi-core traces. We may ought
     * to push the header not just in init, also whenever a instruction from a different cpu idx as the ones
     * used happends to run.
     */ 

	set_lock(write_lock);
	write_words(FD_INST_TRACE, hdr, 4);
	fflush(FD_INST_TRACE);
	release_lock(write_lock);
}

void inst_trace_emit_bb(uint32_t bb_id, inst_trace_idx_resolver_t resolve_idx, void *ctx) {
	if (!INST_TRACE_ENABLED) return;

	set_lock(write_lock);
	if (FD_INST_TRACE == NULL) {
		g_scalar_buff.curr = 0;
		release_lock(write_lock);
		return;
	}

	for (uint64_t i = 0; i < g_scalar_buff.curr; ++i) {
		uint64_t pc = 0, value = 0;
		pop(i, &pc, &value, &g_scalar_buff);
		uint32_t idx = resolve_idx ? resolve_idx(ctx, pc) : 0U;
		uint32_t rec_scalar[3] = {
			((uint32_t)REC_SCALAR << 24) | (idx & 0xFFFFFFU),
			(uint32_t)(value & 0xFFFFFFFFULL),
			(uint32_t)((value >> 32) & 0xFFFFFFFFULL)
		};
		write_words(FD_INST_TRACE, rec_scalar, 3);
	}
	g_scalar_buff.curr = 0;

	uint32_t rec_bb = ((uint32_t)REC_BB_EXEC << 24) | (bb_id & 0xFFFFFFU); // Type: [31:24], BB_ID: [23:0]
	write_words(FD_INST_TRACE, &rec_bb, 1);
	++total_bb_execs;
	release_lock(write_lock);
}

void inst_trace_emit_vtype(uint16_t vl, uint16_t vtype) {
	if (!INST_TRACE_ENABLED) return;

	set_lock(write_lock);
	if (FD_INST_TRACE == NULL) {
		release_lock(write_lock);
		return;
	}

	// Se emiten todas las vtype para que no tengamos que añadir idx.
	// Type: [31:24], VL_B: [23:9], vtype: [8:0]
	uint32_t rec_vtype = ((uint32_t)REC_VTYPE << 24) | (((uint32_t)vl & 0x7FFFU) << 9) | ((uint32_t)vtype & 0x1FFU);
	write_words(FD_INST_TRACE, &rec_vtype, 1);
	release_lock(write_lock);
}

void inst_trace_emit_scalar(uint64_t pc, uint64_t value) {
	if (!INST_TRACE_ENABLED) return;

	set_lock(write_lock);
	insertar_buff_rec_scalar(pc, value, &g_scalar_buff);
	release_lock(write_lock);
}

void inst_trace_emit_mask(uint32_t density) {
	if (!INST_TRACE_ENABLED) return;

	set_lock(write_lock);
	if (FD_INST_TRACE == NULL) {
		release_lock(write_lock);
		return;
	}

	// Type: [31:24], Density: [23:0]
	uint32_t rec_mask = ((uint32_t)REC_MASK << 24) | (density & 0xFFFFFFU);
	write_words(FD_INST_TRACE, &rec_mask, 1);
	release_lock(write_lock);
}

void inst_trace_exit(void) {
	set_lock(write_lock);
	if (FD_INST_TRACE != NULL) {
		uint32_t rec_eof[3] = {
			((uint32_t)REC_EOF << 24),
			(uint32_t)(total_bb_execs & 0xFFFFFFFFULL),
			(uint32_t)((total_bb_execs >> 32) & 0xFFFFFFFFULL)
		};
		write_words(FD_INST_TRACE, rec_eof, 3);
		fflush(FD_INST_TRACE);
		if (FD_INST_TRACE != stdout && FD_INST_TRACE != stderr) {
			fclose(FD_INST_TRACE);
		}
		FD_INST_TRACE = NULL;
	}
	release_lock(write_lock);

	free(g_scalar_buff.pc);
	free(g_scalar_buff.value);
	g_scalar_buff.pc = NULL;
	g_scalar_buff.value = NULL;
	g_scalar_buff.size = 0;
	g_scalar_buff.curr = 0;
}