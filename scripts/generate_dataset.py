#!/usr/bin/env python3
"""
Generador de dataset multiclase realista y balanceado de componentes en protoboard
en formato estándar YOLOv8 (compatible con Roboflow, Ultralytics y OpenCV DNN).

Clases (data.yaml):
  0: Capacitor  (cerámico disco, monolítico y electrolítico radial)
  1: Diode      (rectificador 1N4007 epóxico y señal 1N4148 vidrio)
  2: IC         (encapsulados DIP-8, DIP-14, DIP-16 sobre el canal central)
  3: Jumper     (cables puente horizontales, verticales y rieles de alimentación)
  4: LED        (LEDs de 3mm/5mm difusos y transparentes en múltiples colores)
  5: Resistor   (resistencias axiales de carbón/película metálica con bandas EIA y estilo Demo)

Incluye:
  - Circuitos curados de referencia en valid/ (rf_01 .. rf_06) para pruebas interactivas.
  - Aleatorización de dominio fotográfica (texturas ABS, sombras 3D, iluminación direccional,
    perspectiva homográfica leve, ruido de sensor, desenfoque e imágenes negativas de placa vacía
    para suprimir falsos positivos en agujeros y rieles).
"""

from __future__ import annotations

import argparse
import math
import random
import shutil
from dataclasses import dataclass
from pathlib import Path
from typing import List, Tuple

import cv2
import numpy as np

CLASS_NAMES = ["Capacitor", "Diode", "IC", "Jumper", "LED", "Resistor"]

# Geometría canónica de la protoboard (coincide con ProtoboardAnalyzer en C++)
CANON_W = 800
CANON_H = 500
COLS_X = [60 + c * 20 for c in range(35)]          # Columnas 1..35 (x = 60..740)
TOP_ROWS_Y = [110, 135, 160, 185, 210]             # Filas A..E
BOT_ROWS_Y = [290, 315, 340, 365, 390]             # Filas F..J
BUS_Y = [55, 68, 432, 445]                         # Buses +, - sup e inf


@dataclass
class BoxItem:
    class_id: int
    x1: float
    y1: float
    x2: float
    y2: float

    def rect_tuple(self) -> Tuple[int, int, int, int]:
        return int(round(self.x1)), int(round(self.y1)), int(round(self.x2)), int(round(self.y2))


EIA_BAND_COLORS_BGR = [
    (25, 25, 25),     # 0 Negro
    (30, 65, 125),    # 1 Marrón
    (30, 30, 210),    # 2 Rojo
    (20, 120, 235),   # 3 Naranja
    (20, 210, 235),   # 4 Amarillo
    (45, 165, 45),    # 5 Verde
    (200, 90, 25),    # 6 Azul
    (180, 50, 160),   # 7 Violeta
]


def boxes_overlap(a: BoxItem, b: BoxItem, pad: float = 6.0) -> bool:
    return not (
        a.x2 + pad < b.x1
        or b.x2 + pad < a.x1
        or a.y2 + pad < b.y1
        or b.y2 + pad < a.y1
    )


def create_clean_canonical_board() -> np.ndarray:
    """Genera el lienzo canónico exacto usado en las muestras interactivas de referencia."""
    board = np.full((CANON_H, CANON_W, 3), (238, 242, 242), dtype=np.uint8)
    # Nota: OpenCV usa BGR -> (238, 242, 242) casi blanco cálido
    board[:] = (238, 242, 242)

    cv2.line(board, (40, 45), (760, 45), (40, 40, 220), 2, cv2.LINE_AA)
    cv2.line(board, (40, 75), (760, 75), (220, 80, 40), 2, cv2.LINE_AA)
    cv2.line(board, (40, 425), (760, 425), (40, 40, 220), 2, cv2.LINE_AA)
    cv2.line(board, (40, 455), (760, 455), (220, 80, 40), 2, cv2.LINE_AA)

    cv2.rectangle(board, (40, 235), (760, 265), (210, 215, 215), cv2.FILLED)

    for col in range(60, 741, 20):
        if (col - 60) % 120 != 100:
            for by in BUS_Y:
                cv2.circle(board, (col, by), 3, (90, 90, 90), cv2.FILLED)

    for col in COLS_X:
        for ry in TOP_ROWS_Y + BOT_ROWS_Y:
            cv2.circle(board, (col, ry), 3, (85, 85, 85), cv2.FILLED)

    return board


