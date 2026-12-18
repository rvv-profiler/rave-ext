#pragma once

#include "state.h"
#include "instr_data.h"
#include <stdint.h>
#include <stdio.h>

#define INST_TRACE_SCHEMA_VERSION "1.0.0"               // Para compatibilidad con versiones anteriores o modificaciones, no cambiar este valor
#define INST_TRACE_RAVE_VERSION "2.0-extended"          // Para asegurar reproducibilidad de trazas
#define INST_TRACE_DEFAULT_NAME "trace_cpu0.dyn.bin"    // Nombre por defecto del archivo de trazas

typedef uint32_t (*inst_trace_idx_resolver_t)(void *ctx, uint64_t pc);

void inst_trace_init(uint32_t session_id);
void inst_trace_exit(void);

void inst_trace_emit_bb(uint32_t bb_id, inst_trace_idx_resolver_t resolve_idx, void *ctx);
void inst_trace_emit_vtype(uint16_t vl, uint16_t vtype);
void inst_trace_emit_scalar(uint64_t pc, uint64_t value);
void inst_trace_emit_mask(uint32_t density);
