#!/usr/bin/env python3
"""
visualize_cfg.py

Visualizador Web Interactivo para el Grafo de Control (CFG / Bloques Básicos y Aristas) de RAVE.
Permite inspeccionar:
- Grafo dirigido jerárquico de Bloques Básicos (nodos) y Transiciones (aristas con frecuencias).
- Al hacer clic en cualquier bloque básico, visualiza el código ensamblador que representa desde el bb.json.

Uso:
    python3 visualize_cfg.py <fichero_bb.json> [--port 8080] [--no-browser]
"""

import sys
import os
import json
import argparse
import webbrowser
from http.server import HTTPServer, SimpleHTTPRequestHandler
import urllib.parse

HTML_TEMPLATE = r"""<!DOCTYPE html>
<html lang="es">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>RAVE - Visualizador de Grafo de Control (CFG) y Código</title>
    <!-- Vis.js Network para grafos interactivos -->
    <script type="text/javascript" src="https://unpkg.com/vis-network/standalone/umd/vis-network.min.js"></script>
    <style>
        :root {
            --bg-color: #111317;
            --surface-color: #171a20;
            --surface-hover: #22262f;
            --border-color: #2b313c;
            --text-main: #e5e7eb;
            --text-muted: #8b93a1;
            --accent-blue: #93c5fd;
            --accent-green: #6ee7b7;
            --accent-amber: #d6a85a;
            --accent-rose: #e06c75;
            --accent-purple: #b4a7d6;
        }

        * {
            box-sizing: border-box;
            margin: 0;
            padding: 0;
        }

        body {
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
            background-color: var(--bg-color);
            color: var(--text-main);
            display: flex;
            height: 100vh;
            overflow: hidden;
        }

        /* Barra Lateral Izquierda */
        #sidebar {
            width: 440px;
            min-width: 380px;
            background-color: var(--surface-color);
            border-right: 1px solid var(--border-color);
            display: flex;
            flex-direction: column;
            z-index: 10;
        }

        #header {
            padding: 14px 18px;
            border-bottom: 1px solid var(--border-color);
            background-color: var(--surface-color);
        }

        #header h1 {
            font-size: 1.05rem;
            font-weight: 600;
            color: var(--text-main);
            letter-spacing: 0.01em;
        }

        #header p {
            font-size: 0.78rem;
            color: var(--text-muted);
            margin-top: 3px;
        }

        /* Controles y Carga de Ficheros */
        #controls {
            padding: 12px 18px;
            border-bottom: 1px solid var(--border-color);
            display: flex;
            flex-direction: column;
            gap: 8px;
            background-color: rgba(15, 23, 42, 0.4);
        }

        .upload-row {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 8px;
        }

        .btn {
            background-color: var(--surface-hover);
            color: var(--text-main);
            border: 1px solid var(--border-color);
            padding: 6px 10px;
            border-radius: 6px;
            font-size: 0.78rem;
            cursor: pointer;
            transition: all 0.2s;
            font-weight: 500;
            text-align: center;
        }

        .btn:hover {
            background-color: #475569;
            border-color: var(--accent-blue);
        }

        .btn.active {
            background-color: #0284c7;
            border-color: var(--accent-blue);
            color: white;
        }

        .file-upload-btn {
            background-color: #0369a1;
            color: white;
            border: none;
            padding: 6px 8px;
            border-radius: 6px;
            font-size: 0.75rem;
            cursor: pointer;
            font-weight: 600;
            text-align: center;
            display: block;
            width: 100%;
        }

        .file-upload-btn:hover {
            background-color: #0284c7;
        }

        input[type="file"] {
            display: none;
        }

        /* Resumen global */
        #summary-stats {
            padding: 10px 18px;
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 8px;
            border-bottom: 1px solid var(--border-color);
            font-size: 0.8rem;
        }

        .stat-card {
            background-color: rgba(15, 23, 42, 0.6);
            padding: 6px 10px;
            border-radius: 6px;
            border: 1px solid rgba(255, 255, 255, 0.05);
        }

        .stat-card .val {
            font-size: 1rem;
            font-weight: bold;
            color: var(--accent-blue);
            margin-top: 2px;
        }

        .stat-card .lbl {
            font-size: 0.68rem;
            color: var(--text-muted);
            text-transform: uppercase;
        }

        /* Pestañas de la barra lateral */
        .tab-bar {
            display: flex;
            border-bottom: 1px solid var(--border-color);
            background: rgba(15, 23, 42, 0.3);
        }

        .tab-btn {
            flex: 1;
            padding: 9px;
            text-align: center;
            font-size: 0.8rem;
            font-weight: 600;
            background: transparent;
            border: none;
            color: var(--text-muted);
            cursor: pointer;
            border-bottom: 2px solid transparent;
        }

        .tab-btn.active {
            color: var(--accent-blue);
            border-bottom: 2px solid var(--accent-blue);
            background: rgba(56, 189, 248, 0.05);
        }

        /* Paneles de Contenido */
        #pane-container {
            flex: 1;
            overflow-y: auto;
            padding: 14px 18px;
        }

        .tab-content {
            display: none;
        }

        .tab-content.active {
            display: block;
        }

        /* Visor de Código Ensamblador */
        .code-viewer {
            background-color: #0b1120;
            border: 1px solid #1e293b;
            border-radius: 8px;
            overflow: hidden;
            font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, "Liberation Mono", monospace;
            font-size: 0.78rem;
            margin-top: 10px;
        }

        .code-header {
            background-color: #1e293b;
            padding: 6px 12px;
            color: var(--text-muted);
            font-size: 0.72rem;
            border-bottom: 1px solid #334155;
            display: flex;
            justify-content: space-between;
        }

        .code-table {
            width: 100%;
            border-collapse: collapse;
        }

        .code-row {
            border-bottom: 1px solid rgba(255, 255, 255, 0.03);
            transition: background 0.15s;
        }

        .code-row:hover {
            background-color: rgba(56, 189, 248, 0.08);
        }

        .code-row.vector-row {
            background-color: rgba(34, 197, 94, 0.04);
        }

        .code-cell {
            padding: 5px 8px;
            vertical-align: top;
            white-space: nowrap;
        }

        .pc-cell {
            color: var(--accent-purple);
            font-weight: 600;
            width: 80px;
        }

        .bin-cell {
            color: #64748b;
            width: 75px;
        }

        .asm-cell {
            color: var(--text-main);
            font-weight: 500;
        }

        .asm-mnemonic {
            color: var(--accent-blue);
            font-weight: bold;
        }

        .asm-mnemonic.vec {
            color: var(--accent-green);
        }

        .badge-cell {
            text-align: right;
            padding-right: 8px;
        }

        .badge {
            display: inline-block;
            font-size: 0.65rem;
            padding: 1px 5px;
            border-radius: 4px;
            background: #334155;
            color: #cbd5e1;
            margin-left: 2px;
        }

        .badge-vec {
            background: #14532d;
            color: #86efac;
            border: 1px solid #22c55e;
        }

        /* Cajas de detalles y leyendas */
        .detail-box {
            background-color: rgba(15, 23, 42, 0.6);
            border: 1px solid var(--border-color);
            border-radius: 8px;
            padding: 12px;
            margin-bottom: 12px;
        }

        .detail-box h3 {
            font-size: 0.95rem;
            margin-bottom: 8px;
            color: var(--accent-blue);
            display: flex;
            justify-content: space-between;
        }

        .detail-row {
            display: flex;
            justify-content: space-between;
            font-size: 0.8rem;
            margin-bottom: 5px;
        }

        .detail-row .val {
            font-family: monospace;
            font-weight: bold;
        }

        /* Área Principal del Grafo */
        #graph-container {
            flex: 1;
            height: 100vh;
            position: relative;
            background: radial-gradient(circle, #1e293b 10%, #0f172a 90%);
        }

        #network {
            width: 100%;
            height: 100%;
        }

        #hint-overlay {
            position: absolute;
            bottom: 14px;
            right: 14px;
            background: rgba(15, 23, 42, 0.85);
            border: 1px solid var(--border-color);
            padding: 6px 12px;
            border-radius: 6px;
            font-size: 0.72rem;
            color: var(--text-muted);
            pointer-events: none;
        }
    </style>
</head>
<body>

    <!-- Panel Lateral Izquierdo -->
    <div id="sidebar">
        <div id="header">
            <h1>RAVE CFG &amp; Code Inspector</h1>
            <p id="sub-title">Cargando datos del profiler...</p>
        </div>

        <div id="summary-stats">
            <div class="stat-card">
                <div class="lbl">Bloques Únicos</div>
                <div id="stat-total-bbs" class="val">-</div>
            </div>
            <div class="stat-card">
                <div class="lbl">Aristas (Caminos)</div>
                <div id="stat-total-edges" class="val">-</div>
            </div>
            <div class="stat-card">
                <div class="lbl">BBs Ejecutados</div>
                <div id="stat-total-execs" class="val">-</div>
            </div>
            <div class="stat-card">
                <div class="lbl">% Vectorial</div>
                <div id="stat-vec-ratio" class="val" style="color: var(--accent-green);">-</div>
            </div>
        </div>

        <!-- Pestañas: Código Ensamblador vs Métricas -->
        <div class="tab-bar">
            <button id="tab-code-btn" class="tab-btn active" onclick="switchTab('code')">Código Ensamblador</button>
            <button id="tab-metrics-btn" class="tab-btn" onclick="switchTab('metrics')">Métricas del Bloque</button>
        </div>

        <div id="pane-container">
            <!-- Pestaña 1: Código Ensamblador del Bloque -->
            <div id="tab-code" class="tab-content active">
                <div id="code-content">
                    <p style="color: var(--text-muted); font-size: 0.85rem; text-align: center; margin-top: 40px;">
                        Haz clic en cualquier bloque básico del grafo para desplegar el código ensamblador que lo compone.
                    </p>
                </div>
            </div>

            <!-- Pestaña 2: Métricas Detalladas -->
            <div id="tab-metrics" class="tab-content">
                <div id="metrics-content">
                    <p style="color: var(--text-muted); font-size: 0.85rem; text-align: center; margin-top: 40px;">
                        Selecciona un nodo o arista en el grafo para inspeccionar su perfil de ejecución.
                    </p>
                </div>
            </div>
        </div>
    </div>

    <!-- Área Principal de Red (Grafo) -->
    <div id="graph-container">
        <div id="network"></div>
        <div id="hint-overlay">Rueda: Zoom | Arrastrar: Mover | Clic: Abrir código del bloque</div>
    </div>

    <script>
        // Datos iniciales inyectados desde Python
        let cfgData = __INITIAL_DATA__;
        let network = null;
        let selectedNode = null;

        function switchTab(tabName) {
            document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
            document.querySelectorAll('.tab-content').forEach(c => c.classList.remove('active'));

            if (tabName === 'code') {
                document.getElementById('tab-code-btn').classList.add('active');
                document.getElementById('tab-code').classList.add('active');
            } else {
                document.getElementById('tab-metrics-btn').classList.add('active');
                document.getElementById('tab-metrics').classList.add('active');
            }
        }

        function initGraph(data) {
            cfgData = data;
            const container = document.getElementById('network');
            const nodes = data.nodes || [];
            const edges = data.edges || [];

            let totalDynInsns = 0;
            let totalDynVec = 0;
            let totalExecs = 0;
            let maxExec = 1;

            nodes.forEach(n => {
                const total = n.metrics ? n.metrics.instructions.total : (n.num_insns || 0);
                const vec = n.metrics ? n.metrics.instructions.vector : (n.num_vec_insns || 0);
                const exec = n.metrics ? n.metrics.execution_count : (n.exec_count || 1);
                totalDynInsns += (total * exec);
                totalDynVec += (vec * exec);
                totalExecs += exec;
                if (exec > maxExec) maxExec = exec;
            });

            document.getElementById('stat-total-bbs').innerText = nodes.length;
            document.getElementById('stat-total-edges').innerText = edges.length;
            document.getElementById('stat-total-execs').innerText = totalExecs.toLocaleString();
            const globalVecPct = totalDynInsns > 0 ? ((totalDynVec / totalDynInsns) * 100).toFixed(1) : "0.0";
            document.getElementById('stat-vec-ratio').innerText = globalVecPct + "%";
            document.getElementById('sub-title').innerText = `${nodes.length} bloques | ${edges.length} aristas | ${totalExecs.toLocaleString()} ejecuciones`;

            // Preparar Nodos Vis.js
            const visNodes = nodes.map(n => {
                const total = n.metrics ? n.metrics.instructions.total : (n.num_insns || 0);
                const vec = n.metrics ? n.metrics.instructions.vector : (n.num_vec_insns || 0);
                const exec = n.metrics ? n.metrics.execution_count : (n.exec_count || 1);
                const ratio = total > 0 ? (vec / total) : 0;
                const dynShare = totalDynInsns > 0 ? ((total * exec) / totalDynInsns * 100) : 0;

                const startPc = n.pc ? n.pc.start : (n.start_pc || "");
                const endPc = n.pc ? n.pc.end : (n.end_pc || "");

                // Coloreado según densidad vectorial
                let bg = "#1c212b"; // Escalar
                let border = "#3a4352";
                if (ratio > 0.5) {
                    bg = "#173829"; // Vectorial
                    border = "#34a86e";
                } else if (ratio > 0) {
                    bg = "#2b2517"; // Mezcla
                    border = "#a6823c";
                }

                if (dynShare >= 5.0) border = "#c95c68"; // Hotspot

                const label = `BB #${n.id}\n[${startPc.slice(-6)}..${endPc.slice(-6)}]\n${total} ins (${vec}v)\n${exec.toLocaleString()}x`;

                return {
                    id: n.id,
                    label: label,
                    shape: 'box',
                    margin: 8,
                    color: {
                        background: bg,
                        border: border,
                        highlight: { background: '#273142', border: '#93c5fd' }
                    },
                    font: { color: '#e5e7eb', face: 'monospace', size: 11, bold: false },
                    borderWidth: dynShare >= 5.0 ? 3 : (ratio > 0 ? 2 : 1.5),
                    title: `BB #${n.id}: ${startPc} - ${endPc}`,
                    rawNode: n,
                    dynShare: dynShare
                };
            });

            // Preparar Aristas Vis.js
            let maxEdgeCount = 1;
            edges.forEach(e => { if (e.count > maxEdgeCount) maxEdgeCount = e.count; });

            const visEdges = edges.map((e, idx) => {
                const width = Math.max(1.2, Math.min(7, (e.count / maxEdgeCount) * 7));
                const isHeavy = (e.count / maxEdgeCount) > 0.2;

                return {
                    id: `edge_${idx}`,
                    from: e.src,
                    to: e.dst,
                    arrows: 'to',
                    width: width,
                    color: { color: isHeavy ? '#c95c68' : '#4b5563', highlight: '#93c5fd' },
                    label: e.count > 1 ? `${e.count.toLocaleString()}x` : '',
                    font: { color: '#94a3b8', size: 9, align: 'middle', background: 'rgba(15, 23, 42, 0.7)' },
                    smooth: { type: 'cubicBezier', forceDirection: 'vertical', roundness: 0.3 },
                    rawEdge: e
                };
            });

            const graphData = {
                nodes: new vis.DataSet(visNodes),
                edges: new vis.DataSet(visEdges)
            };

            const options = {
                layout: {
                    hierarchical: {
                        direction: 'UD',
                        sortMethod: 'directed',
                        levelSeparation: 110,
                        nodeSpacing: 160,
                        treeSpacing: 180
                    }
                },
                physics: {
                    enabled: false
                },
                interaction: { hover: true, keyboard: true }
            };

            if (network) network.destroy();
            network = new vis.Network(container, graphData, options);

            // Clic en Nodo -> Mostrar Código y Métricas
            network.on("selectNode", function (params) {
                const nodeId = params.nodes[0];
                const found = visNodes.find(n => n.id === nodeId);
                if (found) {
                    selectedNode = found;
                    renderNodeCode(found.rawNode);
                    renderNodeMetrics(found.rawNode, found.dynShare);
                }
            });

            // Clic en Arista
            network.on("selectEdge", function (params) {
                if (params.nodes.length === 0 && params.edges.length > 0) {
                    const edgeId = params.edges[0];
                    const found = visEdges.find(e => e.id === edgeId);
                    if (found) renderEdgeMetrics(found.rawEdge);
                }
            });
        }

        // Renderiza el código ensamblador de un bloque básico seleccionado
        function renderNodeCode(n) {
            const startStr = n.pc ? n.pc.start : (n.start_pc || "0");
            const endStr = n.pc ? n.pc.end : (n.end_pc || "0");

            let html = `
                <div class="detail-box">
                    <h3>Bloque Básico #${n.id} <span style="font-size: 0.75rem; color: var(--text-muted); font-family: monospace;">${startStr} .. ${endStr}</span></h3>
                    <div style="font-size: 0.78rem; color: var(--text-muted); margin-bottom: 6px;">
                        Instrucciones en el bloque: <b>${n.metrics ? n.metrics.instructions.total : n.num_insns}</b>
                    </div>
                </div>
            `;

            if (n.instructions && n.instructions.length > 0) {
                const ufLabels = ["scalar", "v_cfg", "v_mem", "v_alu", "v_fpu", "v_fused", "v_perm"];
                const formatReg = (r) => {
                    if (r < 0) return "";
                    if (r < 32) return `x${r}`;
                    if (r < 64) return `f${r - 32}`;
                    if (r < 96) return `v${r - 64}`;
                    return `r${r}`;
                };

                html += `
                    <div class="code-viewer">
                        <div class="code-header">
                            <span># | ENSAMBLADOR</span>
                            <span>UNIDAD FUNCIONAL | REGS (DST &larr; SRCS)</span>
                        </div>
                        <table class="code-table">
                `;

                n.instructions.forEach((insn, idx) => {
                    let asmText = "";
                    let ufId = 0;
                    let dsts = [];
                    let srcs = [];

                    if (Array.isArray(insn)) {
                        asmText = insn[0] || "";
                        ufId = insn[1] || 0;
                        dsts = insn[2] || [];
                        srcs = insn[3] || [];
                    } else if (typeof insn === "string") {
                        asmText = insn;
                    }

                    const isVec = ufId > 0 || asmText.trim().startsWith("v");
                    const mnemClass = isVec ? "asm-mnemonic vec" : "asm-mnemonic";
                    const ufName = ufLabels[ufId] || `uf_${ufId}`;

                    let mnem = "";
                    let rest = "";
                    const parts = asmText.trim().split(/\s+/);
                    if (parts.length > 0) {
                        mnem = parts[0];
                        rest = asmText.slice(asmText.indexOf(mnem) + mnem.length);
                    }

                    const dstStr = dsts.map(formatReg).filter(Boolean).join(", ");
                    const srcStr = srcs.map(formatReg).filter(Boolean).join(", ");
                    let depStr = "";
                    if (dstStr || srcStr) {
                        depStr = `${dstStr || "-"} &larr; ${srcStr || "-"}`;
                    }

                    let badges = `<span class="badge ${isVec ? 'badge-vec' : ''}">${ufName}</span>`;
                    if (depStr) {
                        badges += ` <span style="font-family: monospace; font-size: 0.72rem; color: var(--text-muted);">${depStr}</span>`;
                    }

                    html += `
                        <tr class="code-row ${isVec ? 'vector-row' : ''}">
                            <td class="code-cell pc-cell" style="width: 35px; color: var(--text-muted);">#${idx + 1}</td>
                            <td class="code-cell asm-cell"><span class="${mnemClass}">${mnem}</span> <span style="color: #cbd5e1;">${rest}</span></td>
                            <td class="code-cell badge-cell">${badges}</td>
                        </tr>
                    `;
                });

                html += `
                        </table>
                    </div>
                `;
            } else {
                html += `
                    <div style="background: rgba(15, 23, 42, 0.6); padding: 20px; border-radius: 8px; border: 1px dashed var(--border-color); text-align: center; font-size: 0.8rem; color: var(--text-muted); margin-top: 10px;">
                        <p>Este bloque básico no contiene instrucciones detalladas en el <code>bb.json</code>.</p>
                    </div>
                `;
            }

            document.getElementById('code-content').innerHTML = html;
        }

        // Renderiza las métricas en la pestaña de métricas
        function renderNodeMetrics(n, dynShare) {
            const total = n.metrics ? n.metrics.instructions.total : (n.num_insns || 0);
            const vec = n.metrics ? n.metrics.instructions.vector : (n.num_vec_insns || 0);
            const scalar = total - vec;
            const exec = n.metrics ? n.metrics.execution_count : (n.exec_count || 1);
            const ratio = total > 0 ? (vec / total * 100).toFixed(1) : 0;
            const startPc = n.pc ? n.pc.start : (n.start_pc || "");
            const endPc = n.pc ? n.pc.end : (n.end_pc || "");

            const html = `
                <div class="detail-box">
                    <h3>Bloque Básico #${n.id} <span style="color: var(--accent-rose); font-size: 0.8rem;">${dynShare.toFixed(2)}% del cómputo</span></h3>
                    <div class="detail-row"><span style="color: var(--text-muted);">PC Inicial:</span><span class="val">${startPc}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">PC Final:</span><span class="val">${endPc}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Total Instrucciones:</span><span class="val">${total}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Inst. Escalares:</span><span class="val">${scalar}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Inst. Vectoriales:</span><span class="val" style="color: var(--accent-green);">${vec} (${ratio}%)</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Veces Ejecutado:</span><span class="val">${exec.toLocaleString()}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Inst. Dinámicas:</span><span class="val">${(total * exec).toLocaleString()}</span></div>
                </div>
            `;
            document.getElementById('metrics-content').innerHTML = html;
        }

        function renderEdgeMetrics(e) {
            switchTab('metrics');
            const html = `
                <div class="detail-box">
                    <h3>Transición (Arista)</h3>
                    <div class="detail-row"><span style="color: var(--text-muted);">Bloque Origen:</span><span class="val">BB #${e.src}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Bloque Destino:</span><span class="val">BB #${e.dst}</span></div>
                    <div class="detail-row"><span style="color: var(--text-muted);">Frecuencia de Salto:</span><span class="val" style="color: var(--accent-rose);">${e.count.toLocaleString()} veces</span></div>
                </div>
            `;
            document.getElementById('metrics-content').innerHTML = html;
        }

        function setLayout(hierarchical) {
            isHierarchical = hierarchical;
            document.getElementById('btn-hierarchical').classList.toggle('active', hierarchical);
            document.getElementById('btn-physics').classList.toggle('active', !hierarchical);
            initGraph(cfgData);
        }

        window.addEventListener('load', () => {
            initGraph(cfgData);
        });
    </script>
</body>
</html>
"""