def create_photorealistic_board(rng: random.Random) -> np.ndarray:
    """Crea una protoboard realista con variación de tono plástico, biseles de cavidades y serigrafía."""
    # Tono del plástico ABS (blanco frío, crema laboratorio o marfil suave)
    base_b = rng.randint(212, 246)
    base_g = min(252, base_b + rng.randint(0, 8))
    base_r = min(254, base_g + rng.randint(0, 8))

    # Posible borde de mesa alrededor si simulamos encuadre ligeramente abierto
    board = np.full((CANON_H, CANON_W, 3), (base_b, base_g, base_r), dtype=np.uint8)

    # Grano sutil del plástico moldeado
    grain = np.random.default_rng(rng.randint(0, 10_000_000)).normal(0, 2.2, (CANON_H, CANON_W, 1))
    board = np.clip(board.astype(np.float32) + grain, 0, 255).astype(np.uint8)

    if rng.random() < 0.35:
        desk_col = random.choice([(45, 52, 60), (65, 95, 130), (50, 75, 55), (85, 85, 90), (140, 150, 160)])
        margin_x = rng.randint(8, 24)
        margin_y = rng.randint(6, 18)
        framed = np.full((CANON_H, CANON_W, 3), desk_col, dtype=np.uint8)
        framed[margin_y:CANON_H - margin_y, margin_x:CANON_W - margin_x] = board[
            margin_y:CANON_H - margin_y, margin_x:CANON_W - margin_x
        ]
        cv2.rectangle(
            framed,
            (margin_x, margin_y),
            (CANON_W - margin_x, CANON_H - margin_y),
            (165, 170, 175),
            2,
            cv2.LINE_AA,
        )
        board = framed

    # Ranuras de separación de buses y canal central con sombreado 3D
    trench_col = (max(140, base_b - 32), max(145, base_g - 32), max(145, base_r - 32))
    cv2.rectangle(board, (36, 234), (764, 266), trench_col, cv2.FILLED)
    cv2.line(board, (36, 235), (764, 235), (max(100, base_b - 65),) * 3, 2)
    cv2.line(board, (36, 265), (764, 265), (min(255, base_b + 8),) * 3, 1)

    for sep_y in [90, 410]:
        cv2.line(board, (36, sep_y), (764, sep_y), (max(150, base_b - 28),) * 3, 2)

    # Líneas impresas de buses (+ rojo, - azul/negro)
    red_bus = (rng.randint(30, 65), rng.randint(30, 65), rng.randint(185, 235))
    blue_bus = (rng.randint(175, 230), rng.randint(65, 110), rng.randint(25, 55))
    bus_thick = rng.choice([1, 2, 2])
    cv2.line(board, (45, 45), (755, 45), red_bus, bus_thick, cv2.LINE_AA)
    cv2.line(board, (45, 76), (755, 76), blue_bus, bus_thick, cv2.LINE_AA)
    cv2.line(board, (45, 424), (755, 424), red_bus, bus_thick, cv2.LINE_AA)
    cv2.line(board, (45, 456), (755, 456), blue_bus, bus_thick, cv2.LINE_AA)

    # Agujeros cuadrados/achaflanados realistas de inserción (clave para que el modelo NO los detecte)
    hole_dark = rng.randint(42, 82)
    hole_bevel = max(120, base_b - 48)
    square_holes = rng.random() < 0.72

    def draw_pinhole(px: int, py: int) -> None:
        if square_holes:
            cv2.rectangle(board, (px - 4, py - 4), (px + 4, py + 4), (hole_bevel, hole_bevel, hole_bevel), cv2.FILLED)
            cv2.rectangle(board, (px - 2, py - 2), (px + 2, py + 2), (hole_dark, hole_dark, hole_dark), cv2.FILLED)
        else:
            cv2.circle(board, (px, py), 4, (hole_bevel, hole_bevel, hole_bevel), cv2.FILLED, cv2.LINE_AA)
            cv2.circle(board, (px, py), 2, (hole_dark, hole_dark, hole_dark), cv2.FILLED, cv2.LINE_AA)

    for col in COLS_X:
        if (col - 60) % 120 != 100:
            for by in BUS_Y:
                draw_pinhole(col, by)
        for ry in TOP_ROWS_Y + BOT_ROWS_Y:
            draw_pinhole(col, ry)

    # Serigrafía ocasional de filas y columnas
    if rng.random() < 0.75:
        ink = (135, 135, 135)
        for idx, ch in enumerate("ABCDE"):
            cv2.putText(board, ch, (42, TOP_ROWS_Y[idx] + 4), cv2.FONT_HERSHEY_SIMPLEX, 0.32, ink, 1, cv2.LINE_AA)
        for idx, ch in enumerate("FGHIJ"):
            cv2.putText(board, ch, (42, BOT_ROWS_Y[idx] + 4), cv2.FONT_HERSHEY_SIMPLEX, 0.32, ink, 1, cv2.LINE_AA)
        for c_idx in range(0, 35, 5):
            col_num = str(c_idx + 1)
            cx = COLS_X[c_idx] - 5
            cv2.putText(board, col_num, (cx, 101), cv2.FONT_HERSHEY_SIMPLEX, 0.28, ink, 1, cv2.LINE_AA)
            cv2.putText(board, col_num, (cx, 405), cv2.FONT_HERSHEY_SIMPLEX, 0.28, ink, 1, cv2.LINE_AA)

    return board


def draw_soft_shadow(img: np.ndarray, x1: int, y1: int, x2: int, y2: int, dx: int = 3, dy: int = 4, alpha: float = 0.20) -> None:
    sx1 = max(0, min(CANON_W - 1, x1 + dx))
    sy1 = max(0, min(CANON_H - 1, y1 + dy))
    sx2 = max(0, min(CANON_W, x2 + dx))
    sy2 = max(0, min(CANON_H, y2 + dy))
    if sx2 <= sx1 or sy2 <= sy1:
        return
    roi = img[sy1:sy2, sx1:sx2]
    img[sy1:sy2, sx1:sx2] = (roi.astype(np.float32) * (1.0 - alpha)).astype(np.uint8)


def draw_metallic_leads(img: np.ndarray, p1: Tuple[int, int], p2: Tuple[int, int], thickness: int = 2) -> None:
    cv2.line(img, (p1[0] + 1, p1[1] + 2), (p2[0] + 1, p2[1] + 2), (95, 95, 95), thickness, cv2.LINE_AA)
    cv2.line(img, p1, p2, (168, 174, 180), thickness, cv2.LINE_AA)
    cv2.circle(img, p1, 2, (120, 125, 130), cv2.FILLED, cv2.LINE_AA)
    cv2.circle(img, p2, 2, (120, 125, 130), cv2.FILLED, cv2.LINE_AA)


