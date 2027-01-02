#!/usr/bin/env python3
"""Standalone converter from CherryTree SQLite (.ctb) to Simple Text Editor (.db).

Preserves the exact N-ary node hierarchy, sibling order, timestamps, rich-text
formatting, and embedded images. Images are processed through a standalone
equivalent of Simple Text Editor's ImagePipeline (max 960x540 aspect-preserving
downscale, dark-transparent white-background compositing, lossy WebP quality 80
via libwebp, SHA-256 hashing of the encoded WebP BLOB, and optional deduplication).

This script is intentionally decoupled from the CMake/C++ project and uses only
Python standard library modules, Pillow, and libwebp (optional; falls back to
Pillow WebP encoding if libwebp is unavailable). Optionally encrypts the output
database with SQLCipher via the `sqlcipher` CLI when requested.
"""

from __future__ import annotations

import argparse
import ctypes
import ctypes.util
import getpass
import hashlib
import html
import io
import os
import shutil
import sqlite3
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from collections import defaultdict, deque
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Optional

from PIL import Image

# ImagePipeline defaults (mirrored from src/services/ImagePipeline.h/.cpp).
DEFAULT_MAX_WIDTH = 960
DEFAULT_MAX_HEIGHT = 540
DEFAULT_LOSSY_QUALITY = 80
VISIBLE_ALPHA_THRESHOLD = 16
REC709_RED_WEIGHT = 2126
REC709_GREEN_WEIGHT = 7152
REC709_BLUE_WEIGHT = 722
DARK_LUMINANCE_THRESHOLD_SCALED = 100 * 10000

SCHEMA_SQL = """
CREATE TABLE IF NOT EXISTS nodes (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    parent_id   INTEGER NULL REFERENCES nodes(id) ON DELETE CASCADE,
    sort_order  INTEGER NOT NULL DEFAULT 0,
    title       TEXT    NOT NULL,
    is_deleted  INTEGER NOT NULL DEFAULT 0 CHECK (is_deleted IN (0, 1)),
    deleted_at  INTEGER NULL,
    created_at  INTEGER NOT NULL,
    updated_at  INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_nodes_parent_order
    ON nodes(parent_id, sort_order)
    WHERE is_deleted = 0;

CREATE INDEX IF NOT EXISTS idx_nodes_trash
    ON nodes(is_deleted, deleted_at)
    WHERE is_deleted = 1;

CREATE TABLE IF NOT EXISTS node_contents (
    node_id       INTEGER PRIMARY KEY REFERENCES nodes(id) ON DELETE CASCADE,
    content_html  TEXT NOT NULL DEFAULT '',
    content_plain TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS node_images (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    sha256_hash BLOB    NULL,
    webp_blob   BLOB    NOT NULL,
    width       INTEGER NOT NULL CHECK (width > 0),
    height      INTEGER NOT NULL CHECK (height > 0),
    byte_size   INTEGER NOT NULL CHECK (byte_size > 0),
    created_at  INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_node_images_hash
    ON node_images(sha256_hash)
    WHERE sha256_hash IS NOT NULL;

CREATE TABLE IF NOT EXISTS node_image_refs (
    node_id   INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
    image_id  INTEGER NOT NULL REFERENCES node_images(id) ON DELETE CASCADE,
    PRIMARY KEY (node_id, image_id)
);

CREATE INDEX IF NOT EXISTS idx_node_image_refs_image
    ON node_image_refs(image_id);

CREATE VIRTUAL TABLE IF NOT EXISTS nodes_fts USING fts5(
    title,
    content_plain,
    tokenize = 'unicode61 remove_diacritics 2'
);

CREATE TABLE IF NOT EXISTS vault_meta (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
);
"""

MANDATORY_PRAGMAS = (
    "PRAGMA page_size = 4096;",
    "PRAGMA journal_mode = WAL;",
    "PRAGMA synchronous = NORMAL;",
    "PRAGMA foreign_keys = ON;",
    "PRAGMA secure_delete = ON;",
    "PRAGMA busy_timeout = 3000;",
)


@dataclass(frozen=True)
class EncodedImage:
    webp_blob: bytes
    sha256: bytes
    width: int
    height: int


@dataclass
class CherryNode:
    node_id: int
    title: str
    txt: str
    syntax: str
    is_richtxt: bool
    created_at: int
    updated_at: int
    father_id: int
    sequence: int
    master_id: int


@dataclass
class EmbeddedObject:
    raw_offset: int
    kind: str  # "image", "codebox", "grid"
    justification: str
    payload: Any


