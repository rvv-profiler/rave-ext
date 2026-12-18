#!/usr/bin/env python3
"""Lector e intérprete para trazas dinámicas binarias de RAVE (*.dyn.bin)."""

from __future__ import annotations

import argparse
import json
import struct
import sys
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
from typing import Iterator, Optional

MAGIC_REDY = 0x59444552  # "REDY" en Little-Endian

REC_HEADER = 1
REC_BB_EXEC = 2
REC_VTYPE = 3
REC_SCALAR = 4
REC_MASK = 5
REC_EOF = 255

REC_NAMES = {
    REC_HEADER: "REC_HEADER",
    REC_BB_EXEC: "REC_BB_EXEC",
    REC_VTYPE: "REC_VTYPE",
    REC_SCALAR: "REC_SCALAR",
    REC_MASK: "REC_MASK",
    REC_EOF: "REC_EOF",
}

LMUL_NAMES = {
    0: "m1",
    1: "m2",
    2: "m4",
    3: "m8",
    4: "reserved",
    5: "mf8",
    6: "mf4",
    7: "mf2",
}


def decode_vtype9(vtype: int) -> dict[str, object]:
    """Decodifica los 9 bits bajos de vtype (RVV 1.0)."""
    lmul_code = vtype & 0x7
    sew_code = (vtype >> 3) & 0x7
    vta = (vtype >> 6) & 0x1
    vma = (vtype >> 7) & 0x1
    vill = (vtype >> 8) & 0x1
    sew_bits = (8 << sew_code) if sew_code <= 3 else None
    return {
        "lmul": LMUL_NAMES.get(lmul_code, "?"),
        "sew_bits": sew_bits,
        "sew_code": sew_code,
        "vta": vta,
        "vma": vma,
        "vill": vill,
    }


def format_vtype9(vtype: int) -> str:
    d = decode_vtype9(vtype)
    if d["vill"]:
        return f"0x{vtype:03x} (vill=1)"
    sew_str = f"e{d['sew_bits']}" if d["sew_bits"] is not None else f"sew={d['sew_code']}"
    ta_str = "ta" if d["vta"] else "tu"
    ma_str = "ma" if d["vma"] else "mu"
    return f"0x{vtype:03x} ({sew_str}, {d['lmul']}, {ta_str}, {ma_str})"


@dataclass
class TraceHeader:
    magic: int
    rec_type: int
    version: int
    vlen_bits: int
    elen_bits: int
    cpu_id: int
    init_vtype: int
    session_id: int

    @property
    def magic_ascii(self) -> str:
        return self.magic.to_bytes(4, "little").decode("ascii", errors="replace")


@dataclass
class TraceRecord:
    offset: int
    rec_type: int
    bb_id: Optional[int] = None
    vl_b: Optional[int] = None
    vtype: Optional[int] = None
    insn_idx: Optional[int] = None
    scalar_value: Optional[int] = None
    density: Optional[int] = None
    total_bb_execs: Optional[int] = None
    eof_reserved: Optional[int] = None


def read_header(f) -> TraceHeader:
    raw = f.read(16)
    if len(raw) < 16:
        raise ValueError(f"Archivo demasiado corto para REC_HEADER ({len(raw)} bytes).")
    w0, w1, w2, w3 = struct.unpack("<4I", raw)
    if w0 != MAGIC_REDY:
        raise ValueError(f"Magic inválido: 0x{w0:08x} (esperado 0x{MAGIC_REDY:08x} 'REDY').")
    rec_type = (w1 >> 24) & 0xFF
    if rec_type != REC_HEADER:
        raise ValueError(f"Tipo de cabecera inválido: 0x{rec_type:02x} (esperado 0x{REC_HEADER:02x}).")
    return TraceHeader(
        magic=w0,
        rec_type=rec_type,
        version=(w1 >> 16) & 0xFF,
        vlen_bits=w1 & 0xFFFF,
        elen_bits=(w2 >> 24) & 0xFF,
        cpu_id=(w2 >> 16) & 0xFF,
        init_vtype=w2 & 0xFFFF,
        session_id=w3,
    )


