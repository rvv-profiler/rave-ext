/*********************************************************/
// Copyright (C) 2026 Barcelona Supercomputing Center-Centro Nacional de Supercomputación
// SPDX-License-Identifier: BSD-3-Clause
/*********************************************************/
// * Author: Pablo Vizcaino
// * Email:  pablo.vizcaino@bsc.es
/*********************************************************/

#include "tb_hook.h"
#include "callbacks.h"
#include "regions.h"
#include "events.h"
#include "threading.h"
#include "instr_data.h"
#include "utils.h"
#include "profiling.h"
#include "rave2prv.h"
#ifdef RVV_07
#include "07_decode.h"
#endif
#include "scalar_blocks.h"
#include "init_exit.h"
#include "bb_tracker.h"

void rv_read_string(unsigned int cpu_index, uint32_t insn_opcode, char * str_ptr, int maxlen){
	int src1 = (insn_opcode>>15)&0x1F;
	int src2 = (insn_opcode>>20)&0x1F;
	uint64_t string_addr = get_xreg(&cpus_state[cpu_index],src1);
	uint64_t len = get_xreg(&cpus_state[cpu_index],src2);
	rave_read_string(cpu_index, string_addr, len, str_ptr, maxlen);
}

void vcpu_scalar_block_exec(unsigned int cpu_index, void *udata){
	scalar_block_data_t * data = (scalar_block_data_t *)udata;
	scalar_block_exec(&cpus_state[cpu_index], data);
}

void vcpu_insn_exec(unsigned int cpu_index, void *udata){
	instr_data * instr = (instr_data*)udata;
	insn_exec(&cpus_state[cpu_index], instr);
}
void vcpu_rave_event_string(unsigned int cpu_index, void * insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	char str_ptr[128];
	rv_read_string(cpu_index, insn_opcode, str_ptr, 128);
	rave_event_string(str_ptr, &cpus_state[cpu_index]);
}
void vcpu_rave_value_string(unsigned int cpu_index, void * insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	char str_ptr[128];
	rv_read_string(cpu_index, insn_opcode, str_ptr, 128);
	rave_value_string(str_ptr, &cpus_state[cpu_index]);
}
void vcpu_rave_event_and_value(unsigned int cpu_index, void * insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	rave_event_and_value(insn_opcode, &cpus_state[cpu_index]);
}
void vcpu_rave_name_event_value(unsigned int cpu_index, void* insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	rave_name_event_value(insn_opcode, &cpus_state[cpu_index]);
}
void vcpu_rave_begin_region(unsigned int cpu_index, void * insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	char str_ptr[128];
	rv_read_string(cpu_index, insn_opcode, str_ptr, 128);
	rave_begin_region(str_ptr, &cpus_state[cpu_index]);
}
void vcpu_rave_end_region(unsigned int cpu_index, void * insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	char str_ptr[128];
	rv_read_string(cpu_index, insn_opcode, str_ptr, 128);
	rave_end_region(str_ptr, &cpus_state[cpu_index]);
}
void vcpu_parallel_end(unsigned int cpu_index, void * udata){
	parallel_end(cpu_index);
}
void vcpu_parallel_begin(unsigned int cpu_index, void* insn_opcode_void){
	uint32_t insn_opcode = (uint32_t)(uint64_t)insn_opcode_void;
	int src1 = (insn_opcode>>15)&0x1F;
	int parallelism = get_xreg(&cpus_state[cpu_index],src1);
	parallel_begin(cpu_index, parallelism);
}
void vcpu_parallel_barrier(unsigned int cpu_index, void * udata){
	parallel_barrier(cpu_index);
}
void vcpu_restart_trace(unsigned int cpu_index, void *udata){
	restart_trace();
}
void vcpu_enable_regions(unsigned int cpu_index, void *udata){
	enable_regions();
}
void vcpu_disable_regions(unsigned int cpu_index, void *udata){
	disable_regions();
}
void vcpu_enable_trace(unsigned int cpu_index, void *udata){
	enable_trace();
}
void vcpu_disable_trace(unsigned int cpu_index, void *udata){
	disable_trace(cpu_index);
}