@dataclass
class ConversionStats:
    nodes_converted: int = 0
    richtext_nodes: int = 0
    plain_nodes: int = 0
    empty_nodes: int = 0
    images_processed: int = 0
    images_stored: int = 0
    images_deduplicated: int = 0
    images_composited_white: int = 0
    images_resized: int = 0
    images_failed: int = 0
    raw_image_bytes: int = 0
    stored_webp_bytes: int = 0
    codeboxes_converted: int = 0
    grids_converted: int = 0
    warnings: list[str] | None = None

    def __post_init__(self) -> None:
        if self.warnings is None:
            self.warnings = []


class LibWebPEncoder:
    """Thin ctypes wrapper around libwebp's ABI-stable high-level encode functions."""

    def __init__(self) -> None:
        self._lib = None
        for candidate in ("libwebp.so.7", "libwebp.so", ctypes.util.find_library("webp")):
            if not candidate:
                continue
            try:
                lib = ctypes.CDLL(candidate)
                lib.WebPEncodeRGB.argtypes = [
                    ctypes.c_char_p,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_float,
                    ctypes.POINTER(ctypes.c_void_p),
                ]
                lib.WebPEncodeRGB.restype = ctypes.c_size_t
                lib.WebPEncodeRGBA.argtypes = [
                    ctypes.c_char_p,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_int,
                    ctypes.c_float,
                    ctypes.POINTER(ctypes.c_void_p),
                ]
                lib.WebPEncodeRGBA.restype = ctypes.c_size_t
                lib.WebPFree.argtypes = [ctypes.c_void_p]
                lib.WebPFree.restype = None
                self._lib = lib
                break
            except OSError:
                continue

    @property
    def backend_name(self) -> str:
        return "libwebp" if self._lib is not None else "Pillow"

    def encode(self, image: Image.Image, quality: int) -> bytes:
        has_alpha = image.mode == "RGBA"
        q = float(max(0, min(100, quality)))
        if self._lib is not None:
            raw = image.tobytes()
            width, height = image.size
            stride = width * (4 if has_alpha else 3)
            out_ptr = ctypes.c_void_p()
            fn = self._lib.WebPEncodeRGBA if has_alpha else self._lib.WebPEncodeRGB
            size = fn(raw, width, height, stride, q, ctypes.byref(out_ptr))
            if size == 0 or not out_ptr.value:
                raise RuntimeError("libwebp WebPEncode returned empty output")
            try:
                return ctypes.string_at(out_ptr, size)
            finally:
                self._lib.WebPFree(out_ptr)

        buf = io.BytesIO()
        image.save(buf, format="WEBP", quality=int(q), method=4)
        return buf.getvalue()


def _has_alpha_channel(image: Image.Image) -> bool:
    if image.mode in ("RGBA", "LA", "PA", "RGBa", "La"):
        return True
    if image.mode == "P" and "transparency" in image.info:
        return True
    return False


def needs_white_background(rgba_image: Image.Image) -> bool:
    """Mirror ImagePipeline::needsWhiteBackground() using Rec.709 alpha-weighted luminance."""
    alpha_band = rgba_image.getchannel("A")
    min_alpha, _ = alpha_band.getextrema()
    if min_alpha == 255:
        return False

    data = rgba_image.tobytes()
    weighted_lum_10k_sum = 0
    alpha_sum = 0

    for i in range(0, len(data), 4):
        a = data[i + 3]
        if a >= VISIBLE_ALPHA_THRESHOLD:
            r = data[i]
            g = data[i + 1]
            b = data[i + 2]
            lum_10k = (REC709_RED_WEIGHT * r) + (REC709_GREEN_WEIGHT * g) + (REC709_BLUE_WEIGHT * b)
            weighted_lum_10k_sum += lum_10k * a
            alpha_sum += a

    return alpha_sum > 0 and weighted_lum_10k_sum < (DARK_LUMINANCE_THRESHOLD_SCALED * alpha_sum)


def _scaled_dimensions(width: int, height: int, max_width: int, max_height: int) -> tuple[int, int]:
    if width <= 0 or height <= 0:
        return width, height
    exceeds_w = max_width > 0 and width > max_width
    exceeds_h = max_height > 0 and height > max_height
    if not exceeds_w and not exceeds_h:
        return width, height
    cap_w = max_width if max_width > 0 else width
    cap_h = max_height if max_height > 0 else height
    scale = min(cap_w / width, cap_h / height)
    new_w = max(1, round(width * scale))
    new_h = max(1, round(height * scale))
    return new_w, new_h