def iter_records(path: Path) -> tuple[TraceHeader, Iterator[TraceRecord]]:
    f = path.open("rb")
    try:
        header = read_header(f)
    except Exception:
        f.close()
        raise

    def _gen() -> Iterator[TraceRecord]:
        try:
            while True:
                offset = f.tell()
                w0_raw = f.read(4)
                if not w0_raw:
                    break
                if len(w0_raw) < 4:
                    raise ValueError(f"Registro truncado en offset 0x{offset:x} ({len(w0_raw)} bytes).")
                (w0,) = struct.unpack("<I", w0_raw)
                rec_type = (w0 >> 24) & 0xFF

                if rec_type == REC_BB_EXEC:
                    yield TraceRecord(offset=offset, rec_type=rec_type, bb_id=w0 & 0xFFFFFF)
                elif rec_type == REC_VTYPE:
                    yield TraceRecord(
                        offset=offset,
                        rec_type=rec_type,
                        vl_b=(w0 >> 9) & 0x7FFF,
                        vtype=w0 & 0x1FF,
                    )
                elif rec_type == REC_SCALAR:
                    rest = f.read(8)
                    if len(rest) < 8:
                        raise ValueError(f"REC_SCALAR truncado en offset 0x{offset:x}.")
                    lo, hi = struct.unpack("<2I", rest)
                    yield TraceRecord(
                        offset=offset,
                        rec_type=rec_type,
                        insn_idx=w0 & 0xFFFFFF,
                        scalar_value=(hi << 32) | lo,
                    )
                elif rec_type == REC_MASK:
                    yield TraceRecord(offset=offset, rec_type=rec_type, density=w0 & 0xFFFFFF)
                elif rec_type == REC_EOF:
                    rest = f.read(8)
                    if len(rest) < 8:
                        raise ValueError(f"REC_EOF truncado en offset 0x{offset:x}.")
                    lo, hi = struct.unpack("<2I", rest)
                    yield TraceRecord(
                        offset=offset,
                        rec_type=rec_type,
                        eof_reserved=w0 & 0xFFFFFF,
                        total_bb_execs=(hi << 32) | lo,
                    )
                else:
                    raise ValueError(f"Tipo de registro desconocido 0x{rec_type:02x} en offset 0x{offset:x}.")
        finally:
            f.close()

    return header, _gen()


def load_bb_dict(bb_json_path: Path) -> tuple[Optional[int], dict[int, dict]]:
    with bb_json_path.open("r", encoding="utf-8") as f:
        data = json.load(f)
    sid_raw = data.get("session_id")
    sid = int(sid_raw) if sid_raw is not None else None
    nodes = {int(n["id"]): n for n in data.get("nodes", []) if "id" in n}
    return sid, nodes


def print_header(header: TraceHeader, bb_session_id: Optional[int] = None) -> None:
    print("=== REC_HEADER (16 bytes) ===")
    print(f"  MAGIC      : 0x{header.magic:08x} ('{header.magic_ascii}')")
    print(f"  VERSION    : {header.version}")
    print(f"  VLEN_BITS  : {header.vlen_bits}")
    print(f"  ELEN_BITS  : {header.elen_bits}")
    print(f"  CPU_ID     : {header.cpu_id}")
    print(f"  INIT_VTYPE : {format_vtype9(header.init_vtype)}")
    print(f"  SESSION_ID : {header.session_id} (0x{header.session_id:08x})")
    if bb_session_id is not None:
        status = "OK (coincide)" if bb_session_id == header.session_id else f"MISMATCH (bb.json={bb_session_id})"
        print(f"  BB_JSON    : {status}")