static void scalar_register_ids(const char *insn_disas, int *dst, int *src1, int *src2){
	char *disas_copy = NULL;
	char *field;
	char *saveptr = NULL;
	int field_idx = 0;

	*dst = -1;
	*src1 = -1;
	*src2 = -1;
	if (insn_disas == NULL) return;
	disas_copy = strdup(insn_disas);
	if (disas_copy == NULL) return;

	for (field = strtok_r(disas_copy, " ,\"()", &saveptr);
		 field != NULL;
		 field = strtok_r(NULL, " ,\"()", &saveptr)) {
		if (field_idx == 1) *dst = reg2id(field);
		else if (field_idx == 2) *src1 = reg2id(field);
		else if (field_idx == 3) {
			*src2 = reg2id(field);
			break;
		}
		field_idx++;
	}

	free(disas_copy);
}



QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
void plugin_exit(qemu_plugin_id_t id, void *p)
{
    if (TRACE_BB) {
        bb_tracker_cleanup();
    }
    rave_exit();
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
		const qemu_info_t *info, int argc,
		char **argv)
{
		rave_init(argc,argv);
        if (TRACE_BB) {
            bb_tracker_init(alloc_threads > 0 ? alloc_threads : 64, RAVE_SESSION_ID);
        }
		qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans);
		qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);

		qemu_plugin_register_vcpu_init_cb(id, newthread_cb);

		return 0;
}

char is_rave_api(uint32_t insn_opcode, struct qemu_plugin_insn * insn){

	enum RAVE_API_t type = decode_rave_api(insn_opcode);

	if (type==RESTART_TRACE) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_restart_trace, QEMU_PLUGIN_CB_R_REGS, NULL);
	else if (type==ENABLE_TRACE) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_enable_trace, QEMU_PLUGIN_CB_R_REGS, NULL);
	else if (type==DISABLE_TRACE) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_disable_trace, QEMU_PLUGIN_CB_R_REGS, NULL);
	else if (type==ENABLE_REGIONS) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_enable_regions, QEMU_PLUGIN_CB_R_REGS, NULL);
	else if (type==DISABLE_REGIONS) 
		qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_disable_regions, QEMU_PLUGIN_CB_R_REGS, NULL);
	else if (type==EVENT_AND_VALUE) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_event_and_value, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==NAME_EVENT_VALUE) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_name_event_value, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==EVENT_STRING) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_event_string, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==VALUE_STRING) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_value_string, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==BEGIN_REGION) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_begin_region, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==END_REGION) 
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_rave_end_region, QEMU_PLUGIN_CB_NO_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==PARALLEL_BARRIER) 
		qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_parallel_barrier, QEMU_PLUGIN_CB_NO_REGS, NULL);
	else if (type==PARALLEL_BEGIN) 
		qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_parallel_begin, QEMU_PLUGIN_CB_R_REGS, (void *)(uint64_t)insn_opcode);
	else if (type==PARALLEL_END) 
		qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_parallel_end, QEMU_PLUGIN_CB_NO_REGS, NULL);
	else return 0;
	return 1;
}

void
vcpu_bb_analyze(unsigned int cpu_index, void *udata){
    //struct prueba_data *data = (struct prueba_data *)udata;
    bb_tracker_on_tb_exec(cpu_index, (tb_data_t*)udata);
}

void vcpu_tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
#ifdef TIMEDEBUG
	uint64_t time1 = getmicros();