def render_resistor(
    img: np.ndarray,
    p1: Tuple[int, int],
    p2: Tuple[int, int],
    rng: random.Random,
    demo_style: bool = False,
) -> BoxItem:
    """Dibuja una resistencia axial (clase 5) horizontal o vertical."""
    x1, y1 = p1
    x2, y2 = p2
    horiz = abs(x2 - x1) >= abs(y2 - y1)

    if demo_style:
        cv2.line(img, p1, p2, (120, 120, 120), 3, cv2.LINE_AA)
        if horiz:
            cx = (x1 + x2) // 2
            cy = (y1 + y2) // 2
            bw = max(36, min(64, abs(x2 - x1) // 2))
            bh = 22
            bx1, by1, bx2, by2 = cx - bw // 2, cy - bh // 2, cx + bw // 2, cy + bh // 2
        else:
            cx = (x1 + x2) // 2
            cy = (y1 + y2) // 2
            bw = 22
            bh = max(36, min(64, abs(y2 - y1) // 2))
            bx1, by1, bx2, by2 = cx - bw // 2, cy - bh // 2, cx + bw // 2, cy + bh // 2
        cv2.rectangle(img, (bx1, by1), (bx2, by2), (150, 200, 230), cv2.FILLED)
        cv2.rectangle(img, (bx1, by1), (bx2, by2), (60, 90, 120), 2)
    else:
        draw_metallic_leads(img, p1, p2, thickness=2)
        metal_film = rng.random() < 0.42
        body_col = (225, 188, 128) if metal_film else (142, 192, 224)  # Azul película metálica o beige carbón
        border_col = (130, 95, 55) if metal_film else (80, 115, 145)

        cx = (x1 + x2) // 2
        cy = (y1 + y2) // 2
        span = max(abs(x2 - x1), abs(y2 - y1))
        body_len = max(34, min(58, int(span * 0.54)))
        body_thick = rng.randint(15, 21)

        if horiz:
            bx1, by1 = cx - body_len // 2, cy - body_thick // 2
            bx2, by2 = cx + body_len // 2, cy + body_thick // 2
            draw_soft_shadow(img, bx1, by1, bx2, by2, 3, 4, 0.22)
            cv2.rectangle(img, (bx1, by1), (bx2, by2), body_col, cv2.FILLED)
            # Casquillos laterales ligeramente más anchos (forma de hueso/cacahuate)
            cap_w = max(6, body_len // 5)
            cv2.rectangle(img, (bx1, by1 - 1), (bx1 + cap_w, by2 + 1), body_col, cv2.FILLED)
            cv2.rectangle(img, (bx2 - cap_w, by1 - 1), (bx2, by2 + 1), body_col, cv2.FILLED)
            cv2.rectangle(img, (bx1, by1), (bx2, by2), border_col, 1, cv2.LINE_AA)
            # 4 bandas de colores + tolerancia dorada
            bands = [rng.choice(EIA_BAND_COLORS_BGR) for _ in range(3)] + [(45, 175, 215)]
            for bi, bcol in enumerate(bands):
                bx = bx1 + 6 + int(bi * (body_len - 12) / 3.2)
                cv2.line(img, (bx, by1 + 1), (bx, by2 - 1), bcol, 3)
            # Brillo cilíndrico superior
            cv2.line(img, (bx1 + 2, by1 + 3), (bx2 - 2, by1 + 3), (242, 245, 248), 1, cv2.LINE_AA)
        else:
            bx1, by1 = cx - body_thick // 2, cy - body_len // 2
            bx2, by2 = cx + body_thick // 2, cy + body_len // 2
            draw_soft_shadow(img, bx1, by1, bx2, by2, 4, 3, 0.22)
            cv2.rectangle(img, (bx1, by1), (bx2, by2), body_col, cv2.FILLED)
            cv2.rectangle(img, (bx1, by1), (bx2, by2), border_col, 1, cv2.LINE_AA)
            bands = [rng.choice(EIA_BAND_COLORS_BGR) for _ in range(3)] + [(45, 175, 215)]
            for bi, bcol in enumerate(bands):
                by = by1 + 6 + int(bi * (body_len - 12) / 3.2)
                cv2.line(img, (bx1 + 1, by), (bx2 - 1, by), bcol, 3)
            cv2.line(img, (bx1 + 3, by1 + 2), (bx1 + 3, by2 - 2), (242, 245, 248), 1, cv2.LINE_AA)

    min_x = min(x1, x2, bx1) - 2
    max_x = max(x1, x2, bx2) + 2
    min_y = min(y1, y2, by1) - 2
    max_y = max(y1, y2, by2) + 2
    return BoxItem(5, min_x, min_y, max_x, max_y)


def render_diode(img: np.ndarray, p1: Tuple[int, int], p2: Tuple[int, int], rng: random.Random) -> BoxItem:
    """Dibuja un diodo rectificador 1N4007 o señal 1N4148 (clase 1)."""
    x1, y1 = p1
    x2, y2 = p2
    horiz = abs(x2 - x1) >= abs(y2 - y1)
    draw_metallic_leads(img, p1, p2, thickness=2)

    glass_1n4148 = rng.random() < 0.35
    body_col = (55, 120, 225) if glass_1n4148 else (38, 38, 42)
    cathode_col = (20, 20, 25) if glass_1n4148 else (215, 220, 225)

    cx, cy = (x1 + x2) // 2, (y1 + y2) // 2
    span = max(abs(x2 - x1), abs(y2 - y1))
    blen = max(30, min(50, int(span * 0.46)))
    bthk = rng.randint(14, 19)

    if horiz:
        bx1, by1 = cx - blen // 2, cy - bthk // 2
        bx2, by2 = cx + blen // 2, cy + bthk // 2
        draw_soft_shadow(img, bx1, by1, bx2, by2, 3, 4, 0.22)
        cv2.rectangle(img, (bx1, by1), (bx2, by2), body_col, cv2.FILLED)
        if rng.random() < 0.5:
            cv2.rectangle(img, (bx2 - 10, by1), (bx2 - 3, by2), cathode_col, cv2.FILLED)
        else:
            cv2.rectangle(img, (bx1 + 3, by1), (bx1 + 10, by2), cathode_col, cv2.FILLED)
        cv2.line(img, (bx1 + 2, by1 + 3), (bx2 - 2, by1 + 3), (120, 140, 165), 1, cv2.LINE_AA)
    else:
        bx1, by1 = cx - bthk // 2, cy - blen // 2
        bx2, by2 = cx + bthk // 2, cy + blen // 2
        draw_soft_shadow(img, bx1, by1, bx2, by2, 4, 3, 0.22)
        cv2.rectangle(img, (bx1, by1), (bx2, by2), body_col, cv2.FILLED)
        cv2.rectangle(img, (bx1, by2 - 10), (bx2, by2 - 3), cathode_col, cv2.FILLED)

    return BoxItem(1, min(x1, x2, bx1) - 2, min(y1, y2, by1) - 2, max(x1, x2, bx2) + 2, max(y1, y2, by2) + 2)


def render_led(img: np.ndarray, p1: Tuple[int, int], p2: Tuple[int, int], rng: random.Random) -> BoxItem:
    """Dibuja un LED de 3mm/5mm con domo brillante y terminales (clase 4)."""
    draw_metallic_leads(img, p1, p2, thickness=2)
    cx, cy = (p1[0] + p2[0]) // 2, (p1[1] + p2[1]) // 2
    radius = rng.randint(14, 18)

    palette = [
        ((45, 45, 238), (20, 20, 145), (170, 170, 255)),   # Rojo
        ((55, 215, 55), (25, 125, 25), (185, 255, 185)),   # Verde
        ((240, 120, 30), (140, 55, 15), (255, 210, 165)),  # Azul
        ((30, 215, 245), (15, 130, 155), (190, 250, 255)), # Amarillo/Ámbar
    ]
    fill_col, rim_col, spec_col = rng.choice(palette)

    draw_soft_shadow(img, cx - radius, cy - radius, cx + radius, cy + radius, 4, 4, 0.24)
    cv2.circle(img, (cx, cy), radius + 2, rim_col, cv2.FILLED, cv2.LINE_AA)
    cv2.circle(img, (cx, cy), radius, fill_col, cv2.FILLED, cv2.LINE_AA)
    cv2.circle(img, (cx - radius // 3, cy - radius // 3), max(3, radius // 4), spec_col, cv2.FILLED, cv2.LINE_AA)

    min_x = min(p1[0], p2[0], cx - radius - 3) - 1
    max_x = max(p1[0], p2[0], cx + radius + 3) + 1
    min_y = min(p1[1], p2[1], cy - radius - 3) - 1
    max_y = max(p1[1], p2[1], cy + radius + 3) + 1
    return BoxItem(4, min_x, min_y, max_x, max_y)


def render_capacitor(img: np.ndarray, p1: Tuple[int, int], p2: Tuple[int, int], rng: random.Random) -> BoxItem:
    """Dibuja un capacitor cerámico disco o electrolítico radial (clase 0)."""
    draw_metallic_leads(img, p1, p2, thickness=2)
    cx, cy = (p1[0] + p2[0]) // 2, (p1[1] + p2[1]) // 2
    horiz = abs(p2[0] - p1[0]) >= abs(p2[1] - p1[1])

    electrolytic = rng.random() < 0.45
    if electrolytic:
        r = rng.randint(14, 18)
        can_col = rng.choice([(42, 42, 48), (95, 55, 30), (135, 75, 35)])
        draw_soft_shadow(img, cx - r, cy - r, cx + r, cy + r, 4, 5, 0.28)
        cv2.circle(img, (cx, cy), r, can_col, cv2.FILLED, cv2.LINE_AA)
        # Franja negativa gris y tapa de aluminio con ranura en K
        cv2.ellipse(img, (cx, cy), (r, r), 0, -45, 45, (195, 200, 205), cv2.FILLED, cv2.LINE_AA)
        cv2.circle(img, (cx, cy), int(r * 0.68), (192, 198, 204), cv2.FILLED, cv2.LINE_AA)
        cv2.line(img, (cx - 6, cy), (cx + 6, cy), (125, 130, 135), 1, cv2.LINE_AA)
        cv2.line(img, (cx, cy - 6), (cx, cy + 6), (125, 130, 135), 1, cv2.LINE_AA)
        min_x = min(p1[0], p2[0], cx - r - 2)
        max_x = max(p1[0], p2[0], cx + r + 2)
        min_y = min(p1[1], p2[1], cy - r - 2)
        max_y = max(p1[1], p2[1], cy + r + 2)
    else:
        disc_col = rng.choice([(68, 158, 228), (55, 138, 210), (215, 135, 45)])
        rim_col = (40, 88, 145)
        axes = (rng.randint(16, 21), rng.randint(10, 13)) if horiz else (rng.randint(10, 13), rng.randint(16, 21))
        draw_soft_shadow(img, cx - axes[0], cy - axes[1], cx + axes[0], cy + axes[1], 3, 4, 0.22)
        cv2.ellipse(img, (cx, cy), axes, 0, 0, 360, disc_col, cv2.FILLED, cv2.LINE_AA)
        cv2.ellipse(img, (cx, cy), axes, 0, 0, 360, rim_col, 2, cv2.LINE_AA)
        min_x = min(p1[0], p2[0], cx - axes[0] - 2)
        max_x = max(p1[0], p2[0], cx + axes[0] + 2)
        min_y = min(p1[1], p2[1], cy - axes[1] - 2)
        max_y = max(p1[1], p2[1], cy + axes[1] + 2)

    return BoxItem(0, min_x - 1, min_y - 1, max_x + 1, max_y + 1)


def render_ic(img: np.ndarray, col_start_idx: int, num_pins_per_side: int, rng: random.Random) -> BoxItem:
    """Dibuja un Circuito Integrado DIP (8, 14 o 16 pines) cruzando el canal central (clase 2)."""
    col_end_idx = col_start_idx + num_pins_per_side - 1
    x1 = COLS_X[col_start_idx] - 7
    x2 = COLS_X[col_end_idx] + 7
    y1 = 205
    y2 = 295

    draw_soft_shadow(img, x1, y1 + 8, x2, y2 - 6, 4, 5, 0.30)

    # Patillas metálicas superiores (fila E = 210) e inferiores (fila F = 290)
    for c_idx in range(col_start_idx, col_end_idx + 1):
        px = COLS_X[c_idx]
        cv2.rectangle(img, (px - 3, 208), (px + 3, 218), (185, 192, 198), cv2.FILLED)
        cv2.rectangle(img, (px - 3, 282), (px + 3, 292), (185, 192, 198), cv2.FILLED)

    body_dark = rng.randint(34, 52)
    cv2.rectangle(img, (x1, 215), (x2, 285), (body_dark, body_dark, body_dark + 3), cv2.FILLED)
    cv2.rectangle(img, (x1, 215), (x2, 285), (22, 22, 25), 1, cv2.LINE_AA)

    # Muesca semicircular de orientación y punto Pin 1
    cv2.ellipse(img, (x1 + 2, 250), (7, 9), 0, -90, 90, (85, 85, 90), cv2.FILLED, cv2.LINE_AA)
    cv2.circle(img, (x1 + 13, 272), 3, (115, 115, 120), cv2.FILLED, cv2.LINE_AA)

    part_label = rng.choice(["NE555P", "LM358N", "UA741", "74HC00", "LM324"])
    if (x2 - x1) >= 64:
        cv2.putText(
            img,
            part_label,
            (x1 + 11, 254),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.34,
            (145, 148, 152),
            1,
            cv2.LINE_AA,
        )

    return BoxItem(2, x1 - 2, y1, x2 + 2, y2)


def render_jumper(img: np.ndarray, p1: Tuple[int, int], p2: Tuple[int, int], rng: random.Random) -> BoxItem:
    """Dibuja un cable puente aislado horizontal o vertical (clase 3)."""
    wire_colors = [
        (40, 185, 40),    # Verde
        (35, 45, 225),    # Rojo
        (225, 105, 30),   # Azul
        (25, 200, 240),   # Amarillo
        (35, 35, 38),     # Negro
        (25, 125, 245),   # Naranja
        (180, 60, 165),   # Morado
    ]
    wcol = rng.choice(wire_colors)
    thick = rng.choice([5, 6, 7])

    # Sombra proyectada del cable
    cv2.line(img, (p1[0] + 2, p1[1] + 4), (p2[0] + 2, p2[1] + 4), (90, 90, 90), thick, cv2.LINE_AA)

    # Puntas peladas estañadas o conectores DuPont
    cv2.circle(img, p1, 3, (165, 170, 175), cv2.FILLED, cv2.LINE_AA)
    cv2.circle(img, p2, 3, (165, 170, 175), cv2.FILLED, cv2.LINE_AA)

    # Tramo aislado principal + brillo longitudinal
    dx = p2[0] - p1[0]
    dy = p2[1] - p1[1]
    length = max(1.0, math.hypot(dx, dy))
    trim = min(6.0, length * 0.12)
    ux, uy = dx / length, dy / length
    s1 = (int(round(p1[0] + ux * trim)), int(round(p1[1] + uy * trim)))
    s2 = (int(round(p2[0] - ux * trim)), int(round(p2[1] - uy * trim)))

    cv2.line(img, s1, s2, wcol, thick, cv2.LINE_AA)
    hi_col = tuple(min(255, c + 70) for c in wcol)
    cv2.line(img, (s1[0], s1[1] - 1), (s2[0], s2[1] - 1), hi_col, 1, cv2.LINE_AA)

    pad = thick // 2 + 4
    return BoxItem(
        3,
        min(p1[0], p2[0]) - pad,
        min(p1[1], p2[1]) - pad,
        max(p1[0], p2[0]) + pad,
        max(p1[1], p2[1]) + pad,
    )


def apply_photographic_augmentations(
    img: np.ndarray,
    boxes: List[BoxItem],
    rng: random.Random,
) -> Tuple[np.ndarray, List[BoxItem]]:
    """Aplica perspectiva homográfica leve, iluminación no uniforme, ruido y ajuste óptico."""
    h, w = img.shape[:2]
    out_img = img.copy()
    out_boxes = list(boxes)

    # 1. Transformación proyectiva/afín leve (simula cámara real a mano alzada o soporte cenital)
    if rng.random() < 0.72:
        angle = rng.uniform(-4.2, 4.2)
        scale = rng.uniform(0.88, 1.06)
        tx = rng.uniform(-18.0, 18.0)
        ty = rng.uniform(-12.0, 12.0)

        M_aff = cv2.getRotationMatrix2D((w * 0.5, h * 0.5), angle, scale)
        M_aff[0, 2] += tx
        M_aff[1, 2] += ty
        H = np.eye(3, dtype=np.float64)
        H[:2, :] = M_aff
        H[2, 0] = rng.uniform(-0.00008, 0.00008)
        H[2, 1] = rng.uniform(-0.00010, 0.00010)

        border_col = tuple(int(c) for c in img[2, 2])
        out_img = cv2.warpPerspective(
            out_img, H, (w, h), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT, borderValue=border_col
        )

        warped_boxes: List[BoxItem] = []
        for b in out_boxes:
            pts = np.array(
                [[[b.x1, b.y1], [b.x2, b.y1], [b.x2, b.y2], [b.x1, b.y2]]],
                dtype=np.float32,
            )
            tpts = cv2.perspectiveTransform(pts, H)[0]
            nx1 = float(np.clip(np.min(tpts[:, 0]), 0, w - 1))
            ny1 = float(np.clip(np.min(tpts[:, 1]), 0, h - 1))
            nx2 = float(np.clip(np.max(tpts[:, 0]), 0, w - 1))
            ny2 = float(np.clip(np.max(tpts[:, 1]), 0, h - 1))
            if (nx2 - nx1) >= 6.0 and (ny2 - ny1) >= 6.0:
                warped_boxes.append(BoxItem(b.class_id, nx1, ny1, nx2, ny2))
        out_boxes = warped_boxes

    # 2. Iluminación direccional suave / viñeteo de laboratorio
    if rng.random() < 0.80:
        gx = np.linspace(rng.uniform(0.86, 1.05), rng.uniform(0.88, 1.08), w, dtype=np.float32)
        gy = np.linspace(rng.uniform(0.88, 1.06), rng.uniform(0.86, 1.06), h, dtype=np.float32)
        illum = np.outer(gy, gx)[:, :, None]
        out_img = np.clip(out_img.astype(np.float32) * illum, 0, 255).astype(np.uint8)

    # 3. Balance de blancos, contraste y brillo
    if rng.random() < 0.75:
        alpha = rng.uniform(0.90, 1.12)
        beta = rng.uniform(-12.0, 12.0)
        wb = np.array([rng.uniform(0.95, 1.05), 1.0, rng.uniform(0.95, 1.05)], dtype=np.float32)
        out_img = np.clip(out_img.astype(np.float32) * alpha * wb + beta, 0, 255).astype(np.uint8)

    # 4. Ligero desenfoque óptico y ruido de sensor CMOS
    if rng.random() < 0.35:
        out_img = cv2.GaussianBlur(out_img, (3, 3), rng.uniform(0.4, 0.9))

    if rng.random() < 0.65:
        sigma = rng.uniform(1.5, 5.5)
        noise = np.random.default_rng(rng.randint(0, 10_000_000)).normal(0, sigma, out_img.shape)
        out_img = np.clip(out_img.astype(np.float32) + noise, 0, 255).astype(np.uint8)

    return out_img, out_boxes


def generate_random_board_scene(rng: random.Random, allow_empty: bool = True) -> Tuple[np.ndarray, List[BoxItem]]:
    """Genera una escena aleatoria con componentes no solapados y conexiones realistas."""
    demo_mode = rng.random() < 0.18
    board = create_clean_canonical_board() if demo_mode else create_photorealistic_board(rng)
    placed: List[BoxItem] = []

    # ~8% imágenes negativas (protoboard vacía con iluminación/perspectiva) para eliminar falsos positivos
    if allow_empty and rng.random() < 0.08:
        if not demo_mode:
            board, placed = apply_photographic_augmentations(board, placed, rng)
        return board, placed

    # 1. Opcionalmente insertar 1 o 2 ICs DIP sobre el canal central
    num_ics = rng.choices([0, 1, 2], weights=[0.28, 0.52, 0.20])[0]
    for _ in range(num_ics):
        pins_side = rng.choice([4, 4, 7, 8])  # DIP-8, DIP-14, DIP-16
        c0 = rng.randint(2, 34 - pins_side)
        cand_box = BoxItem(2, COLS_X[c0] - 9, 205, COLS_X[c0 + pins_side - 1] + 9, 295)
        if not any(boxes_overlap(cand_box, prev, pad=8) for prev in placed):
            actual = render_ic(board, c0, pins_side, rng)
            placed.append(actual)

    # 2. Insertar entre 4 y 10 componentes pasivos, semiconductores y cables puente
    target_count = rng.randint(4, 10)
    for _ in range(target_count * 5):
        if len(placed) >= target_count + num_ics:
            break

        cls_id = rng.choices([0, 1, 3, 4, 5], weights=[0.20, 0.18, 0.22, 0.18, 0.22])[0]
        vertical = rng.random() < (0.35 if cls_id in (3, 5) else 0.22)

        if not vertical:
            row_list = TOP_ROWS_Y if rng.random() < 0.52 else BOT_ROWS_Y
            ry = rng.choice(row_list)
            if cls_id in (0, 4):
                span_cols = rng.randint(2, 5)
            elif cls_id == 1:
                span_cols = rng.randint(4, 7)
            elif cls_id == 5:
                span_cols = rng.randint(4, 8)
            else:
                span_cols = rng.randint(4, 12)

            c1 = rng.randint(0, 34 - span_cols)
            c2 = c1 + span_cols
            p1, p2 = (COLS_X[c1], ry), (COLS_X[c2], ry)
        else:
            col_x = rng.choice(COLS_X)
            # Conexiones verticales: entre bus y fila, cruzando canal central, o dentro de una mitad
            v_mode = rng.random()
            if v_mode < 0.38 and cls_id == 3:
                # Jumper desde bus de alimentación a pista
                if rng.random() < 0.5:
                    p1 = (col_x, rng.choice([55, 68]))
                    p2 = (col_x, rng.choice(TOP_ROWS_Y[:3]))
                else:
                    p1 = (col_x, rng.choice(BOT_ROWS_Y[2:]))
                    p2 = (col_x, rng.choice([432, 445]))
            elif v_mode < 0.72:
                # Cruzando el canal central (ej. D12 -> G12)
                p1 = (col_x, rng.choice(TOP_ROWS_Y[2:]))
                p2 = (col_x, rng.choice(BOT_ROWS_Y[:3]))
            else:
                row_list = TOP_ROWS_Y if rng.random() < 0.5 else BOT_ROWS_Y
                p1 = (col_x, row_list[0])
                p2 = (col_x, row_list[4])

        est_box = BoxItem(
            cls_id,
            min(p1[0], p2[0]) - 20,
            min(p1[1], p2[1]) - 20,
            max(p1[0], p2[0]) + 20,
            max(p1[1], p2[1]) + 20,
        )
        if any(boxes_overlap(est_box, prev, pad=5) for prev in placed):
            continue

        if cls_id == 0:
            box = render_capacitor(board, p1, p2, rng)
        elif cls_id == 1:
            box = render_diode(board, p1, p2, rng)
        elif cls_id == 3:
            box = render_jumper(board, p1, p2, rng)
        elif cls_id == 4:
            box = render_led(board, p1, p2, rng)
        else:
            box = render_resistor(board, p1, p2, rng, demo_style=demo_mode)

        placed.append(box)

    if not demo_mode:
        board, placed = apply_photographic_augmentations(board, placed, rng)

    return board, placed


def save_yolo_pair(img_path: Path, lbl_path: Path, img: np.ndarray, boxes: List[BoxItem]) -> None:
    h, w = img.shape[:2]
    cv2.imwrite(str(img_path), img)
    lines: List[str] = []
    for b in boxes:
        x1 = max(0.0, min(float(w - 1), b.x1))
        y1 = max(0.0, min(float(h - 1), b.y1))
        x2 = max(x1 + 2.0, min(float(w), b.x2))
        y2 = max(y1 + 2.0, min(float(h), b.y2))
        cx = ((x1 + x2) * 0.5) / w
        cy = ((y1 + y2) * 0.5) / h
        bw = (x2 - x1) / w
        bh = (y2 - y1) / h
        lines.append(f"{b.class_id} {cx:.6f} {cy:.6f} {bw:.6f} {bh:.6f}")
    lbl_path.write_text("\n".join(lines) + ("\n" if lines else ""), encoding="utf-8")


def generate_curated_showcase_samples(valid_img_dir: Path, valid_lbl_dir: Path) -> int:
    """Genera 6 circuitos electrónicos de referencia en valid/ para uso inmediato en la interfaz."""
    rng = random.Random(2026)

    # 1. Driver LED con Capacitor de desacople
    b1 = create_photorealistic_board(random.Random(101))
    boxes1 = [
        render_resistor(b1, (COLS_X[4], TOP_ROWS_Y[2]), (COLS_X[10], TOP_ROWS_Y[2]), rng),
        render_led(b1, (COLS_X[10], TOP_ROWS_Y[4]), (COLS_X[13], TOP_ROWS_Y[4]), rng),
        render_jumper(b1, (COLS_X[13], TOP_ROWS_Y[3]), (COLS_X[21], TOP_ROWS_Y[3]), rng),
        render_capacitor(b1, (COLS_X[21], TOP_ROWS_Y[1]), (COLS_X[24], TOP_ROWS_Y[1]), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_01_driver_led_capacitor.png", valid_lbl_dir / "rf_01_driver_led_capacitor.txt", b1, boxes1)

    # 2. Oscilador Astable NE555
    b2 = create_photorealistic_board(random.Random(102))
    boxes2 = [
        render_ic(b2, 15, 4, rng),  # E16..E19 y F16..F19
        render_resistor(b2, (COLS_X[9], TOP_ROWS_Y[1]), (COLS_X[15], TOP_ROWS_Y[1]), rng),
        render_resistor(b2, (COLS_X[18], BOT_ROWS_Y[2]), (COLS_X[24], BOT_ROWS_Y[2]), rng),
        render_capacitor(b2, (COLS_X[15], TOP_ROWS_Y[2]), (COLS_X[19], TOP_ROWS_Y[2]), rng),
        render_led(b2, (COLS_X[24], BOT_ROWS_Y[3]), (COLS_X[28], BOT_ROWS_Y[3]), rng),
        render_jumper(b2, (COLS_X[18], 55), (COLS_X[18], TOP_ROWS_Y[0]), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_02_oscilador_ic555.png", valid_lbl_dir / "rf_02_oscilador_ic555.txt", b2, boxes2)

    # 3. Etapa Rectificadora con Diodos y Filtro RC
    b3 = create_photorealistic_board(random.Random(103))
    boxes3 = [
        render_diode(b3, (COLS_X[5], TOP_ROWS_Y[1]), (COLS_X[11], TOP_ROWS_Y[1]), rng),
        render_diode(b3, (COLS_X[11], TOP_ROWS_Y[3]), (COLS_X[17], TOP_ROWS_Y[3]), rng),
        render_capacitor(b3, (COLS_X[17], TOP_ROWS_Y[2]), (COLS_X[21], TOP_ROWS_Y[2]), rng),
        render_resistor(b3, (COLS_X[21], TOP_ROWS_Y[4]), (COLS_X[27], TOP_ROWS_Y[4]), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_03_rectificador_diodos_filtro.png", valid_lbl_dir / "rf_03_rectificador_diodos_filtro.txt", b3, boxes3)

    # 4. Divisor de Tensión y Doble Indicador LED
    b4 = create_photorealistic_board(random.Random(104))
    boxes4 = [
        render_jumper(b4, (COLS_X[4], 55), (COLS_X[4], TOP_ROWS_Y[0]), rng),
        render_resistor(b4, (COLS_X[4], TOP_ROWS_Y[2]), (COLS_X[11], TOP_ROWS_Y[2]), rng),
        render_resistor(b4, (COLS_X[11], TOP_ROWS_Y[4]), (COLS_X[11], BOT_ROWS_Y[1]), rng),
        render_led(b4, (COLS_X[11], BOT_ROWS_Y[3]), (COLS_X[15], BOT_ROWS_Y[3]), rng),
        render_jumper(b4, (COLS_X[15], BOT_ROWS_Y[4]), (COLS_X[15], 445), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_04_divisor_tension_leds.png", valid_lbl_dir / "rf_04_divisor_tension_leds.txt", b4, boxes4)

    # 5. Amplificador Operacional LM358 con Realimentación
    b5 = create_photorealistic_board(random.Random(105))
    boxes5 = [
        render_ic(b5, 13, 4, rng),
        render_resistor(b5, (COLS_X[6], TOP_ROWS_Y[2]), (COLS_X[13], TOP_ROWS_Y[2]), rng),
        render_resistor(b5, (COLS_X[14], TOP_ROWS_Y[0]), (COLS_X[21], TOP_ROWS_Y[0]), rng),
        render_capacitor(b5, (COLS_X[16], BOT_ROWS_Y[2]), (COLS_X[20], BOT_ROWS_Y[2]), rng),
        render_diode(b5, (COLS_X[21], TOP_ROWS_Y[3]), (COLS_X[27], TOP_ROWS_Y[3]), rng),
        render_led(b5, (COLS_X[27], TOP_ROWS_Y[4]), (COLS_X[30], TOP_ROWS_Y[4]), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_05_amplificador_lm358.png", valid_lbl_dir / "rf_05_amplificador_lm358.txt", b5, boxes5)

    # 6. Circuito de Prueba con Alerta de Cortocircuito (ambos pines de R_corto en Columna 10)
    b6 = create_photorealistic_board(random.Random(106))
    boxes6 = [
        render_resistor(b6, (COLS_X[9], TOP_ROWS_Y[0]), (COLS_X[9], TOP_ROWS_Y[4]), rng),  # Corto en TOP_COL_10
        render_jumper(b6, (COLS_X[3], TOP_ROWS_Y[2]), (COLS_X[9], TOP_ROWS_Y[2]), rng),
        render_led(b6, (COLS_X[9], TOP_ROWS_Y[3]), (COLS_X[14], TOP_ROWS_Y[3]), rng),
        render_capacitor(b6, (COLS_X[14], TOP_ROWS_Y[1]), (COLS_X[18], TOP_ROWS_Y[1]), rng),
    ]
    save_yolo_pair(valid_img_dir / "rf_06_alerta_cortocircuito.png", valid_lbl_dir / "rf_06_alerta_cortocircuito.txt", b6, boxes6)

    return 6


def main() -> None:
    parser = argparse.ArgumentParser(description="Genera dataset YOLOv8 de componentes en protoboard.")
    parser.add_argument("--train-count", type=int, default=520, help="Imágenes en split train")
    parser.add_argument("--valid-count", type=int, default=90, help="Imágenes aleatorias adicionales en split valid")
    parser.add_argument("--test-count", type=int, default=64, help="Imágenes en split test")
    parser.add_argument("--seed", type=int, default=42, help="Semilla aleatoria reproducible")
    args = parser.parse_args()

    base_dir = Path(__file__).resolve().parent.parent / "dataset" / "roboflow_breadboard"
    for split in ("train", "valid", "test"):
        split_dir = base_dir / split
        if split_dir.exists():
            shutil.rmtree(split_dir)
        (split_dir / "images").mkdir(parents=True, exist_ok=True)
        (split_dir / "labels").mkdir(parents=True, exist_ok=True)

    # Escribir data.yaml compatible con Ultralytics YOLOv8 y ProtoboardAnalyzer::parseDataYaml
    yaml_text = (
        f"path: {base_dir.as_posix()}\n"
        "train: train/images\n"
        "val: valid/images\n"
        "test: test/images\n\n"
        "nc: 6\n"
        "names: ['Capacitor', 'Diode', 'IC', 'Jumper', 'LED', 'Resistor']\n\n"
        "roboflow:\n"
        "  workspace: eesob-breadboard-vision\n"
        "  project: breadboard-components-detection\n"
        "  version: 3\n"
        "  license: CC BY 4.0\n"
    )
    (base_dir / "data.yaml").write_text(yaml_text, encoding="utf-8")

    rng = random.Random(args.seed)
    class_counts = {i: 0 for i in range(len(CLASS_NAMES))}

    # 1. Muestras curadas de validación
    showcase_n = generate_curated_showcase_samples(base_dir / "valid" / "images", base_dir / "valid" / "labels")

    # 2. Splits train, valid y test
    splits_cfg = [
        ("train", args.train_count, True),
        ("valid", args.valid_count, True),
        ("test", args.test_count, False),
    ]

    for split_name, count, allow_empty in splits_cfg:
        img_dir = base_dir / split_name / "images"
        lbl_dir = base_dir / split_name / "labels"
        for i in range(1, count + 1):
            img, boxes = generate_random_board_scene(rng, allow_empty=allow_empty)
            stem = f"{split_name}_board_{i:04d}"
            save_yolo_pair(img_dir / f"{stem}.jpg", lbl_dir / f"{stem}.txt", img, boxes)
            for b in boxes:
                class_counts[b.class_id] += 1

    total_imgs = args.train_count + args.valid_count + showcase_n + args.test_count
    print(f"Dataset generado exitosamente en: {base_dir}")
    print(f"Total imágenes: {total_imgs} (train={args.train_count}, valid={args.valid_count + showcase_n}, test={args.test_count})")
    for cid, cname in enumerate(CLASS_NAMES):
        print(f"  [{cid}] {cname:10s}: {class_counts[cid]} instancias")


if __name__ == "__main__":
    main()