def process_and_encode_image(
    raw_bytes: bytes,
    encoder: LibWebPEncoder,
    max_width: int = DEFAULT_MAX_WIDTH,
    max_height: int = DEFAULT_MAX_HEIGHT,
    quality: int = DEFAULT_LOSSY_QUALITY,
) -> tuple[EncodedImage, bool, bool]:
    """Run the ImagePipeline transformation on raw image bytes.

    Returns (encoded_image, was_resized, was_composited_on_white).
    """
    with Image.open(io.BytesIO(raw_bytes)) as opened:
        opened.load()
        had_alpha = _has_alpha_channel(opened)
        working = opened.convert("RGBA" if had_alpha else "RGB")

    was_resized = False
    new_w, new_h = _scaled_dimensions(working.width, working.height, max_width, max_height)
    if (new_w, new_h) != (working.width, working.height):
        working = working.resize((new_w, new_h), Image.Resampling.LANCZOS)
        was_resized = True

    was_composited = False
    if working.mode == "RGBA":
        min_alpha, _ = working.getchannel("A").getextrema()
        if min_alpha == 255:
            # Drop unused alpha plane so opaque images encode/decode as 24-bit RGB.
            working = working.convert("RGB")
        elif needs_white_background(working):
            white_bg = Image.new("RGBA", working.size, (255, 255, 255, 255))
            working = Image.alpha_composite(white_bg, working).convert("RGB")
            was_composited = True

    webp_blob = encoder.encode(working, quality=quality)
    if not webp_blob:
        raise RuntimeError("Encoded WebP BLOB is empty")

    encoded = EncodedImage(
        webp_blob=webp_blob,
        sha256=hashlib.sha256(webp_blob).digest(),
        width=working.width,
        height=working.height,
    )
    return encoded, was_resized, was_composited


def _normalize_alignment(raw: str) -> Optional[str]:
    val = (raw or "").strip().lower()
    if val in ("center", "right", "justify"):
        return val
    if val == "fill":
        return "justify"
    return None


def _safe_link_url(raw_link: str) -> Optional[str]:
    if not raw_link:
        return None
    if raw_link.startswith("webs "):
        url = raw_link[5:].strip()
        if url.startswith(("http://", "https://", "mailto:")):
            return url
    return None


def _wrap_inline_html(text: str, attrib: dict[str, str]) -> str:
    escaped = html.escape(text, quote=False).replace("\xa0", "&nbsp;")

    styles: list[str] = []
    fg = attrib.get("foreground", "").strip()
    if fg:
        styles.append(f"color:{html.escape(fg, quote=True)};")
    bg = attrib.get("background", "").strip()
    if bg:
        styles.append(f"background-color:{html.escape(bg, quote=True)};")
    if attrib.get("family", "").strip().lower() == "monospace":
        styles.append("font-family:monospace;")

    out = escaped
    if styles:
        out = f'<span style="{"".join(styles)}">{out}</span>'

    scale = attrib.get("scale", "").strip().lower()
    if scale == "sup":
        out = f"<sup>{out}</sup>"
    elif scale == "sub":
        out = f"<sub>{out}</sub>"

    if attrib.get("strikethrough", "").strip().lower() in ("true", "1"):
        out = f"<s>{out}</s>"
    if attrib.get("underline", "").strip().lower() in ("single", "double", "low", "error", "true"):
        out = f"<u>{out}</u>"
    if attrib.get("style", "").strip().lower() == "italic":
        out = f"<i>{out}</i>"
    if attrib.get("weight", "").strip().lower() in ("heavy", "bold"):
        out = f"<b>{out}</b>"

    link_url = _safe_link_url(attrib.get("link", ""))
    if link_url:
        out = f'<a href="{html.escape(link_url, quote=True)}">{out}</a>'

    return out


def _render_block_tag(scale_tag: Optional[str], alignment: Optional[str], inner_html: str) -> str:
    tag = scale_tag if scale_tag in ("h1", "h2", "h3", "h4", "h5", "h6") else "p"
    align_attr = f' align="{alignment}"' if alignment else ""
    if not inner_html:
        return f"<{tag}{align_attr}><br></{tag}>"
    return f"<{tag}{align_attr}>{inner_html}</{tag}>"


def _render_codebox_html(text: str, syntax: str) -> str:
    escaped = html.escape(text or "", quote=False)
    if syntax and syntax != "plain-text":
        return f"<pre><code>{escaped}</code></pre>"
    return f"<pre>{escaped}</pre>"


def _render_grid_html(xml_text: str) -> str:
    try:
        root = ET.fromstring(xml_text)
    except ET.ParseError:
        return f"<pre>{html.escape(xml_text or '', quote=False)}</pre>"
    rows: list[str] = []
    for row in root.findall("row"):
        cells = [
            f"<td>{html.escape(cell.text or '', quote=False)}</td>" for cell in row.findall("cell")
        ]
        rows.append(f"<tr>{''.join(cells)}</tr>")
    return f"<table>{''.join(rows)}</table>"


