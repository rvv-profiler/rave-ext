# Configuración del Entorno y Compilación

En este documento se describen los pasos necesarios para preparar el entorno de trabajo y así usar rave-extended.

---

## 1. Variables de Entorno (`entorno.sh`)

En la raíz del repositorio se proporciona el script [`entorno.sh`](../../entorno.sh), que contiene las variables recomendadas para habilitar el profiling extendido:

```bash
# Habilita el registro de instrucciones escalares, sin el, tampoco registraremos las dependencias entre instrucciones vectoriales y escalares
export RAVE_TRACE_SCALAR=1
export RAVE_PRINT_REPORT=1
export RAVE_TRACE_EXTENDED=1

# Keep VLEN set like this if you want to extract VLEN metrics later; otherwise, they won't be accurate (the rest will be, though)
export RAVE_VLEN=16384

# Permite fijar la distancia máxima entre instrucciones para detectar dependencias
export RAVE_RAW_DIST=10
export RAVE_WAR_DIST=10
export RAVE_WAW_DIST=10
export RAVE_DEBUG_INFO=0

# Salida JSON del reporte (opcional).
#   RAVE_PRINT_JSON=1  activa el volcado JSON.
#   RAVE_JSON_NAME     fichero de salida (si esta vacio, se usa <binario>_rave.json).
export RAVE_PRINT_JSON=1
export RAVE_JSON_NAME=rave_json.json

# Traza dinámica de instrucciones (formato binario para el simulador)
# Requiere RAVE_TRACE_BB=1 para emitir los registros REC_BB_EXEC
export RAVE_INST_TRACE_ENABLED=0
export RAVE_INST_TRACE_NAME=trace_cpu0.dyn.bin

# Traza de bloques básicos (opcional y para el simulador)
export RAVE_TRACE_BB=0
export RAVE_BB_JSON_NAME=rave_bb_analysis.json

# Trazas Paraver (.prv) - Desactivadas por defecto
export RAVE_PRINT_PRV=0
export RAVE_PRV_NAME=""
```

### Aplicar la Configuración
Ejecuta siempre este comando en tu sesión de terminal antes de emular:

```bash
source entorno.sh
```

---

## 2. Compilación del Plugin RAVE

Para compilar RAVE:

```bash
# Compilar para RVV 1.0 (predeterminado - no recomendado RVV 0.7 ya que no se garantiza fiabilidad)
# Si lo has compilado con anterioridad y has modificado algún .h
rm -rf build/qemu-rave rave_sources/obj && make
# Compilación estándar (equivale a `make`):
make RAVE
# Compilación sin código legacy (-DRAVE_NO_LEGACY):
make rave_extended
```

---

## 3. Scripts de Ejecución (`rave-1_0.sh` y `rave-0_7_1.sh`)

Los scripts de ejecución ubicados en [`rave_sources/scripts/rvv/`](../../rave_sources/scripts/rvv/) han sido actualizados en `feature/extended` para reenviar automáticamente todas las nuevas variables de entorno como argumentos de plugin a QEMU:

- **Para RVV 1.0:** [`rave_sources/scripts/rvv/rave-1_0.sh`](../../rave_sources/scripts/rvv/rave-1_0.sh)
- **Para RVV 0.7.1:** [`rave_sources/scripts/rvv/rave-0_7_1.sh`](../../rave_sources/scripts/rvv/rave-0_7_1.sh)

Ambos scripts traducen las variables del entorno a la sintaxis esperada por QEMU (`-plugin ...`).
### Sintaxis Básica de Ejecución (con esos scripts)
```bash
./rave_sources/scripts/rvv/rave-1_0.sh ./tu_binario_riscv 
```

## 4. Ejecución normal

Si tienes la carpeta `build/qemu-rave/RVV-1_0/bin` en tu `PATH` (o un alias):

```bash
export PATH="$PWD/build/qemu-rave/RVV-1_0/bin:$PATH"
source entorno.sh
rave tuprograma [argumentos]
```

Si no quieres modificar el `PATH`, ejecútalo directamente con su ruta:

```bash
source entorno.sh
./build/qemu-rave/RVV-1_0/bin/rave tuprograma [argumentos]
```

Ejemplos rápidos:

```bash
# Salida JSON del profiler
rave --json salida.json tuprograma [argumentos]

# Traza binaria y diccionario de bloques básicos para el simulador (sin utilizar entorno.sh)
RAVE_TRACE_BB=1 RAVE_INST_TRACE_ENABLED=1 rave tuprograma [argumentos]
```