class CFGServer(SimpleHTTPRequestHandler):
    def __init__(self, *args, json_data=None, **kwargs):
        self.json_data = json_data
        super().__init__(*args, **kwargs)

    def do_GET(self):
        parsed_path = urllib.parse.urlparse(self.path)
        if parsed_path.path in ["/", "/index.html"]:
            self.send_response(200)
            self.send_header("Content-type", "text/html; charset=utf-8")
            self.end_headers()
            data_str = json.dumps(self.json_data if self.json_data else {"nodes": [], "edges": []})
            html_content = HTML_TEMPLATE.replace("__INITIAL_DATA__", data_str)
            self.wfile.write(html_content.encode("utf-8"))
        else:
            self.send_error(404, "Recurso no encontrado")

    def log_message(self, format, *args):
        pass


def main():
    parser = argparse.ArgumentParser(description="Visualizador Web de CFG y Código Ensamblador de RAVE")
    parser.add_argument("json_file", help="Ruta al JSON de bloques básicos (bb.json)")
    parser.add_argument("--port", type=int, default=8080, help="Puerto del servidor local (por defecto: 8080)")
    parser.add_argument("--no-browser", action="store_true", help="No abrir automáticamente el navegador")

    args = parser.parse_args()

    if not os.path.isfile(args.json_file):
        print(f"Error: No se encontró el archivo '{args.json_file}'.", file=sys.stderr)
        sys.exit(1)

    with open(args.json_file, "r", encoding="utf-8") as f:
        cfg_data = json.load(f)
    print(f"[OK] Archivo '{args.json_file}' cargado ({len(cfg_data.get('nodes', []))} nodos, {len(cfg_data.get('edges', []))} aristas).")

    # Iniciar servidor local
    port = args.port
    handler = lambda *a, **k: CFGServer(*a, json_data=cfg_data, **k)

    server = None
    for p in range(port, port + 10):
        try:
            server = HTTPServer(("127.0.0.1", p), handler)
            port = p
            break
        except OSError:
            continue

    if not server:
        print(f"Error: Puertos {port}-{port+9} ocupados.", file=sys.stderr)
        sys.exit(1)

    url = f"http://localhost:{port}"
    print("\n" + "=" * 65)
    print("Visualizador Web RAVE CFG & Inspector de Código en marcha")
    print(f"URL: {url}")
    print("Presiona Ctrl+C para detener el servidor.")
    print("=" * 65 + "\n")

    if not args.no_browser:
        webbrowser.open(url)

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nServidor web detenido.")
        server.server_close()


if __name__ == "__main__":
    main()