def _build_richtext_html_and_plain(
    xml_text: str,
    embedded_objects: list[EmbeddedObject],
    store_image_cb,
) -> tuple[str, str, list[int]]:
    """Convert CherryTree <node> XML + ordered embedded objects into STE HTML & plain text."""
    root = ET.fromstring(xml_text)
    rich_spans = root.findall("rich_text")
    if not rich_spans and not embedded_objects:
        return "", "", []

    # Build character-indexed list of (text_piece, attrib) segments.
    pieces: list[tuple[int, int, dict[str, str], str]] = []
    full_chars: list[str] = []
    cursor = 0
    for elem in rich_spans:
        seg = elem.text or ""
        if seg:
            end = cursor + len(seg)
            pieces.append((cursor, end, dict(elem.attrib), seg))
            full_chars.append(seg)
            cursor = end
    full_text = "".join(full_chars)
    total_len = len(full_text)

    # Convert CherryTree buffer offsets (each prior embedded object adds +1) to text offsets.
    objects_by_pos: dict[int, list[EmbeddedObject]] = defaultdict(list)
    ordered_objs = sorted(embedded_objects, key=lambda o: o.raw_offset)
    for idx, obj in enumerate(ordered_objs):
        adj = max(0, min(total_len, obj.raw_offset - idx))
        objects_by_pos[adj].append(obj)

    referenced_image_ids: list[int] = []
    html_blocks: list[str] = []
    current_runs: list[str] = []
    current_align: Optional[str] = None
    current_heading: Optional[str] = None
    just_emitted_block_obj = False

    def flush_line() -> None:
        nonlocal current_runs, current_align, current_heading, just_emitted_block_obj
        inner = "".join(current_runs)
        html_blocks.append(_render_block_tag(current_heading, current_align, inner))
        current_runs = []
        current_align = None
        current_heading = None
        just_emitted_block_obj = False

    def emit_embedded(obj: EmbeddedObject) -> None:
        nonlocal current_runs, current_align, current_heading, just_emitted_block_obj
        if obj.kind == "image":
            img_info = store_image_cb(obj.payload)
            if img_info is None:
                return
            img_id, width, height = img_info
            referenced_image_ids.append(img_id)
            align = _normalize_alignment(obj.justification)
            img_tag = f'<img src="db://img/{img_id}" width="{width}" height="{height}">'
            if current_runs:
                # Mid-line image: emit inline.
                current_runs.append(img_tag)
                just_emitted_block_obj = False
            else:
                html_blocks.append(_render_block_tag(None, align, img_tag))
                just_emitted_block_obj = True
        elif obj.kind == "codebox":
            if current_runs:
                flush_line()
            code_txt, code_syntax = obj.payload
            html_blocks.append(_render_codebox_html(code_txt, code_syntax))
            just_emitted_block_obj = True
        elif obj.kind == "grid":
            if current_runs:
                flush_line()
            html_blocks.append(_render_grid_html(obj.payload))
            just_emitted_block_obj = True

    def emit_text_slice(start: int, end: int, attrib: dict[str, str]) -> None:
        nonlocal current_align, current_heading, just_emitted_block_obj
        if start >= end:
            return
        slice_align = _normalize_alignment(attrib.get("justification", ""))
        raw_scale = attrib.get("scale", "").strip().lower()
        slice_heading = raw_scale if raw_scale in ("h1", "h2", "h3", "h4", "h5", "h6") else None

        pos = start
        while pos < end:
            if pos in objects_by_pos:
                for obj in objects_by_pos[pos]:
                    emit_embedded(obj)

            ch = full_text[pos]
            if ch == "\n":
                if just_emitted_block_obj and not current_runs:
                    # Consume the single line break that terminates a standalone block object.
                    just_emitted_block_obj = False
                else:
                    flush_line()
                pos += 1
                continue

            just_emitted_block_obj = False
            next_pos = pos + 1
            while next_pos < end and full_text[next_pos] != "\n" and next_pos not in objects_by_pos:
                next_pos += 1

            chunk = full_text[pos:next_pos]
            if chunk.strip():
                if slice_align is not None and current_align is None:
                    current_align = slice_align
                if slice_heading is not None and current_heading is None:
                    current_heading = slice_heading
            elif current_align is None and slice_align is not None and not current_runs:
                current_align = slice_align

            current_runs.append(_wrap_inline_html(chunk, attrib))
            pos = next_pos

    for start, end, attrib, _ in pieces:
        emit_text_slice(start, end, attrib)

    # Flush any embedded objects positioned exactly at end-of-text.
    if total_len in objects_by_pos:
        for obj in objects_by_pos[total_len]:
            emit_embedded(obj)

    if current_runs or (not html_blocks and total_len > 0):
        flush_line()

    return "\n".join(html_blocks), full_text, referenced_image_ids


