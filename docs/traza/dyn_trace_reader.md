# Lector de Traza Dinámica Binaria (`utils/dyn_trace_reader.py`)

El script [`utils/dyn_trace_reader.py`](../../utils/dyn_trace_reader.py) es la herramienta de referencia en Python para leer, decodificar y resumir las trazas dinámicas binarias (`*.dyn.bin`) generadas por RAVE cuando `RAVE_INST_TRACE_ENABLED=1`.

Opcionalmente puede combinarse con el fichero de bloques básicos (`bb.json`, generado con `RAVE_TRACE_BB=1`) para validar la sesión y anotar cada ejecución de bloque básico con su rango de `PC` y métricas estáticas.

---

## 1. Uso por Línea de Comandos

```bash
python3 utils/dyn_trace_reader.py <ruta_traza.dyn.bin> [opciones]
```

### Opciones Disponibles

| Opción | Descripción |
| :--- | :--- |
| `--header` | Muestra únicamente la cabecera `REC_HEADER` (y la validación de `session_id` si se pasa `--bb-json`) y termina. |
| `--dump` | Vuelca todos los registros decodificados en orden de aparición con su offset hexadecimal. |
| `--limit N` | Máximo de registros a imprimir al usar `--dump`. |
| `--top N` | Número de bloques básicos más ejecutados a mostrar en el resumen final (por defecto `10`). |
| `--bb-json <ruta>` | Ruta a `bb.json` para validar `session_id` y enriquecer `REC_BB_EXEC` y el Top N con `pc`, `total_insns` y `vector_insns`. |

### Ejemplos

```bash
# Ver solo la cabecera y comprobar que coincide con bb.json
python3 utils/dyn_trace_reader.py trace_cpu0.dyn.bin --header --bb-json rave_bb_analysis.json

# Resumen estadístico y Top 15 BBs anotados con su PC
python3 utils/dyn_trace_reader.py trace_cpu0.dyn.bin --bb-json rave_bb_analysis.json --top 15

# Volcar los primeros 50 registros decodificados
python3 utils/dyn_trace_reader.py trace_cpu0.dyn.bin --bb-json rave_bb_analysis.json --dump --limit 50
```

---

## 2. Formato Binario que Decodifica (`*.dyn.bin`)

Todos los enteros están codificados en **Little-Endian**. Cada registro comienza con una palabra de 32 bits (`w0`) cuyos 8 bits más significativos (`[31:24]`) indican `rec_type`.

| Registro | `rec_type` | Tamaño | Campos |
| :--- | :---: | :---: | :--- |
| `REC_HEADER` | `1` | 16 bytes (`4 x uint32`) | `w0`: magic `0x59444552` (`"REDY"`). `w1`: `rec_type` (`[31:24]`), `version` (`[23:16]`), `vlen_bits` (`[15:0]`). `w2`: `elen_bits` (`[31:24]`), `cpu_id` (`[23:16]`), `init_vtype` (`[15:0]`). `w3`: `session_id` (32 bits). |
| `REC_BB_EXEC` | `2` | 4 bytes (`1 x uint32`) | `bb_id` en `w0[23:0]`. |
| `REC_VTYPE` | `3` | 4 bytes (`1 x uint32`) | `vl_b` (bytes activos) en `w0[23:9]` (15 bits) y `vtype` en `w0[8:0]` (9 bits: `vlmul`, `vsew`, `vta`, `vma`, `vill`). |
| `REC_SCALAR` | `4` | 12 bytes (`3 x uint32`) | `insn_idx` (índice de instrucción dentro del BB) en `w0[23:0]`, seguido de `scalar_value` de 64 bits (`lo`, `hi`). |
| `REC_MASK` | `5` | 4 bytes (`1 x uint32`) | `density` (elementos activos de máscara) en `w0[23:0]`. |
| `REC_EOF` | `255` | 12 bytes (`3 x uint32`) | `eof_reserved` en `w0[23:0]`, seguido de `total_bb_execs` de 64 bits (`lo`, `hi`). |

---

## 3. Uso como Módulo en Python
### Funciones y Estructuras Principales

- `read_header(f) -> TraceHeader`: lee y valida los 16 bytes de `REC_HEADER`.
- `iter_records(path) -> tuple[TraceHeader, Iterator[TraceRecord]]`: devuelve la cabecera y un iterador en streaming de `TraceRecord` (cierra el fichero automáticamente al finalizar o ante error).
- `load_bb_dict(bb_json_path) -> tuple[Optional[int], dict[int, dict]]`: extrae `session_id` y el mapa `bb_id -> nodo` desde `bb.json`.
- `decode_vtype9(vtype)` / `format_vtype9(vtype)`: decodifican los 9 bits bajos de `vtype` (`lmul`, `sew_bits`, `vta`, `vma`, `vill`).

---

## 4. Validaciones e Invariantes

Al procesar una traza, el script comprueba automáticamente:

1. **Cabecera válida**: verifica el magic `"REDY"` (`0x59444552`) y que el primer registro sea `REC_HEADER`.
2. **Integridad de registros**: lanza `ValueError` si encuentra un registro truncado o un `rec_type` desconocido.
3. **Coincidencia con `bb.json`**: si se pasa `--bb-json`, compara `header.session_id` con el `session_id` del JSON (`OK` o `MISMATCH`).
4. **Cierre limpio (`REC_EOF`)**: informa en el resumen si la traza está truncada (sin `REC_EOF`) o si `total_bb_execs` no coincide con el número de `REC_BB_EXEC` leídos.