def format_record(rec: TraceRecord, bb_nodes: Optional[dict[int, dict]] = None) -> str:
    prefix = f"[0x{rec.offset:08x}] {REC_NAMES.get(rec.rec_type, f'0x{rec.rec_type:02x}'):11s}"
    if rec.rec_type == REC_BB_EXEC:
        extra = ""
        if bb_nodes is not None:
            node = bb_nodes.get(rec.bb_id)
            if node:
                pc = node.get("pc", {})
                metrics = node.get("metrics", {})
                extra = (
                    f"  pc=[{pc.get('start', '?')}..{pc.get('end', '?')}]"
                    f" insns={metrics.get('total_insns', '?')}"
                    f" vec={metrics.get('vector_insns', '?')}"
                )
            else:
                extra = "  [BB no encontrado en bb.json]"
        return f"{prefix} bb_id={rec.bb_id}{extra}"
    if rec.rec_type == REC_VTYPE:
        return f"{prefix} vl_b={rec.vl_b} vtype={format_vtype9(rec.vtype or 0)}"
    if rec.rec_type == REC_SCALAR:
        val = rec.scalar_value or 0
        signed_val = val - (1 << 64) if (val & (1 << 63)) else val
        return f"{prefix} insn_idx={rec.insn_idx} value=0x{val:016x} ({signed_val})"
    if rec.rec_type == REC_MASK:
        return f"{prefix} density={rec.density}"
    if rec.rec_type == REC_EOF:
        return f"{prefix} total_bb_execs={rec.total_bb_execs} reserved=0x{rec.eof_reserved:06x}"
    return prefix


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Lector de trazas dinámicas binarias RAVE (*.dyn.bin)")
    parser.add_argument("trace", type=Path, help="Ruta al fichero .dyn.bin")
    parser.add_argument("--header", action="store_true", help="Mostrar solo la cabecera y salir")
    parser.add_argument("--dump", action="store_true", help="Volcar todos los registros decodificados")
    parser.add_argument("--limit", type=int, default=None, help="Máximo de registros a mostrar con --dump")
    parser.add_argument("--top", type=int, default=10, help="Top N BBs más ejecutados en el resumen (default: 10)")
    parser.add_argument("--bb-json", type=Path, default=None, help="Ruta opcional a bb.json para anotar BBs y validar session_id")
    args = parser.parse_args(argv)

    bb_session_id: Optional[int] = None
    bb_nodes: Optional[dict[int, dict]] = None
    if args.bb_json is not None:
        bb_session_id, bb_nodes = load_bb_dict(args.bb_json)

    header, records = iter_records(args.trace)
    print_header(header, bb_session_id)

    if args.header:
        return 0

    counts: Counter[int] = Counter()
    bb_counts: Counter[int] = Counter()
    eof_rec: Optional[TraceRecord] = None
    total_records = 0

    if args.dump:
        print("\n=== DUMP DE REGISTROS ===")

    for rec in records:
        total_records += 1
        counts[rec.rec_type] += 1
        if rec.rec_type == REC_BB_EXEC and rec.bb_id is not None:
            bb_counts[rec.bb_id] += 1
        elif rec.rec_type == REC_EOF:
            eof_rec = rec

        if args.dump and (args.limit is None or total_records <= args.limit):
            print(" ", format_record(rec, bb_nodes))

    if args.dump and args.limit is not None and total_records > args.limit:
        print(f"  ... ({total_records - args.limit} registros omitidos por --limit {args.limit})")

    print("\n=== RESUMEN ===")
    print(f"  Total registros : {total_records}")
    for rtype, cnt in sorted(counts.items()):
        print(f"    {REC_NAMES.get(rtype, f'0x{rtype:02x}'):12s}: {cnt}")
    print(f"  BBs únicos      : {len(bb_counts)}")

    if eof_rec is None:
        print("  Estado EOF      : TRUNCADO (no se encontró REC_EOF)")
    else:
        bb_seen = counts.get(REC_BB_EXEC, 0)
        ok = eof_rec.total_bb_execs == bb_seen
        status = "OK" if ok else f"MISMATCH (esperado={eof_rec.total_bb_execs}, leídos={bb_seen})"
        print(f"  Estado EOF      : {status}")

    if bb_counts and args.top > 0:
        print(f"\n=== TOP {min(args.top, len(bb_counts))} BBs ===")
        for bb_id, cnt in bb_counts.most_common(args.top):
            pct = 100.0 * cnt / max(1, counts.get(REC_BB_EXEC, 1))
            extra = ""
            if bb_nodes is not None and bb_id in bb_nodes:
                pc = bb_nodes[bb_id].get("pc", {})
                extra = f"  pc=[{pc.get('start', '?')}..{pc.get('end', '?')}]"
            print(f"  BB {bb_id:6d} : {cnt:8d} ({pct:5.2f}%){extra}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