def _build_plain_html(text: str, syntax: str) -> tuple[str, str]:
    if not text:
        return "", ""
    escaped = html.escape(text, quote=False)
    if syntax and syntax != "plain-text":
        return f"<pre>{escaped}</pre>", text
    blocks = []
    for line in text.split("\n"):
        if line:
            blocks.append(f"<p>{html.escape(line, quote=False)}</p>")
        else:
            blocks.append("<p><br></p>")
    return "\n".join(blocks), text


def _table_exists(conn: sqlite3.Connection, table_name: str) -> bool:
    row = conn.execute(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name=? LIMIT 1;",
        (table_name,),
    ).fetchone()
    return row is not None


def _load_cherrytree_data(
    ctb_conn: sqlite3.Connection,
    stats: ConversionStats,
) -> tuple[list[tuple[CherryNode, int]], dict[int, list[EmbeddedObject]]]:
    """Load CherryTree nodes in BFS topological order with normalized sibling sort_order."""
    nodes_by_id: dict[int, CherryNode] = {}
    children_rows: dict[int, tuple[int, int, int]] = {}

    for row in ctb_conn.execute(
        "SELECT node_id, father_id, sequence, master_id FROM children;"
    ):
        children_rows[int(row[0])] = (int(row[1]), int(row[2]), int(row[3]))

    now_utc = int(time.time())
    for row in ctb_conn.execute(
        "SELECT node_id, name, txt, syntax, is_richtxt, ts_creation, ts_lastsave FROM node;"
    ):
        nid = int(row[0])
        father_id, sequence, master_id = children_rows.get(nid, (0, 0, 0))
        if nid not in children_rows:
            stats.warnings.append(f"Node {nid} missing from children table; attaching to root.")
        if master_id != 0:
            stats.warnings.append(
                f"Node {nid} is a shared node (master_id={master_id}); importing standalone copy."
            )
        ts_create = int(row[5]) if row[5] and int(row[5]) > 0 else now_utc
        ts_save = int(row[6]) if row[6] and int(row[6]) > 0 else ts_create
        nodes_by_id[nid] = CherryNode(
            node_id=nid,
            title=str(row[1] or ""),
            txt=str(row[2] or ""),
            syntax=str(row[3] or ""),
            is_richtxt=bool(row[4]),
            created_at=ts_create,
            updated_at=ts_save,
            father_id=father_id,
            sequence=sequence,
            master_id=master_id,
        )

    # Group children by valid parent id (0 or invalid parent -> root 0).
    children_by_parent: dict[int, list[CherryNode]] = defaultdict(list)
    for node in nodes_by_id.values():
        parent_key = node.father_id
        if parent_key != 0 and parent_key not in nodes_by_id:
            stats.warnings.append(
                f"Node {node.node_id} references missing father_id={parent_key}; attaching to root."
            )
            parent_key = 0
        children_by_parent[parent_key].append(node)

    for siblings in children_by_parent.values():
        siblings.sort(key=lambda n: (n.sequence, n.node_id))

    ordered_nodes: list[tuple[CherryNode, int]] = []
    visited: set[int] = set()
    queue: deque[int] = deque([0])
    while queue:
        parent_key = queue.popleft()
        for sort_order, child in enumerate(children_by_parent.get(parent_key, ())):
            if child.node_id in visited:
                continue
            visited.add(child.node_id)
            ordered_nodes.append((child, sort_order))
            queue.append(child.node_id)

    # Guard against cycles in malformed .ctb files.
    if len(ordered_nodes) != len(nodes_by_id):
        remaining = sorted(
            (n for nid, n in nodes_by_id.items() if nid not in visited),
            key=lambda n: (n.sequence, n.node_id),
        )
        for idx, node in enumerate(remaining):
            stats.warnings.append(
                f"Node {node.node_id} unreachable from root (possible cycle); attaching to root."
            )
            ordered_nodes.append((node, len(children_by_parent[0]) + idx))

    embedded_by_node: dict[int, list[EmbeddedObject]] = defaultdict(list)

    if _table_exists(ctb_conn, "image"):
        for row in ctb_conn.execute(
            "SELECT node_id, offset, justification, png FROM image ORDER BY node_id, offset;"
        ):
            blob = row[3]
            if not blob:
                continue
            embedded_by_node[int(row[0])].append(
                EmbeddedObject(
                    raw_offset=int(row[1]),
                    kind="image",
                    justification=str(row[2] or "left"),
                    payload=bytes(blob),
                )
            )

    if _table_exists(ctb_conn, "codebox"):
        for row in ctb_conn.execute(
            "SELECT node_id, offset, justification, txt, syntax FROM codebox "
            "ORDER BY node_id, offset;"
        ):
            embedded_by_node[int(row[0])].append(
                EmbeddedObject(
                    raw_offset=int(row[1]),
                    kind="codebox",
                    justification=str(row[2] or "left"),
                    payload=(str(row[3] or ""), str(row[4] or "")),
                )
            )
            stats.codeboxes_converted += 1

    if _table_exists(ctb_conn, "grid"):
        for row in ctb_conn.execute(
            "SELECT node_id, offset, justification, txt FROM grid ORDER BY node_id, offset;"
        ):
            embedded_by_node[int(row[0])].append(
                EmbeddedObject(
                    raw_offset=int(row[1]),
                    kind="grid",
                    justification=str(row[2] or "left"),
                    payload=str(row[3] or ""),
                )
            )
            stats.grids_converted += 1

    return ordered_nodes, embedded_by_node


