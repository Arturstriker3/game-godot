# -*- coding: utf-8 -*-
"""Portos reais do dia 0 (ESCALA leva B, B1 - §17.13).

Fontes (todas citadas e pinadas por SHA-256 no cabecalho do JSON):

  * IMF PortWatch -- ``Daily_Ports_Data`` (AIS do UN Global Platform): soma
    anual de importacao + exportacao por porto, em toneladas metricas. E' a
    fonte primaria de ``throughput_t_year`` (``R_p``). Termos IMF reservam
    direitos: o jogo recebe apenas o valor derivado por porto e a atribuicao
    "Sources: UN Global Platform; IMF PortWatch (portwatch.imf.org)".
  * IMF PortWatch -- ``PortWatch_ports_database``: identidade, coordenadas,
    ISO3, UN/LOCODE e contagem de navios. A NGA World Port Index (Pub 150,
    dominio publico) seria a fonte de identidade canonica, mas o servico da NGA
    respondeu HTTP 503 durante a coleta; a troca esta declarada em
    ``meta.source_swap`` (mesmo protocolo do BACI).
  * UNCTAD -- Review of Maritime Transport 2025: total mundial de comercio
    maritimo em 2024 (12.720 milhoes de toneladas). Usado SO' como conferencia
    de sanidade do total do PortWatch; nao entra no seed. Os termos do PDF
    pedem autorizacao para reproducao; o arquivo nao e' redistribuido.

Regras de dado (nada inventado):

  * ``R_p`` = import + export do ano de referencia (2025, ultimo ano completo).
    Porto sem tonelagem em 2025 e com tonelagem em 2024 fica ``stale`` e usa o
    dado de 2024; porto sem tonelagem nos dois anos fica ``no_data`` e tem
    capacidade 0 DECLARADA (nao e' chutada).
  * ``a_n`` = soma de ``sim_population`` / soma de ``population`` das cidades
    da nacao no ``cities.json`` (mesmo fator de agregacao medido do mundo).
  * ``K_p(0) = a_n * R_p / 365`` (t/dia), gravado no arquivo. O runtime nao
    recalcula o fator.
  * Mapeamento para as 849 cidades: cidade da mesma nacao do jogo (com aliases
    ISO3 -> tag do jogo) mais proxima. Ate 150 km vira ``port_of``; entre 150
    e 800 km o porto e' semeado sem sede e herda a massa da cidade mais
    proxima (fallback declarado do §17.13.4); acima disso, ou quando a nacao
    nao existe no jogo, o porto fica fora do seed e vai para ``coverage.unmapped``.
  * Nacao sem porto no PortWatch vai para ``coverage.no_data`` com o motivo;
    o relatorio nao afirma "interior" sem uma fonte de litoral.

Uso:

    python tools/data_pipeline/build_ports.py
    python tools/data_pipeline/build_ports.py --check
    python tools/data_pipeline/build_ports.py --cache G:/opengs_tmp/r6/ports
    python tools/data_pipeline/build_ports.py --refresh
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import sys
import time
import unicodedata
import urllib.parse
import urllib.request
from datetime import datetime, timezone
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
CITIES_PATH = os.path.join(ROOT, "data", "definitions", "scenario", "cities.json")
NATIONS_PATH = os.path.join(ROOT, "data", "definitions", "scenario", "nations.json")
LABOR_PATH = os.path.join(ROOT, "data", "definitions", "economy", "labor_market_2026.json")
OUT_DIR = os.path.join(ROOT, "data", "definitions", "economy")
OUT_PATH = os.path.join(OUT_DIR, "ports_2026.json")
SOURCES_PATH = os.path.join(OUT_DIR, "_sources.json")

ARCGIS = ("https://services9.arcgis.com/weJ1QsnbMYJlCHdG/arcgis/rest/services")
IDENTITY_SERVICE = "PortWatch_ports_database"
DAILY_SERVICE = "Daily_Ports_Data"
USER_AGENT = "OpenGS-Game-data-pipeline/1.0 (+https://github.com/opengs)"

REFERENCE_YEAR = 2025
STALE_YEAR = 2024
HOST_TOLERANCE_KM = 150.0
NO_HOST_MAX_KM = 800.0
MAP_WIDTH = 5000.0
MAP_HEIGHT = 2500.0
EARTH_RADIUS_KM = 6371.0

# ISO3 da fonte -> tag(s) de nacao do jogo. A maioria e' direta; os aliases
# seguem `nation_codes.py` (NED=Netherlands) e os territorios sem nacao
# propria no nations.json entram na nacao-mae que tem cidade na mesma massa
# (Aruba/Curacao -> NED; Guam/Puerto Rico/Virgens -> USA; Hong Kong/Macau ->
# CHN). Comoros, Cabo Verde, Maldivas, Mauricio, Sao Tome, Seychelles etc. nao
# existem no jogo: ficam fora do seed e sao declarados.
ISO3_ALIASES: Dict[str, List[str]] = {
    "NLD": ["NED"],
    "PSE": ["PSX"],
    "ESH": ["SAH"],
    "ABW": ["NED"],
    "CUW": ["NED"],
    "BES": ["NED"],
    "GUM": ["USA"],
    "PRI": ["USA"],
    "VIR": ["USA"],
    "ASM": ["USA"],
    "MNP": ["USA"],
    "HKG": ["CHN"],
    "MAC": ["CHN"],
    "SOM": ["SOM", "SOL"],  # Somalilandia e' proxy do jogo para a Somalia
}

# Fonte de conferencia (nao entra no seed).
UNCTAD_URL = "https://unctad.org/system/files/official-document/rmt2025_en.pdf"
UNCTAD_LANDING = "https://unctad.org/publication/review-maritime-transport-2025"
UNCTAD_WORLD_T_2024 = 12_720_000_000  # 12.720 milhoes de t (RMT 2025, 2024)
UNCTAD_CITATION = ("UNCTAD (2025), Review of Maritime Transport 2025, "
                   "United Nations, Geneva.")
PORTWATCH_ATTRIBUTION = ("Sources: UN Global Platform; IMF PortWatch "
                         "(portwatch.imf.org)")

LICENSE_PORTWATCH = {
    "name": "IMF Terms of Use - copyright; citacao obrigatoria, sem "
            "redistribuicao dos arquivos brutos",
    "url": "https://www.imf.org/external/terms.htm",
    "commercial_ok": False,
    "verified_on": "2026-12-06",
    "quote": ("The IMF owns or licenses all intellectual property rights in "
              "the material on the Sites... All such rights are reserved."),
    "attribution_required": PORTWATCH_ATTRIBUTION,
    "evidence": ("Termos do IMF (imf.org/external/terms.htm): o material e' "
                 "protegido por direitos autorais; o uso permitido e' para "
                 "informacao e pesquisa, com citacao. O jogo recebe apenas "
                 "valores derivados (tonelagem anual por porto), nao os "
                 "arquivos brutos."),
}
LICENSE_UNCTAD = {
    "name": "UNCTAD Review of Maritime Transport 2025 - copyright United "
            "Nations; reproducao mediante autorizacao",
    "url": "https://unctad.org/page/copyright",
    "commercial_ok": False,
    "verified_on": "2026-12-06",
    "quote": ("Requests to reproduce excerpts or to photocopy should be "
              "addressed to the Copyright Clearance Centre at copyright.com."),
    "attribution_required": UNCTAD_CITATION,
    "evidence": ("Pagina de copyright do PDF rmt2025_en.pdf: pedidos de "
                 "reproducao devem ser enderecados ao Copyright Clearance "
                 "Center; o PDF nao e' redistribuido. O total mundial e' "
                 "usado apenas como conferencia externa."),
}


def cache_dir(override: Optional[str]) -> str:
    if override:
        path = os.path.abspath(override)
    else:
        root = os.environ.get("OPENGS_TMP") or "G:/opengs_tmp"
        path = os.path.join(root, "r6", "ports")
    os.makedirs(path, exist_ok=True)
    return path


def sha256_of(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _load_pins(cache: str) -> Dict[str, dict]:
    path = os.path.join(cache, "pins.json")
    if not os.path.exists(path):
        return {}
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)


def _save_pins(cache: str, pins: Dict[str, dict]) -> None:
    path = os.path.join(cache, "pins.json")
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(pins, fh, ensure_ascii=False, indent=2, sort_keys=True)
        fh.write("\n")


def _now_utc() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _fetch_json(url: str, tries: int = 4) -> dict:
    last: Optional[Exception] = None
    for attempt in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=180) as resp:
                return json.loads(resp.read().decode("utf-8"))
        except Exception as exc:  # noqa: BLE001 - retry de rede
            last = exc
            time.sleep(1.5 * (attempt + 1))
    raise RuntimeError("falha ao baixar %s: %s" % (url, last))


def _query_url(service: str, layer: int, params: Dict[str, object]) -> str:
    return "%s/%s/FeatureServer/%d/query?%s" % (
        ARCGIS, service, layer, urllib.parse.urlencode(params))


def _fetch_identity() -> Tuple[List[dict], str]:
    rows: List[dict] = []
    offset = 0
    first_url = ""
    while True:
        params = {
            "where": "1=1",
            "outFields": "*",
            "returnGeometry": "false",
            "f": "json",
            "resultOffset": offset,
            "resultRecordCount": 1000,
        }
        url = _query_url(IDENTITY_SERVICE, 0, params)
        if not first_url:
            first_url = url
        payload = _fetch_json(url)
        if "error" in payload:
            raise RuntimeError(payload["error"])
        feats = payload.get("features", [])
        rows.extend(feat["attributes"] for feat in feats)
        if not payload.get("exceededTransferLimit") or not feats:
            break
        offset += len(feats)
    rows.sort(key=lambda row: str(row.get("portid", "")))
    return rows, first_url


def _fetch_daily(year: int) -> Tuple[List[dict], str]:
    stats = [
        {"statisticType": "sum", "onStatisticField": "import",
         "outStatisticFieldName": "imp"},
        {"statisticType": "sum", "onStatisticField": "export",
         "outStatisticFieldName": "exp"},
        {"statisticType": "count", "onStatisticField": "date",
         "outStatisticFieldName": "days"},
    ]
    rows: List[dict] = []
    offset = 0
    first_url = ""
    while True:
        params = {
            "where": "year=%d" % year,
            "outFields": "portid,portname,ISO3",
            "outStatistics": json.dumps(stats, separators=(",", ":")),
            "groupByFieldsForStatistics": "portid,portname,ISO3",
            "returnGeometry": "false",
            "f": "json",
            "resultOffset": offset,
            "resultRecordCount": 1000,
        }
        url = _query_url(DAILY_SERVICE, 0, params)
        if not first_url:
            first_url = url
        payload = _fetch_json(url)
        if "error" in payload:
            raise RuntimeError(payload["error"])
        feats = payload.get("features", [])
        rows.extend(feat["attributes"] for feat in feats)
        if not payload.get("exceededTransferLimit") or not feats:
            break
        offset += len(feats)
    rows.sort(key=lambda row: str(row.get("portid", "")))
    return rows, first_url


def _snapshot(cache: str, name: str, rows: List[dict], url: str,
              pins: Dict[str, dict], refresh: bool) -> Tuple[str, str, str, int]:
    """Grava/reaproveita o snapshot; devolve (path, sha, retrieved, bytes)."""
    path = os.path.join(cache, name)
    expected = None if refresh else (pins.get(name) or {}).get("sha256")
    if os.path.exists(path) and expected:
        digest = sha256_of(path)
        if digest != expected:
            raise SystemExit(
                "ERRO: %s diverge do pin (%s != %s). Use --refresh para "
                "recoletar explicitamente." % (name, digest, expected))
        meta = pins[name]
        return path, digest, meta["retrieved"], os.path.getsize(path)
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(rows, fh, ensure_ascii=False, indent=1, sort_keys=True)
        fh.write("\n")
    digest = sha256_of(path)
    retrieved = _now_utc()
    pins[name] = {
        "url": url,
        "bytes": os.path.getsize(path),
        "sha256": digest,
        "retrieved": retrieved,
    }
    _save_pins(cache, pins)
    return path, digest, retrieved, os.path.getsize(path)


def _download(cache: str, name: str, url: str, pins: Dict[str, dict],
              refresh: bool) -> Tuple[str, str, str, int]:
    path = os.path.join(cache, name)
    if os.path.exists(path) and not refresh and name in pins:
        meta = pins[name]
        digest = sha256_of(path)
        if digest != meta["sha256"]:
            raise SystemExit("ERRO: %s diverge do pin" % name)
        return path, digest, meta["retrieved"], os.path.getsize(path)
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(req, timeout=180) as resp:
        data = resp.read()
    with open(path, "wb") as fh:
        fh.write(data)
    digest = sha256_of(path)
    retrieved = _now_utc()
    pins[name] = {
        "url": url,
        "bytes": os.path.getsize(path),
        "sha256": digest,
        "retrieved": retrieved,
    }
    _save_pins(cache, pins)
    return path, digest, retrieved, os.path.getsize(path)


def _city_lonlat(city: dict) -> Tuple[float, float]:
    return (90.0 - float(city["y"]) * 180.0 / MAP_HEIGHT,
            float(city["x"]) * 360.0 / MAP_WIDTH - 180.0)


def _haversine(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dphi = math.radians(lat2 - lat1)
    dlam = math.radians(lon2 - lon1)
    a = (math.sin(dphi / 2.0) ** 2
         + math.cos(p1) * math.cos(p2) * math.sin(dlam / 2.0) ** 2)
    return 2.0 * EARTH_RADIUS_KM * math.asin(math.sqrt(min(1.0, a)))


def _to_map(lat: float, lon: float) -> Tuple[float, float]:
    x = (lon + 180.0) / 360.0 * MAP_WIDTH
    y = (90.0 - lat) / 180.0 * MAP_HEIGHT
    return (round(max(0.0, min(MAP_WIDTH, x)), 1),
            round(max(0.0, min(MAP_HEIGHT, y)), 1))


def _slug(text: str) -> str:
    norm = unicodedata.normalize("NFKD", text)
    ascii_text = norm.encode("ascii", "ignore").decode("ascii")
    out = []
    for ch in ascii_text.upper():
        if ch.isalnum():
            out.append(ch)
        elif out and out[-1] != "-":
            out.append("-")
    return "".join(out).strip("-") or "PORT"


def _port_id(iso3: str, lo_code: str, name: str, portid: str,
             used: set) -> str:
    # UN/LOCODE vem como "NL RTM" ou "NLRTM" (pais + localidade). O id do jogo
    # usa a localidade de 3 letras (RTM), como nos portos do cenario.
    raw = "".join(ch for ch in (lo_code or "").upper() if ch.isalnum())
    if len(raw) >= 5:
        base = raw[-3:]
    elif raw:
        base = raw
    else:
        base = _slug(name)[:3]
    candidate = "%s-%s" % (iso3, base)
    if candidate not in used:
        used.add(candidate)
        return candidate
    suffix = "".join(ch for ch in portid if ch.isdigit())[-4:] or "X"
    candidate = "%s-%s-%s" % (iso3, base, suffix)
    counter = 2
    while candidate in used:
        candidate = "%s-%s-%s-%d" % (iso3, base, suffix, counter)
        counter += 1
    used.add(candidate)
    return candidate


def _candidates(iso3: str, game_ids: set) -> List[str]:
    if iso3 in ISO3_ALIASES:
        return list(ISO3_ALIASES[iso3])
    if iso3 in game_ids:
        return [iso3]
    return []


def _mapping_method(iso3: str, game_tag: str) -> str:
    if iso3 in ("NLD", "PSE", "ESH"):
        return "iso_alias"
    if iso3 == "SOM" and game_tag == "SOL":
        return "proxy_parent"
    if iso3 in ISO3_ALIASES:
        return "territory_parent"
    if iso3 != game_tag:
        return "territory_parent"
    return "direct"


def _cached_snapshot(cache: str, name: str, pins: Dict[str, dict],
                     refresh: bool):
    """Le o snapshot pinado do cache, se existir; senao devolve None."""
    if refresh:
        return None
    path = os.path.join(cache, name)
    meta = pins.get(name)
    if not os.path.exists(path) or not meta:
        return None
    digest = sha256_of(path)
    if digest != meta.get("sha256"):
        raise SystemExit("ERRO: %s diverge do pin" % name)
    with open(path, encoding="utf-8") as fh:
        rows = json.load(fh)
    return rows, path, digest, meta.get("url", ""), meta.get("retrieved", ""), os.path.getsize(path)


def build(cache: str, refresh: bool) -> dict:
    pins = _load_pins(cache)
    ident_cached = _cached_snapshot(
        cache, "portwatch_ports_identity.json", pins, refresh)
    if ident_cached is None:
        identity, identity_url = _fetch_identity()
        ident_path, ident_sha, ident_ret, ident_bytes = _snapshot(
            cache, "portwatch_ports_identity.json", identity, identity_url,
            pins, refresh)
    else:
        identity, ident_path, ident_sha, identity_url, ident_ret, ident_bytes = ident_cached

    ref_name = "portwatch_daily_%d.json" % REFERENCE_YEAR
    ref_cached = _cached_snapshot(cache, ref_name, pins, refresh)
    if ref_cached is None:
        daily_ref, daily_ref_url = _fetch_daily(REFERENCE_YEAR)
        ref_path, ref_sha, ref_ret, ref_bytes = _snapshot(
            cache, ref_name, daily_ref, daily_ref_url, pins, refresh)
    else:
        daily_ref, ref_path, ref_sha, daily_ref_url, ref_ret, ref_bytes = ref_cached

    stale_name = "portwatch_daily_%d.json" % STALE_YEAR
    stale_cached = _cached_snapshot(cache, stale_name, pins, refresh)
    if stale_cached is None:
        daily_stale, daily_stale_url = _fetch_daily(STALE_YEAR)
        stale_path, stale_sha, stale_ret, stale_bytes = _snapshot(
            cache, stale_name, daily_stale, daily_stale_url, pins, refresh)
    else:
        daily_stale, stale_path, stale_sha, daily_stale_url, stale_ret, stale_bytes = stale_cached

    # UNCTAD: a fonte externa de conferencia (PDF pinado, nao redistribuido).
    unctad_path, unctad_sha, unctad_ret, unctad_bytes = _download(
        cache, "unctad_rmt2025.pdf", UNCTAD_URL, pins, refresh)

    with open(CITIES_PATH, encoding="utf-8") as fh:
        cities = json.load(fh)
    with open(NATIONS_PATH, encoding="utf-8") as fh:
        nations = json.load(fh)
    income_by_nation: Dict[str, str] = {}
    if os.path.exists(LABOR_PATH):
        with open(LABOR_PATH, encoding="utf-8") as fh:
            labor = json.load(fh)
        income_by_nation = labor.get("income_group_by_nation") or {}
    game_ids = {n["id"] for n in nations}
    nation_meta = {n["id"]: n for n in nations}

    by_nation: Dict[str, List[dict]] = {}
    for city in cities:
        by_nation.setdefault(city["nation"], []).append(city)
    landmasses_by_nation = {
        tag: {c["landmass"] for c in rows} for tag, rows in by_nation.items()
    }
    an: Dict[str, Optional[float]] = {}
    pop_real: Dict[str, float] = {}
    pop_sim: Dict[str, float] = {}
    for tag in game_ids:
        real = sum(float(c.get("population") or 0.0)
                   for c in by_nation.get(tag, []))
        sim = sum(float(c.get("sim_population") or 0.0)
                  for c in by_nation.get(tag, []))
        pop_real[tag] = real
        pop_sim[tag] = sim
        an[tag] = (sim / real) if real > 0 else None

    ref = {row["portid"]: row for row in daily_ref}
    stale = {row["portid"]: row for row in daily_stale}
    used_ids: set = set()
    mapped: List[dict] = []
    unmapped: List[dict] = []
    nation_ports: Dict[str, List[dict]] = {}

    for port in identity:
        iso3 = str(port.get("ISO3") or "").strip().upper()
        portid = str(port.get("portid") or "")
        name = str(port.get("portname") or "").strip()
        fullname = str(port.get("fullname") or "").strip()
        if not name and fullname:
            name = fullname.split(",")[0].strip()
        lat = port.get("lat")
        lon = port.get("lon")
        cands = _candidates(iso3, game_ids)
        if not cands or lat is None or lon is None:
            unmapped.append({
                "portid": portid,
                "name": name,
                "iso3": iso3,
                "reason": "no_game_nation" if not cands else "no_coordinates",
            })
            continue

        best_any: Optional[Tuple[float, dict]] = None
        for city in cities:
            clat, clon = _city_lonlat(city)
            dist = _haversine(float(lat), float(lon), clat, clon)
            if best_any is None or dist < best_any[0]:
                best_any = (dist, city)
        best_nat: Optional[Tuple[float, dict]] = None
        for tag in cands:
            for city in by_nation.get(tag, []):
                clat, clon = _city_lonlat(city)
                dist = _haversine(float(lat), float(lon), clat, clon)
                if best_nat is None or dist < best_nat[0]:
                    best_nat = (dist, city)
        if best_nat is None:
            unmapped.append({
                "portid": portid, "name": name, "iso3": iso3,
                "reason": "no_city_of_nation",
            })
            continue
        d_any, c_any = best_any  # type: ignore[misc]
        d_nat, c_nat = best_nat  # type: ignore[misc]
        if d_nat <= HOST_TOLERANCE_KM:
            mapping = "host"
            host_city = c_nat["id"]
            landmass = c_nat["landmass"]
        elif d_any <= HOST_TOLERANCE_KM:
            if c_any["landmass"] not in landmasses_by_nation.get(
                    c_any["nation"], set()):
                unmapped.append({
                    "portid": portid, "name": name, "iso3": iso3,
                    "reason": "landmass_not_represented",
                    "nearest_city": c_any["id"],
                    "distance_km": round(d_any, 1),
                })
                continue
            mapping = "landmass_only"
            host_city = ""
            landmass = c_nat["landmass"]
        elif d_nat <= NO_HOST_MAX_KM:
            mapping = "no_host_far"
            host_city = ""
            landmass = c_nat["landmass"]
        else:
            unmapped.append({
                "portid": portid, "name": name, "iso3": iso3,
                "reason": "far_from_nation_city",
                "nearest_city": c_nat["id"],
                "distance_km": round(d_nat, 1),
            })
            continue

        row_ref = ref.get(portid, {})
        row_stale = stale.get(portid, {})
        imp_ref = int(row_ref.get("imp") or 0)
        exp_ref = int(row_ref.get("exp") or 0)
        imp_stale = int(row_stale.get("imp") or 0)
        exp_stale = int(row_stale.get("exp") or 0)
        if imp_ref + exp_ref > 0:
            status = "ok"
            year = REFERENCE_YEAR
            imp, exp = imp_ref, exp_ref
            data_status = "observed_port"
        elif imp_stale + exp_stale > 0:
            status = "stale"
            year = STALE_YEAR
            imp, exp = imp_stale, exp_stale
            data_status = "observed_port"
        else:
            status = "no_data"
            year = None
            imp, exp = 0, 0
            data_status = "unknown"
        throughput = imp + exp
        factor = an.get(c_nat["nation"])
        if status == "no_data" or factor is None:
            capacity = 0.0
            capacity_basis = "no_data" if status == "no_data" else "no_population_factor"
        else:
            capacity = round(factor * throughput / 365.0, 3)
            capacity_basis = "%s_%d" % ("stale" if status == "stale" else "a_n",
                                        year)
        x, y = _to_map(float(lat), float(lon))
        game_id = _port_id(iso3, str(port.get("LOCODE") or ""), name,
                           portid, used_ids)
        record = {
            "id": game_id,
            "name": name,
            "source_name": fullname or name,
            "source_id": portid,
            "lo_code": str(port.get("LOCODE") or ""),
            "iso3": iso3,
            "nation": c_nat["nation"],
            "landmass": landmass,
            "x": x,
            "y": y,
            "port_of": host_city,
            "host_city": host_city,
            "host_distance_km": round(d_nat, 1) if host_city else None,
            "nearest_city": c_nat["id"],
            "nearest_city_distance_km": round(d_nat, 1),
            "nearest_any_city": c_any["id"],
            "nearest_any_distance_km": round(d_any, 1),
            "mapping": mapping,
            "throughput_t_year": throughput,
            "throughput_reference_year": year,
            "import_t_year": imp,
            "export_t_year": exp,
            "data_status": data_status,
            "status": status,
            "source": "imf_portwatch_daily_ports",
            "capacity_t_per_day": capacity,
            "capacity_basis": capacity_basis,
            "a_n": round(factor, 9) if factor is not None else None,
            "vessel_count_total": port.get("vessel_count_total"),
        }
        mapped.append(record)
        nation_ports.setdefault(c_nat["nation"], []).append(record)

    mapped.sort(key=lambda row: row["id"])
    unmapped.sort(key=lambda row: (-_unmapped_tons(row, ref, stale),
                                   str(row.get("name") or "")))

    # Totais mundiais do PortWatch (todos os portos da fonte, nao so' o seed).
    def _world(rows: Dict[str, dict]) -> dict:
        imp = sum(int(r.get("imp") or 0) for r in rows.values())
        exp = sum(int(r.get("exp") or 0) for r in rows.values())
        pos = sum(1 for r in rows.values()
                  if int(r.get("imp") or 0) + int(r.get("exp") or 0) > 0)
        return {"import_t": imp, "export_t": exp, "both_t": imp + exp,
                "ports_positive": pos, "ports_zero": len(rows) - pos}

    world_ref = _world(ref)
    world_stale = _world(stale)
    cap_sum = sum(float(row["capacity_t_per_day"]) for row in mapped)
    seeded_throughput = sum(int(row["throughput_t_year"]) for row in mapped)
    global_real = sum(pop_real.values())
    global_sim = sum(pop_sim.values())
    by_status = {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
    by_data_status: Dict[str, int] = {}
    by_income: Dict[str, dict] = {}
    by_region: Dict[str, dict] = {}
    for row in mapped:
        by_status[row["status"]] = by_status.get(row["status"], 0) + 1
        by_data_status[row["data_status"]] = by_data_status.get(
            row["data_status"], 0) + 1
        group = income_by_nation.get(row["nation"], "INX")
        bucket = by_income.setdefault(group, {
            "ports": 0, "throughput_t_year": 0, "capacity_t_per_day": 0.0,
            "by_status": {s: 0 for s in ("ok", "stale", "proxy", "no_data")},
        })
        bucket["ports"] += 1
        bucket["throughput_t_year"] += int(row["throughput_t_year"])
        bucket["capacity_t_per_day"] += float(row["capacity_t_per_day"])
        bucket["by_status"][row["status"]] += 1
        region = str(nation_meta.get(row["nation"], {}).get("region") or "?")
        rb = by_region.setdefault(region, {
            "ports": 0, "throughput_t_year": 0, "capacity_t_per_day": 0.0,
        })
        rb["ports"] += 1
        rb["throughput_t_year"] += int(row["throughput_t_year"])
        rb["capacity_t_per_day"] += float(row["capacity_t_per_day"])
    for bucket in by_income.values():
        bucket["capacity_t_per_day"] = round(bucket["capacity_t_per_day"], 3)
    for bucket in by_region.values():
        bucket["capacity_t_per_day"] = round(bucket["capacity_t_per_day"], 3)

    # Resumo por nacao (as 138 com porto) e as 41 sem porto.
    nations_block: Dict[str, dict] = {}
    for tag in sorted(nation_ports):
        rows = nation_ports[tag]
        meta = nation_meta.get(tag, {})
        counts = {s: 0 for s in ("ok", "stale", "proxy", "no_data")}
        for row in rows:
            counts[row["status"]] += 1
        if counts["ok"] > 0:
            status = "ok"
        elif counts["stale"] > 0:
            status = "stale"
        else:
            status = "no_data"
        nations_block[tag] = {
            "name": meta.get("name"),
            "region": meta.get("region"),
            "income_group": income_by_nation.get(tag, "INX"),
            "real_population": round(pop_real.get(tag, 0.0), 3),
            "sim_population": round(pop_sim.get(tag, 0.0), 3),
            "a_n": round(an[tag], 9) if an.get(tag) is not None else None,
            "status": status,
            "ports": len(rows),
            "by_status": counts,
            "throughput_t_year": sum(int(r["throughput_t_year"]) for r in rows),
            "capacity_t_per_day": round(
                sum(float(r["capacity_t_per_day"]) for r in rows), 3),
        }
    no_data_nations = []
    for tag in sorted(game_ids - set(nation_ports)):
        meta = nation_meta.get(tag, {})
        no_data_nations.append({
            "nation": tag,
            "name": meta.get("name"),
            "region": meta.get("region"),
            "income_group": income_by_nation.get(tag, "INX"),
            "reason": "no_portwatch_port_mapped",
            "portwatch_ports": 0,
        })

    # Top-10 e auditoria pedida pelo gate B1.
    top10 = sorted(mapped, key=lambda r: -int(r["throughput_t_year"]))[:10]
    audit = {
        "rotterdam": _audit_nation(nation_ports.get("NED", []), "Rotterdam"),
        "panama": _audit_nation(nation_ports.get("PAN", []), None),
        "egypt": _audit_nation(nation_ports.get("EGY", []), None),
        "top10": [{"id": r["id"], "name": r["name"], "nation": r["nation"],
                   "throughput_t_year": r["throughput_t_year"],
                   "capacity_t_per_day": r["capacity_t_per_day"]}
                  for r in top10],
        "nations_with_port": sorted(nation_ports),
        "nations_without_port": sorted(game_ids - set(nation_ports)),
    }

    # Conferencia UNCTAD 2024 (PortWatch 2024 x total mundial publicado).
    imp24 = world_stale["import_t"]
    exp24 = world_stale["export_t"]
    unc = {
        "year": 2024,
        "unctad_world_seaborne_t": UNCTAD_WORLD_T_2024,
        "portwatch_import_t": imp24,
        "portwatch_export_t": exp24,
        "delta_import_pct": round((imp24 - UNCTAD_WORLD_T_2024)
                                  / UNCTAD_WORLD_T_2024 * 100.0, 2),
        "delta_export_pct": round((exp24 - UNCTAD_WORLD_T_2024)
                                  / UNCTAD_WORLD_T_2024 * 100.0, 2),
        "status": ("ok" if abs(imp24 - UNCTAD_WORLD_T_2024)
                   / UNCTAD_WORLD_T_2024 <= 0.10
                   and abs(exp24 - UNCTAD_WORLD_T_2024)
                   / UNCTAD_WORLD_T_2024 <= 0.10 else "check"),
        "source_url": UNCTAD_LANDING,
        "citation": UNCTAD_CITATION,
        "note": ("UNCTAD RMT 2025 publica 12.720 milhoes de t de comercio "
                 "maritimo em 2024; o PortWatch 2024 soma importacao e "
                 "exportacao por porto. Os dois lados do cais sao comparados "
                 "separadamente ao total publicado."),
    }

    sources = [
        {
            "id": "imf_portwatch_ports_identity",
            "file": "portwatch_ports_identity.json",
            "publisher": "IMF PortWatch (UN Global Platform) - "
                         "PortWatch_ports_database",
            "url": identity_url,
            "landing_url": "https://portwatch.imf.org/datasets/portwatch-ports-database",
            "retrieved": ident_ret,
            "bytes": ident_bytes,
            "sha256": ident_sha,
            "role": "identidade, coordenadas, ISO3, LOCODE",
            "vintage": "snapshot 2026-12-06",
            "license": LICENSE_PORTWATCH,
            "status": "used_restricted",
            "blocker": ("termos IMF reservam direitos; so' a identidade e os "
                        "valores derivados entram no jogo; os arquivos brutos "
                        "nao sao redistribuidos"),
        },
        {
            "id": "imf_portwatch_daily_%d" % REFERENCE_YEAR,
            "file": "portwatch_daily_%d.json" % REFERENCE_YEAR,
            "publisher": "IMF PortWatch (UN Global Platform) - "
                         "Daily_Ports_Data",
            "url": daily_ref_url,
            "landing_url": "https://portwatch.imf.org/datasets/daily-ports-data",
            "retrieved": ref_ret,
            "bytes": ref_bytes,
            "sha256": ref_sha,
            "role": "throughput_t_year (import+export, toneladas metricas)",
            "vintage": "%d-01-01..%d-12-31" % (REFERENCE_YEAR, REFERENCE_YEAR),
            "license": LICENSE_PORTWATCH,
            "status": "used_restricted",
            "blocker": ("termos IMF reservam direitos; so' a tonelagem anual "
                        "derivada por porto entra no jogo"),
        },
        {
            "id": "imf_portwatch_daily_%d" % STALE_YEAR,
            "file": "portwatch_daily_%d.json" % STALE_YEAR,
            "publisher": "IMF PortWatch (UN Global Platform) - "
                         "Daily_Ports_Data",
            "url": daily_stale_url,
            "landing_url": "https://portwatch.imf.org/datasets/daily-ports-data",
            "retrieved": stale_ret,
            "bytes": stale_bytes,
            "sha256": stale_sha,
            "role": "fallback stale e conferencia UNCTAD",
            "vintage": "%d-01-01..%d-12-31" % (STALE_YEAR, STALE_YEAR),
            "license": LICENSE_PORTWATCH,
            "status": "used_restricted",
            "blocker": ("termos IMF reservam direitos; so' a tonelagem anual "
                        "derivada por porto entra no jogo"),
        },
        {
            "id": "unctad_rmt_2025",
            "file": "unctad_rmt2025.pdf",
            "publisher": "UNCTAD - Review of Maritime Transport 2025",
            "url": UNCTAD_URL,
            "landing_url": UNCTAD_LANDING,
            "retrieved": unctad_ret,
            "bytes": unctad_bytes,
            "sha256": unctad_sha,
            "role": "cross-check_only (total mundial 2024)",
            "vintage": "2024",
            "license": LICENSE_UNCTAD,
            "status": "used_restricted",
            "blocker": ("copyright United Nations; o PDF nao e' "
                        "redistribuido; so' o total publicado e' citado como "
                        "conferencia"),
        },
    ]

    payload = {
        "version": 1,
        "dataset": "ports_2026",
        "source": ("IMF PortWatch Daily_Ports_Data (AIS, UN Global Platform) "
                   "+ PortWatch_ports_database; conferencia UNCTAD RMT 2025"),
        "url": "https://portwatch.imf.org/datasets/daily-ports-data",
        "retrieved": max(ident_ret, ref_ret, stale_ret),
        "reference_year": REFERENCE_YEAR,
        "stale_year": STALE_YEAR,
        "sources": sources,
        "meta": {
            "builder": "tools/data_pipeline/build_ports.py",
            "rule": ("R_p = import+export do ano de referencia; K_p(0) = "
                     "a_n * R_p / 365; a_n = sim_population/population da "
                     "nacao; porto sem dado = capacidade 0 declarada."),
            "units": "toneladas metricas; t/dia na capacidade",
            "host_tolerance_km": HOST_TOLERANCE_KM,
            "no_host_max_km": NO_HOST_MAX_KM,
            "coordinate_projection": ("x=(lon+180)/360*5000; "
                                      "y=(90-lat)/180*2500"),
            "source_swap": {
                "wanted": "NGA World Port Index (Pub 150) - dominio publico",
                "used": "IMF PortWatch PortWatch_ports_database",
                "reason": ("o servico da NGA (msi.nga.mil) respondeu HTTP 503 "
                           "durante a coleta; a identidade veio da mesma fonte "
                           "que a tonelagem (PortWatch), declarada como "
                           "used_restricted"),
            },
            "no_data_rule": ("sem tonelagem em 2025 e 2024 -> no_data, "
                             "capacidade 0; sem tonelagem em 2025 mas com 2024 "
                             "-> stale, capacidade pelo dado de 2024"),
            "mapping_rule": ("cidade da mesma nacao do jogo mais proxima; "
                             "<=150 km vira port_of; 150-800 km semeia sem "
                             "sede e herda a massa; >800 km ou nacao fora do "
                             "jogo fica em coverage.unmapped"),
        },
        "license_note": ("PortWatch e' used_restricted (termos IMF); o jogo "
                         "guarda apenas valores derivados. UNCTAD e' "
                         "cross-check_only; o PDF nao e' redistribuido. "
                         "Atribuicao obrigatoria: " + PORTWATCH_ATTRIBUTION),
        "coverage": {
            "ports_total": len(identity),
            "ports_seeded": len(mapped),
            "ports_unmapped": len(unmapped),
            "nations_total": len(game_ids),
            "nations_with_data": len(nations_block),
            "nations_no_data": len(no_data_nations),
            "by_status": by_status,
            "by_data_status": by_data_status,
            "by_income_group": by_income,
            "by_region": by_region,
            "by_method": _method_counts(mapped, identity, game_ids),
            "no_data": no_data_nations,
            "unmapped": unmapped,
        },
        "world_totals": {
            "portwatch_%d" % REFERENCE_YEAR: world_ref,
            "portwatch_%d" % STALE_YEAR: world_stale,
            "seeded_throughput_t_year": seeded_throughput,
            "seeded_capacity_t_per_day": round(cap_sum, 3),
            "seeded_capacity_t_year": round(cap_sum * 365.0, 3),
            "global_real_population": round(global_real, 3),
            "global_sim_population": round(global_sim, 3),
            "global_a_n": round(global_sim / global_real, 9)
            if global_real > 0 else None,
            "weighted_a_n_by_throughput": round(
                cap_sum * 365.0 / seeded_throughput, 9)
            if seeded_throughput > 0 else None,
            "unctad_crosscheck": unc,
        },
        "audit": audit,
        "nations": nations_block,
        "ports": mapped,
    }
    return payload


def _unmapped_tons(row: dict, ref: Dict[str, dict],
                   stale: Dict[str, dict]) -> int:
    portid = str(row.get("portid") or "")
    r = ref.get(portid, {})
    s = stale.get(portid, {})
    return int((r.get("imp") or 0) + (r.get("exp") or 0)
               + (s.get("imp") or 0) + (s.get("exp") or 0))


def _method_counts(mapped: List[dict], identity: List[dict],
                   game_ids: set) -> Dict[str, int]:
    by_iso = {str(p.get("portid")): str(p.get("ISO3") or "") for p in identity}
    counts = {"direct": 0, "iso_alias": 0, "proxy_parent": 0,
              "territory_parent": 0}
    for row in mapped:
        iso3 = by_iso.get(str(row.get("source_id")), row.get("iso3", ""))
        method = _mapping_method(iso3, row["nation"])
        counts[method] = counts.get(method, 0) + 1
    return counts


def _audit_nation(rows: List[dict], name_filter: Optional[str]) -> dict:
    selected = rows
    if name_filter:
        selected = [r for r in rows if name_filter.lower() in r["name"].lower()]
    return {
        "present": bool(selected),
        "ports": [{
            "id": r["id"], "name": r["name"], "nation": r["nation"],
            "throughput_t_year": r["throughput_t_year"],
            "capacity_t_per_day": r["capacity_t_per_day"],
            "status": r["status"], "port_of": r["port_of"],
        } for r in sorted(selected, key=lambda r: -int(r["throughput_t_year"]))],
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cache", default=None,
                    help="pasta de cache (default G:/opengs_tmp/r6/ports)")
    ap.add_argument("--check", action="store_true",
                    help="nao escreve o JSON; so' relata a cobertura")
    ap.add_argument("--refresh", action="store_true",
                    help="recoleta as fontes e atualiza os pins")
    args = ap.parse_args()
    cache = cache_dir(args.cache)
    payload = build(cache, args.refresh)

    cov = payload["coverage"]
    world = payload["world_totals"]
    print("portos: total=%d semeado=%d fora=%d | nacoes=%d/%d" % (
        cov["ports_total"], cov["ports_seeded"], cov["ports_unmapped"],
        cov["nations_with_data"], cov["nations_total"]))
    print("status: %s" % json.dumps(cov["by_status"], ensure_ascii=False))
    print("PortWatch %d: import=%.0f t export=%.0f t" % (
        REFERENCE_YEAR, world["portwatch_%d" % REFERENCE_YEAR]["import_t"],
        world["portwatch_%d" % REFERENCE_YEAR]["export_t"]))
    print("UNCTAD 2024: %s (delta import %.2f%%, export %.2f%%)" % (
        world["unctad_crosscheck"]["status"],
        world["unctad_crosscheck"]["delta_import_pct"],
        world["unctad_crosscheck"]["delta_export_pct"]))
    print("capacidade semeada: %.1f t/dia (a_n global %.6f)" % (
        world["seeded_capacity_t_per_day"], world["global_a_n"]))

    if args.check:
        print("--check: JSON nao escrito")
        return 0

    common.write_json(OUT_PATH, payload)
    block = {
        "file": "ports_2026.json",
        "builder": "tools/data_pipeline/build_ports.py",
        "retrieved": payload["retrieved"],
        "coverage": cov["nations_with_data"],
        "sources": payload["sources"],
    }
    common.upsert_sources_index(SOURCES_PATH, "ports_2026", block)
    print("escrito: %s (sha256 %s)" % (
        os.path.relpath(OUT_PATH, ROOT).replace("\\", "/"),
        common.sha256_of(OUT_PATH)))
    print("indice: %s" % os.path.relpath(SOURCES_PATH, ROOT).replace("\\", "/"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