#endif

	struct qemu_plugin_insn *insn;
	uint32_t insn_opcode;
	char *insn_disas;

	size_t n = qemu_plugin_tb_n_insns(tb);
    size_t vector_count = 0;
	bool prev_wrote_mask = false;

	if (!PRINT_PRV && !PRINT_LOGFILE && !PRINT_REPORT && !PRINT_CSV && !PRINT_PROFILE && !PRINT_JSON && !INST_TRACE_ENABLED && !TRACE_BB){
		return;
	}

	/*
	if (PRINT_PROFILE && BINARY_NAME != NULL && base==-1){
		init_dwfl(BINARY_NAME);
	}
	*/

	scalar_block_data_t * scalar_block_data = NULL;
	size_t scalar_block_start = 0;
	bb_insn_meta_t *bb_insns = NULL;
	if (TRACE_BB) {
		bb_insns = (bb_insn_meta_t *)calloc(n, sizeof(bb_insn_meta_t));
	}
	for (size_t i = 0; i < n; i++) {
		insn = qemu_plugin_tb_get_insn(tb, i);
		char *qemu_disas = qemu_plugin_insn_disas(insn);
		insn_disas = qemu_disas;
		uint64_t insn_vaddr = qemu_plugin_insn_vaddr(insn);
		int is_vector=0;
#ifdef RVV_07
		char my_disas[64];
		insn_opcode = *((uint32_t *)qemu_plugin_insn_data(insn));
		if (insn_disas && contains_string(insn_disas,"ill")){ //illegal instruction (vector, if we are on 0.7) 
			int extra = sprintf(my_disas, "%08x ", insn_opcode);
			MyDissasembler(&my_disas[extra], insn_opcode);
			insn_disas = my_disas;
			is_vector=1;
		}
#else
		qemu_plugin_insn_data(insn, &insn_opcode, sizeof(insn_opcode));
		if (insn_disas && insn_disas[0] == 'v') is_vector=1;
#endif		
		if (is_vector){
            vector_count++;
			//Register scalar block
			if (scalar_block_start != i){
				qemu_plugin_register_vcpu_insn_exec_cb(qemu_plugin_tb_get_insn(tb,scalar_block_start), vcpu_scalar_block_exec, (INST_TRACE_ENABLED && (prev_wrote_mask || scalar_block_start == 0)) ? QEMU_PLUGIN_CB_R_REGS : QEMU_PLUGIN_CB_NO_REGS, scalar_block_data);
			}
			//Register vector instruction
			instr_data * insn_struct = fill_instr_struct(insn_vaddr, insn_disas, insn_opcode, PRINT_PRV);
			qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_insn_exec, QEMU_PLUGIN_CB_R_REGS, insn_struct);
			prev_wrote_mask = (insn_struct->dst_d == (RAVE_INI_REG_V + 0) ||
			                   is_type_ext(insn_struct->type_ext, MASK_EXT_SUBSUBTYPE, TYPE_EXT_ARITH_MASK));

			if (TRACE_BB && bb_insns) {
				bb_insns[i].asm_str = strdup(insn_disas ? insn_disas : "");
				bb_insns[i].is_rvc = (qemu_plugin_insn_size(insn) == 2);
				bb_insns[i].dst_id = insn_struct->dst_d;
				bb_insns[i].src1_id = insn_struct->src1_d;
				bb_insns[i].src2_id = insn_struct->src2_d;
				bb_insns[i].src3_id = insn_struct->src3_d;

				if (is_type(insn_struct->type, T_VSETVL)) {
					bb_insns[i].uf_id = 1; /* v_cfg */
				} else if (is_subtype(insn_struct->type, T_MEMORY)) {
					bb_insns[i].uf_id = 2; /* v_mem */
				} else if (is_subtype(insn_struct->type, T_ARITH)) {
					if (is_subsubsubtype(insn_struct->type, T_FUSED)) {
						bb_insns[i].uf_id = 5; /* v_fused */
					} else if (is_subsubtype(insn_struct->type, T_FP)) {
						bb_insns[i].uf_id = 4; /* v_fpu */
					} else {
						bb_insns[i].uf_id = 3; /* v_alu */
					}
				} else if (is_subtype(insn_struct->type, T_OTHER)) {
					bb_insns[i].uf_id = 6; /* v_perm */
				} else {
					bb_insns[i].uf_id = 3; /* v_alu */
				}
			}

			//Prepare next scalar block
			scalar_block_start = i+1;
		}
		else if (is_rave_api(insn_opcode, insn)){
			//Register scalar block
			if (scalar_block_start != i){
				qemu_plugin_register_vcpu_insn_exec_cb(qemu_plugin_tb_get_insn(tb,scalar_block_start), vcpu_scalar_block_exec, (INST_TRACE_ENABLED && (prev_wrote_mask || scalar_block_start == 0)) ? QEMU_PLUGIN_CB_R_REGS : QEMU_PLUGIN_CB_NO_REGS, scalar_block_data);
			}
			prev_wrote_mask = false;
			if (TRACE_BB && bb_insns) {
				bb_insns[i].asm_str = strdup(insn_disas ? insn_disas : "");
				bb_insns[i].is_rvc = (qemu_plugin_insn_size(insn) == 2);
				bb_insns[i].uf_id = 0; /* escalar */
				bb_insns[i].dst_id = -1;
				bb_insns[i].src1_id = -1;
				bb_insns[i].src2_id = -1;
				bb_insns[i].src3_id = -1;
			}
			//Prepare next scalar block
			scalar_block_start = i+1;
		}else{ //Scalar
			if (scalar_block_start == i){
				int save_pcs = (PRINT_PROFILE || (INST_TRACE_ENABLED && TRACE_SCALAR)) ? (n-i) : 1 ;
				scalar_block_data = alloc_scalar_block(save_pcs); 
				if (TRACE_SCALAR || TRACE_EXTENDED || INST_TRACE_ENABLED){
					scalar_block_data->strings = (char**)malloc(sizeof(char*)*(n-i));
                    scalar_block_data->dst_d = (int*)malloc(sizeof(int)*(n-i));
                    scalar_block_data->src1_d = (int*)malloc(sizeof(int)*(n-i));
                    scalar_block_data->src2_d = (int*)malloc(sizeof(int)*(n-i));
				}
			}
			if (scalar_block_start == i || PRINT_PROFILE || (INST_TRACE_ENABLED && TRACE_SCALAR)) scalar_block_data->PCs[i-scalar_block_start] = insn_vaddr; 
			if (TRACE_SCALAR || TRACE_EXTENDED || INST_TRACE_ENABLED){
				my_strcpy(scalar_block_data->strings[i-scalar_block_start], insn_disas); 
                scalar_register_ids(insn_disas,
					&scalar_block_data->dst_d[i-scalar_block_start],
					&scalar_block_data->src1_d[i-scalar_block_start],
					&scalar_block_data->src2_d[i-scalar_block_start]);
			}
			if (TRACE_BB && bb_insns) {
				bb_insns[i].asm_str = strdup(insn_disas ? insn_disas : "");
				bb_insns[i].is_rvc = (qemu_plugin_insn_size(insn) == 2);
				bb_insns[i].uf_id = 0; /* escalar */
				bb_insns[i].src3_id = -1;
				scalar_register_ids(insn_disas,
					&bb_insns[i].dst_id,
					&bb_insns[i].src1_id,
					&bb_insns[i].src2_id);
			}
			//printf("%d/%ld → %s\n",i,n,insn_disas);
			rolling_scalar_block(insn_opcode, insn_vaddr, scalar_block_data);
		}
		free(qemu_disas);
	}

    if (TRACE_BB) {
        tb_data_t *tb_data = (tb_data_t *)malloc(sizeof(tb_data_t));
        insn = qemu_plugin_tb_get_insn(tb, 0);
        tb_data->pc = qemu_plugin_insn_vaddr(insn);

        insn = qemu_plugin_tb_get_insn(tb, n-1);
        tb_data->end_pc = qemu_plugin_insn_vaddr(insn);
        qemu_plugin_insn_data(insn, &insn_opcode, sizeof(insn_opcode));
        tb_data->opcode = insn_opcode;
        tb_data->vec_inst = vector_count;
        tb_data->n = n;
        tb_data->insns = bb_insns;
        qemu_plugin_register_vcpu_insn_exec_cb(insn, vcpu_bb_analyze, QEMU_PLUGIN_CB_NO_REGS, tb_data);
    } 

	if (scalar_block_start != n){ //Unfinished scalar block
		qemu_plugin_register_vcpu_insn_exec_cb(qemu_plugin_tb_get_insn(tb,scalar_block_start), vcpu_scalar_block_exec, (INST_TRACE_ENABLED && (prev_wrote_mask || scalar_block_start == 0)) ? QEMU_PLUGIN_CB_R_REGS : QEMU_PLUGIN_CB_NO_REGS, scalar_block_data);
	}
#ifdef TIMEDEBUG
	uint64_t time2 = getmicros();
	time_trans += time2-time1;
	num_trans++;
#endif
}