def _encrypt_with_sqlcipher(plain_db: Path, encrypted_db: Path, passphrase: str) -> None:
    sqlcipher_bin = shutil.which("sqlcipher")
    if not sqlcipher_bin:
        raise RuntimeError("sqlcipher CLI not found on PATH; cannot encrypt output database.")

    def sql_quote(value: str) -> str:
        return "'" + value.replace("'", "''") + "'"

    # Pass key via sqlcipher stdin so it does not appear in process argv.
    script = (
        f"ATTACH DATABASE {sql_quote(str(encrypted_db))} AS encrypted "
        f"KEY {sql_quote(passphrase)};\n"
        "SELECT sqlcipher_export('encrypted');\n"
        "DETACH DATABASE encrypted;\n"
    )
    proc = subprocess.run(
        [sqlcipher_bin, str(plain_db)],
        input=script.encode("utf-8"),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"sqlcipher encryption failed: {err}")


def convert_ctb_to_ste_db(
    input_path: Path,
    output_path: Path,
    *,
    overwrite: bool = False,
    enable_dedup: bool = True,
    max_width: int = DEFAULT_MAX_WIDTH,
    max_height: int = DEFAULT_MAX_HEIGHT,
    quality: int = DEFAULT_LOSSY_QUALITY,
    passphrase: Optional[str] = None,
    verbose: bool = False,
) -> ConversionStats:
    if not input_path.is_file():
        raise FileNotFoundError(f"Input CherryTree database not found: {input_path}")
    if output_path.exists() and not overwrite:
        raise FileExistsError(
            f"Output file already exists: {output_path} (use --overwrite to replace it)"
        )

    output_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_db = output_path.with_name(output_path.name + ".tmp")
    if tmp_db.exists():
        tmp_db.unlink()
    enc_tmp = output_path.with_name(output_path.name + ".enc.tmp")
    if enc_tmp.exists():
        enc_tmp.unlink()

    encoder = LibWebPEncoder()
    stats = ConversionStats()

    if verbose:
        print(f"Input:         {input_path}")
        print(f"Output:        {output_path}")
        print(f"WebP backend:  {encoder.backend_name} (quality={quality}, max={max_width}x{max_height})")
        print(f"Deduplication: {'enabled' if enable_dedup else 'disabled'}")

    ctb_uri = f"file:{input_path.resolve()}?mode=ro"
    ctb_conn = sqlite3.connect(ctb_uri, uri=True)
    ste_conn = sqlite3.connect(str(tmp_db))

    try:
        for pragma in MANDATORY_PRAGMAS:
            ste_conn.execute(pragma)
        ste_conn.executescript(SCHEMA_SQL)
        ste_conn.execute("PRAGMA user_version = 1;")

        ordered_nodes, embedded_by_node = _load_cherrytree_data(ctb_conn, stats)
        id_map: dict[int, int] = {}
        hash_to_image_id: dict[bytes, tuple[int, int, int]] = {}
        now_utc = int(time.time())

        ste_conn.execute("BEGIN;")
        for idx, (cnode, sort_order) in enumerate(ordered_nodes, start=1):
            new_parent_id: Optional[int] = None
            if cnode.father_id != 0 and cnode.father_id in id_map:
                new_parent_id = id_map[cnode.father_id]

            cur = ste_conn.execute(
                "INSERT INTO nodes (parent_id, sort_order, title, is_deleted, deleted_at, "
                "created_at, updated_at) VALUES (?, ?, ?, 0, NULL, ?, ?);",
                (new_parent_id, sort_order, cnode.title, cnode.created_at, cnode.updated_at),
            )
            new_node_id = int(cur.lastrowid)
            id_map[cnode.node_id] = new_node_id

            def store_image(raw_png: bytes) -> Optional[tuple[int, int, int]]:
                stats.images_processed += 1
                stats.raw_image_bytes += len(raw_png)
                try:
                    encoded, was_resized, was_composited = process_and_encode_image(
                        raw_png,
                        encoder=encoder,
                        max_width=max_width,
                        max_height=max_height,
                        quality=quality,
                    )
                except Exception as exc:
                    stats.images_failed += 1
                    stats.warnings.append(
                        f"Node {cnode.node_id} ('{cnode.title}'): failed to encode image: {exc}"
                    )
                    return None

                if was_resized:
                    stats.images_resized += 1
                if was_composited:
                    stats.images_composited_white += 1

                if enable_dedup and encoded.sha256 in hash_to_image_id:
                    stats.images_deduplicated += 1
                    return hash_to_image_id[encoded.sha256]

                img_cur = ste_conn.execute(
                    "INSERT INTO node_images (sha256_hash, webp_blob, width, height, byte_size, "
                    "created_at) VALUES (?, ?, ?, ?, ?, ?);",
                    (
                        encoded.sha256,
                        encoded.webp_blob,
                        encoded.width,
                        encoded.height,
                        len(encoded.webp_blob),
                        now_utc,
                    ),
                )
                image_id = int(img_cur.lastrowid)
                stats.images_stored += 1
                stats.stored_webp_bytes += len(encoded.webp_blob)
                result = (image_id, encoded.width, encoded.height)
                if enable_dedup:
                    hash_to_image_id[encoded.sha256] = result
                return result

            referenced_img_ids: list[int] = []
            if cnode.is_richtxt:
                try:
                    content_html, content_plain, referenced_img_ids = (
                        _build_richtext_html_and_plain(
                            cnode.txt,
                            embedded_by_node.get(cnode.node_id, []),
                            store_image,
                        )
                    )
                    stats.richtext_nodes += 1
                except ET.ParseError as exc:
                    stats.warnings.append(
                        f"Node {cnode.node_id} ('{cnode.title}'): XML parse error ({exc}); "
                        "falling back to plain text."
                    )
                    content_html, content_plain = _build_plain_html(cnode.txt, "plain-text")
                    stats.plain_nodes += 1
            else:
                content_html, content_plain = _build_plain_html(cnode.txt, cnode.syntax)
                stats.plain_nodes += 1

            if not content_html and not content_plain:
                stats.empty_nodes += 1

            ste_conn.execute(
                "INSERT INTO node_contents (node_id, content_html, content_plain) "
                "VALUES (?, ?, ?);",
                (new_node_id, content_html, content_plain),
            )

            for image_id in dict.fromkeys(referenced_img_ids):
                ste_conn.execute(
                    "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) VALUES (?, ?);",
                    (new_node_id, image_id),
                )

            ste_conn.execute(
                "INSERT INTO nodes_fts (rowid, title, content_plain) VALUES (?, ?, ?);",
                (new_node_id, cnode.title, content_plain),
            )

            stats.nodes_converted += 1
            if verbose and (idx % 100 == 0 or idx == len(ordered_nodes)):
                print(
                    f"  Progress: {idx}/{len(ordered_nodes)} nodes, "
                    f"{stats.images_processed} images processed..."
                )

        ste_conn.commit()

        check_row = ste_conn.execute("PRAGMA integrity_check;").fetchall()
        if check_row != [("ok",)]:
            raise RuntimeError(f"Output database integrity_check failed: {check_row}")

        # Flush WAL into main file and switch back to DELETE so no sidecar -wal/-shm files remain.
        ste_conn.execute("PRAGMA wal_checkpoint(TRUNCATE);")
        ste_conn.execute("PRAGMA journal_mode = DELETE;")
    finally:
        ctb_conn.close()
        ste_conn.close()

    # Remove any leftover WAL/SHM files created during write.
    for suffix in ("-wal", "-shm"):
        sidecar = Path(str(tmp_db) + suffix)
        if sidecar.exists():
            sidecar.unlink()

    try:
        if passphrase:
            _encrypt_with_sqlcipher(tmp_db, enc_tmp, passphrase)
            tmp_db.unlink()
            os.replace(enc_tmp, output_path)
        else:
            os.replace(tmp_db, output_path)
    finally:
        if tmp_db.exists():
            tmp_db.unlink()
        if enc_tmp.exists():
            enc_tmp.unlink()

    return stats


def _parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Convert a CherryTree SQLite database (.ctb) to a Simple Text Editor "
            "database (.db), preserving node hierarchy, rich text, and optimizing "
            "embedded images through the standard WebP pipeline."
        )
    )
    parser.add_argument(
        "input",
        nargs="?",
        default="nodes.ctb",
        help="Path to the source CherryTree .ctb file (default: nodes.ctb)",
    )
    parser.add_argument(
        "output",
        nargs="?",
        default=None,
        help="Path to the destination Simple Text Editor .db file (default: <input>.db)",
    )
    parser.add_argument(
        "--overwrite",
        action="store_true",
        help="Overwrite output .db file if it already exists.",
    )
    parser.add_argument(
        "--no-dedup",
        action="store_true",
        help="Disable SHA-256 image deduplication.",
    )
    parser.add_argument(
        "--max-width",
        type=int,
        default=DEFAULT_MAX_WIDTH,
        help=f"Maximum image width in pixels (default: {DEFAULT_MAX_WIDTH}).",
    )
    parser.add_argument(
        "--max-height",
        type=int,
        default=DEFAULT_MAX_HEIGHT,
        help=f"Maximum image height in pixels (default: {DEFAULT_MAX_HEIGHT}).",
    )
    parser.add_argument(
        "--quality",
        type=int,
        default=DEFAULT_LOSSY_QUALITY,
        help=f"Lossy WebP quality 0-100 (default: {DEFAULT_LOSSY_QUALITY}).",
    )
    encrypt_group = parser.add_mutually_exclusive_group()
    encrypt_group.add_argument(
        "--encrypt",
        action="store_true",
        help="Prompt for a passphrase and encrypt the output .db via sqlcipher CLI.",
    )
    encrypt_group.add_argument(
        "--passphrase-env",
        default=None,
        help="Read SQLCipher passphrase from the named environment variable.",
    )
    encrypt_group.add_argument(
        "--passphrase-stdin",
        action="store_true",
        help="Read SQLCipher passphrase from stdin (first line).",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Print progress messages during conversion.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = _parse_args(sys.argv[1:] if argv is None else argv)
    input_path = Path(args.input)
    output_path = Path(args.output) if args.output else input_path.with_suffix(".db")

    passphrase: Optional[str] = None
    if args.encrypt:
        p1 = getpass.getpass("Enter passphrase for encrypted vault: ")
        p2 = getpass.getpass("Confirm passphrase: ")
        if not p1:
            print("Error: passphrase must not be empty.", file=sys.stderr)
            return 2
        if p1 != p2:
            print("Error: passphrases do not match.", file=sys.stderr)
            return 2
        passphrase = p1
    elif args.passphrase_env:
        passphrase = os.environ.get(args.passphrase_env)
        if not passphrase:
            print(
                f"Error: environment variable '{args.passphrase_env}' is empty or unset.",
                file=sys.stderr,
            )
            return 2
    elif args.passphrase_stdin:
        passphrase = sys.stdin.readline().rstrip("\r\n")
        if not passphrase:
            print("Error: empty passphrase read from stdin.", file=sys.stderr)
            return 2

    t0 = time.monotonic()
    try:
        stats = convert_ctb_to_ste_db(
            input_path=input_path,
            output_path=output_path,
            overwrite=args.overwrite,
            enable_dedup=not args.no_dedup,
            max_width=args.max_width,
            max_height=args.max_height,
            quality=args.quality,
            passphrase=passphrase,
            verbose=args.verbose,
        )
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    elapsed = time.monotonic() - t0
    input_mb = input_path.stat().st_size / (1024 * 1024)
    output_mb = output_path.stat().st_size / (1024 * 1024)
    raw_img_mb = stats.raw_image_bytes / (1024 * 1024)
    webp_mb = stats.stored_webp_bytes / (1024 * 1024)
    savings = (
        (1.0 - stats.stored_webp_bytes / stats.raw_image_bytes) * 100.0
        if stats.raw_image_bytes > 0
        else 0.0
    )

    print(f"Done in {elapsed:.2f}s")
    print(f"  Input DB:          {input_path} ({input_mb:.2f} MiB)")
    print(f"  Output DB:         {output_path} ({output_mb:.2f} MiB)")
    print(
        f"  Nodes:             {stats.nodes_converted} "
        f"(rich={stats.richtext_nodes}, plain={stats.plain_nodes}, empty={stats.empty_nodes})"
    )
    print(
        f"  Images:            {stats.images_processed} processed, "
        f"{stats.images_stored} stored, {stats.images_deduplicated} deduplicated, "
        f"{stats.images_failed} failed"
    )
    print(
        f"  Image pipeline:    {stats.images_resized} resized, "
        f"{stats.images_composited_white} composited on white"
    )
    print(
        f"  Image size:        {raw_img_mb:.2f} MiB raw -> {webp_mb:.2f} MiB stored WebP "
        f"({savings:.1f}% saved)"
    )
    if stats.codeboxes_converted or stats.grids_converted:
        print(
            f"  Extra objects:     {stats.codeboxes_converted} codeboxes, "
            f"{stats.grids_converted} grids"
        )
    if stats.warnings:
        print(f"  Warnings ({len(stats.warnings)}):")
        for w in stats.warnings[:20]:
            print(f"    - {w}")
        if len(stats.warnings) > 20:
            print(f"    ... and {len(stats.warnings) - 20} more")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
