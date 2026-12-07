#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""ESCALA R6/G1 - constroi `data/definitions/economy/goods_production_2026.json`.

Pipeline de DADO do §17 de `docs/economy/rework/ESCALA_desenho.md` (d29de291):
nivel + mix + split intra-classe + share exportavel por nacao x 16 categorias
da industria de bens. **Nao toca no jogo** (sem Godot, sem C++, sem lock, sem
flag): e' builder Python puro, no mesmo contrato do `build_sector_employment.py`.

Fontes (todas abertas, pinadas por SHA-256 do arquivo baixado):

  wdi_mva       World Bank WDI `NV.IND.MANF.CD` - valor adicionado da manufatura
                (US$ correntes) por pais/ano, 2015-2024. **Nivel** do pais.
                https://api.worldbank.org/v2/country/all/indicator/NV.IND.MANF.CD
                Licenca CC BY 4.0.
  stan_2025     OECD STAN 2025 edition (`OECD.STI.PIE:DSD_STAN@DF_STAN_2025`,
                medida B1G e P1, precos correntes, 2015-2024) - **mix** ISIC
                Rev.4 2-digit (C10..C33), em moeda nacional (XDC, milhoes), so
                as shares importam. STAN 2025 nao publica C31/C32.
                https://sdmx.oecd.org/public/rest/data/OECD.STI.PIE,DSD_STAN@DF_STAN_2025,1.0/
  wiod_sea      WIOD 2016 release - Socio Economic Accounts (`GO` e `VA` por
                pais x industria ISIC Rev.4, 2000-2014, 43 paises). **Gapfill**
                de C31/C32 e **mix alternativo** para paises fora do STAN.
                https://dataverse.nl/api/access/datafile/199095
                (DOI 10.34894/PJ2M1C; uso aberto para pesquisa).
  baci          CEPII BACI HS22 V202401b (release 2024-04-09), base derivada do
                UN Comtrade: exportacoes por exportador x importador x HS6,
                **2022**, valores em mil USD e quantidade em toneladas.
                **Split intra-classe**, **share exportavel** e valor unitario
                (p90) para `luxury_furniture`/`premium_spirits`.
                https://www.cepii.fr/DATA_DOWNLOAD/baci/data/BACI_HS22_V202401b.zip
                (DOI/landing: http://www.cepii.fr/CEPII/en/bdd_modele/bdd_modele_item.asp?id=37)

Mapeamento (§17.1.3/17.1.4, ISIC Rev.4 / HS):

  clothes C14 61+62 | shoes C15 64 | phone C26 8517 | computer C26 8471 |
  gasoline C19 2710.12/2710 (BACI agrega 2710.12 em 271000: heading inteiro) |
  medicine C21 3004 | antibiotics C21 2941 | vaccines C21 3002 |
  furniture C31 9401-9403 | luxury_furniture C31 9403>=p90 |
  appliances C27 8418/8422/8450/8508-8510/8516 | alcohol C11 2203-2206+2208 |
  premium_spirits C11 2208>=p90 | jewelry C32.1 7113/7114/7116 |
  car C29 8703 | drone C30.30 8806.

Regras (§17.1.5):

  * `status`: `ok` (ano >= 2023), `stale` (2000-2022 observado; WIOD 2014
    entra aqui como vintage antigo declarado), `proxy` (mediana do grupo de
    renda, renormalizada; nivel ausente = MVA per capita mediana do grupo) e
    `no_data` (nem grupo: declarado, nunca interpolado);
  * `share` de cada categoria soma 1 +- 1e-6 entre as 179 nacoes;
  * `luxury_furniture`/`premium_spirits` sao `proxy` por construcao
    (`method.unit_value = unit_value_p90_global`), pois nao ha linha HS
    separada; `drone` tambem e `proxy` (8806 e' subconjunto de C30.30);
  * `within_class` = exportacao do HS mapeado / proxy de exportacao da classe
    ISIC; o residuo nao mapeado da classe **nao** e' atribuido a categoria;
  * `value_usd` = valor bruto da producao atribuido (VA da classe x mix x
    split x razao output/VA); `va_usd` = valor adicionado atribuido;
  * share exportavel = exportacao FOB da categoria (BACI 2022) / valor de
    producao **no ano da exportacao** (nivel WDI do mesmo ano x mix x split x
    output/VA), limitada a 1 com `export_share_raw` e flag quando estoura;
    nacao sem WDI no ano da exportacao usa o valor corrente e declara.

Substituicoes declaradas (o que NAO foi usado e por que):

  * UNIDO INDSTAT4 e' a fonte canonica do pedido, mas a licenca **nao e'
    aberta**; nao foi baixada nem redistribuida. O caminho aberto entrega o
    mesmo contrato com vintage misto declarado (nivel 2015-2024, mix
    2015-2024/WIOD 2014, split BACI 2022).
  * ILOSTAT ISIC 2-digit nao entra no G1 (e' teto de emprego do G2b).
  * A API publica do UN Comtrade (`preview`) devolveu **429 de forma
    persistente** na rede deste agente (13 nacoes em ~20 min); a troca pela
    BACI (mesma base do Comtrade, agregada pela CEPII) foi declarada. BACI
    2022 e' o vintage mais novo do release 202401b, entao o split/exportavel
    sai `stale` declarado, nunca `ok`.

Uso:

    python tools/data_pipeline/build_goods_production.py [--check]
        [--cache DIR] [--fetch-only | --build-only]

Cache: `G:/opengs_tmp/r6/goods` (respeita `OPENGS_TMP`). Rode com `--fetch-only`
uma vez para baixar/pinar as fontes; o build seguinte e' offline.
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import math
import os
import statistics
import sys
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
ECO_DIR = os.path.join(ROOT, "data", "definitions", "economy")
OUT_JSON = os.path.join(ECO_DIR, "goods_production_2026.json")
LABOR_JSON = os.path.join(ECO_DIR, "labor_market_2026.json")

RETRIEVED = "2026-12-06"
CACHE_SUBDIR = ("r6", "goods")

# ---------------------------------------------------------------------------
# Fontes e pins (SHA-256 de controle; trocar pin e' decisao explicita)
# ---------------------------------------------------------------------------

WDI_URL = (
    "https://api.worldbank.org/v2/country/all/indicator/NV.IND.MANF.CD"
    "?format=json&per_page=20000&date=2015:2024"
)
WDI_NAME = "wdi_mva_2015_2024.json"

STAN_BASE = "https://sdmx.oecd.org/public/rest/data/OECD.STI.PIE,DSD_STAN@DF_STAN_2025,1.0/"
STAN_ACTS = (
    "C10+C11+C12+C13+C14+C15+C16+C17+C18+C19+C20+C21+C22+C23+C24+C25+C26+"
    "C27+C28+C29+C30+C31+C32+C33"
)
STAN_NAME = "stan_manufacturing_2015_2024.csv"
STAN_QUERY = "A.{areas}.{acts}.B1G+P1.V.?startPeriod=2015&endPeriod=2024&format=csvfilewithlabels"

WIOD_URL = "https://dataverse.nl/api/access/datafile/199095"
WIOD_NAME = "wiod_sea_2016.xlsx"

BACI_URL = "https://www.cepii.fr/DATA_DOWNLOAD/baci/data/BACI_HS22_V202401b.zip"
BACI_NAME = "baci_hs22_v202401b.zip"
BACI_YEAR = 2022
BACI_YEAR_CSV = "BACI_HS22_Y2022_V202401b.csv"
BACI_COUNTRY_CSV = "country_codes_V202401b.csv"
# release 202401b (2024-04-09): HS22, um CSV por ano, valores em mil USD e
# quantidade em toneladas metricas; base derivada do UN Comtrade pela CEPII.
BACI_URL_LANDING = "http://www.cepii.fr/CEPII/en/bdd_modele/bdd_modele_item.asp?id=37"
BACI_PUBLISHER = "CEPII - BACI (International Trade Database at the Product-Level, HS22 V202401b; base UN Comtrade)"
COMTRADE_EXPORTS_NAME = "baci_goods_exports.csv"
COMTRADE_UNIT_NAME = "baci_unit_values.csv"

# Pins preenchidos apos a primeira coleta; None = primeira execucao (grava).
SHA_WDI = "PENDING"
SHA_STAN = "PENDING"
SHA_WIOD = "PENDING"
SHA_BACI = "fbbc0e42294943f527b67c20ee4082abcaa60a6c23ea77da306762c0fb48cf38"
SHA_EXPORTS = "de20dcf31fb5cd675635bbbd00b160359bb3f1227bdd5e9ce2ea7d82366f46d9"
SHA_UNIT = "0f3a6b0e80eef9cb1bd25fae67b1406b6df1b10825e5d12819fa9a49ec51c6cf"

# ---------------------------------------------------------------------------
# Catalogo: 16 categorias do jogo -> classe ISIC + HS mapeado + proxy da classe
# ---------------------------------------------------------------------------

# proxies de exportacao da classe ISIC (HS), usados so como denominador do
# split intra-classe; nunca viram valor de producao por si.
HS_C26 = [
    "8517", "8471", "8541", "8542", "8534", "8523", "8525", "8526",
    "8527", "8528", "8529", "8532", "8533", "9001", "9002", "9003", "9004",
]
HS_C27 = [
    "8418", "8422", "8450", "8508", "8509", "8510", "8516",
    "8501", "8502", "8503", "8504", "8505", "8506", "8507", "8531", "8536",
    "8537", "8539", "8543", "8544", "8545", "8546", "8547", "8548", "9405",
]
HS_C31_C32 = [
    "9401", "9402", "9403", "9404", "9406",
    "7113", "7114", "7116", "7117",
    "9503", "9504", "9505", "9506",
    "9018", "9019", "9020", "9021", "9022",
    "9201", "9202", "9203", "9204", "9205", "9206", "9207",
    "9601", "9602", "9603", "9604", "9605", "9606",
]
HS_C29 = ["8701", "8702", "8703", "8704", "8705"]
HS_C21 = ["30"]
HS_C11 = ["22"]
HS_C19 = ["2710"]
HS_C30 = ["88"]
HS_C15 = ["64", "4201", "4202"]

CATEGORIES: List[dict] = [
    {"id": "clothes", "isic": "C14", "hs": ["61", "62"], "class": "C14",
     "denominator": ["61", "62"]},
    {"id": "shoes", "isic": "C15", "hs": ["64"], "class": "C15",
     "denominator": HS_C15},
    {"id": "phone", "isic": "C26", "hs": ["8517"], "class": "C26",
     "denominator": HS_C26},
    {"id": "computer", "isic": "C26", "hs": ["8471"], "class": "C26",
     "denominator": HS_C26},
    {"id": "gasoline", "isic": "C19", "hs": ["271012"], "class": "C19",
     "denominator": HS_C19},
    {"id": "medicine", "isic": "C21", "hs": ["3004"], "class": "C21",
     "denominator": HS_C21},
    {"id": "antibiotics", "isic": "C21", "hs": ["2941"], "class": "C21",
     "denominator": HS_C21},
    {"id": "vaccines", "isic": "C21",
     "hs": ["300241", "300242", "300249"], "class": "C21",
     "denominator": HS_C21},
    {"id": "furniture", "isic": "C31", "hs": ["9401", "9402", "9403"],
     "class": "C31", "denominator": HS_C31_C32},
    {"id": "luxury_furniture", "isic": "C31", "hs": ["9403"], "class": "C31",
     "denominator": HS_C31_C32, "unit_value": "furniture"},
    {"id": "appliances", "isic": "C27",
     "hs": ["8418", "8422", "8450", "8508", "8509", "8510", "8516"],
     "class": "C27", "denominator": HS_C27},
    {"id": "alcohol", "isic": "C11", "hs": ["2203", "2204", "2205", "2206",
                                            "2208"],
     "class": "C11", "denominator": HS_C11},
    {"id": "premium_spirits", "isic": "C11", "hs": ["2208"], "class": "C11",
     "denominator": HS_C11, "unit_value": "spirits"},
    {"id": "jewelry", "isic": "C32.1", "hs": ["7113", "7114", "7116"],
     "class": "C32", "denominator": None},
    {"id": "car", "isic": "C29", "hs": ["8703"], "class": "C29",
     "denominator": HS_C29},
    {"id": "drone", "isic": "C30.30", "hs": ["8806"], "class": "C30",
     "denominator": HS_C30, "forced_proxy": True},
]
CATEGORY_IDS = [c["id"] for c in CATEGORIES]
CATEGORY_BY_ID = {c["id"]: c for c in CATEGORIES}

FORCED_PROXY = {"luxury_furniture", "premium_spirits", "drone"}

ISIC_CLASSES = [
    "C10", "C11", "C12", "C13", "C14", "C15", "C16", "C17", "C18", "C19",
    "C20", "C21", "C22", "C23", "C24", "C25", "C26", "C27", "C28", "C29",
    "C30", "C31", "C32", "C33",
]

# C31_C32 do WIOD junta moveis (C31) com "outra manufatura" (C32). O que nao
# e' joalheria (C32.1) fica neste pseudo-grupo para NAO inflar as categorias.
VECTOR_KEYS = ISIC_CLASSES + ["OTHER_C31_C32"]

WIOD_INDUSTRIES = [
    "C10-C12", "C13-C15", "C16", "C17", "C18", "C19", "C20", "C21", "C22",
    "C23", "C24", "C25", "C26", "C27", "C28", "C29", "C30", "C31_C32", "C33",
]

GROUPS = ("HIC", "UMC", "LMC", "LIC", "INX")
OK_MIN_YEAR = 2023
STALE_MIN_YEAR = 2000
PROXY_MIN_GROUP_N = 5

# HS 6-digit lines used for the p90 unit-value split
UNIT_LINES = {
    "furniture": ["940310", "940320", "940330", "940340", "940350",
                  "940360", "940370", "940389", "940391", "940399"],
    "spirits": ["220820", "220830", "220840", "220850", "220860",
                "220870", "220890"],
}

ALL_CODES = sorted({
    code
    for spec in CATEGORIES
    for code in (spec["hs"] + (spec["denominator"] or []))
} | {"30", "22", "88"})

REQ_CHAPTERS = {code for code in ALL_CODES if len(code) == 2}
REQ_HEADINGS = {code for code in ALL_CODES if len(code) == 4}
REQ_HS6 = {code for code in ALL_CODES if len(code) == 6}
# BACI HS22 agrega 2710.12 em 271000 (sem subdivisao de gasolina): o valor do
# heading inteiro e' publicado sob 271012 e a categoria vira o proprio C19.
BACI_HS6_ALIAS = {"271000": "271012"}


# ---------------------------------------------------------------------------
# utilidades
# ---------------------------------------------------------------------------

def default_cache() -> str:
    root = os.environ.get("OPENGS_TMP") or common.DEFAULT_TMP
    return os.path.join(root, *CACHE_SUBDIR)


def roundv(value: Optional[float], ndigits: int = 9) -> Optional[float]:
    if value is None:
        return None
    return round(float(value), ndigits)


def median(values: Iterable[Optional[float]]) -> Tuple[Optional[float], int]:
    clean = [float(v) for v in values if v is not None]
    if not clean:
        return None, 0
    return statistics.median(clean), len(clean)


def pct90(values: Sequence[float]) -> Optional[float]:
    """Percentil 90 (interpolacao linear) de uma lista nao vazia."""
    if not values:
        return None
    ordered = sorted(values)
    if len(ordered) == 1:
        return ordered[0]
    pos = 0.9 * (len(ordered) - 1)
    low = int(math.floor(pos))
    high = int(math.ceil(pos))
    if low == high:
        return ordered[low]
    return ordered[low] + (ordered[high] - ordered[low]) * (pos - low)


def load_income_groups() -> Dict[str, str]:
    with open(LABOR_JSON, encoding="utf-8") as fh:
        labor = json.load(fh)
    groups = labor.get("income_group_by_nation") or {}
    if not groups:
        raise SystemExit(
            "ERRO: %s sem `income_group_by_nation`" % os.path.relpath(LABOR_JSON, ROOT)
        )
    return groups


def pop_by_nation() -> Dict[str, int]:
    return {n["id"]: int(n.get("population") or 0) for n in nation_codes.game_nations()}


def pin_or_none(value: str) -> Optional[str]:
    return None if value in ("", "PENDING", None) else value


# ---------------------------------------------------------------------------
# coleta
# ---------------------------------------------------------------------------

def fetch_wdi(cache: str) -> Tuple[str, str]:
    return common.fetch(WDI_URL, WDI_NAME, cache, forced_sha=pin_or_none(SHA_WDI))


def stan_url(game_ids: Sequence[str]) -> str:
    # aliases do jogo (NED/PSX/SAH/SOL) -> codigo da fonte; XKX nao esta no
    # CL_AREA do STAN 2025 (Kosovo nao reportante) e derrubaria a query inteira.
    areas = sorted({
        str(nation_codes.resolve(iso)["source_code"]) for iso in game_ids
    } - {"XKX"})
    return STAN_BASE + STAN_QUERY.format(areas="+".join(areas), acts=STAN_ACTS)


def fetch_stan(cache: str, game_ids: Sequence[str]) -> Tuple[str, str]:
    return common.fetch(stan_url(game_ids), STAN_NAME, cache,
                        forced_sha=pin_or_none(SHA_STAN))


def fetch_wiod(cache: str) -> Tuple[str, str]:
    return common.fetch(WIOD_URL, WIOD_NAME, cache,
                        forced_sha=pin_or_none(SHA_WIOD))


def fetch_baci(cache: str) -> Tuple[str, str]:
    return common.fetch(BACI_URL, BACI_NAME, cache,
                        forced_sha=pin_or_none(SHA_BACI))


def _reverse_source_map(game_ids: Sequence[str]) -> Dict[str, List[str]]:
    """ISO3 da fonte -> ids do jogo que apontam para ela (aliases/proxy_parent)."""
    out: Dict[str, List[str]] = {}
    for iso in game_ids:
        src = str(nation_codes.resolve(iso)["source_code"])
        out.setdefault(src, []).append(iso)
    # Taiwan e' 'Other Asia, nes' (S19) no BACI
    out.setdefault("S19", []).append("TWN")
    return out


def build_baci_trade(exports_path: str, unit_path: str, zip_path: str,
                     game_ids: Sequence[str]) -> None:
    """Le o BACI (zip, CSV do ano) e agrega exportacao por exportador x cmd.

    - uma passada streaming sobre o CSV (516 MB descomprimido);
    - valores convertidos de mil USD para USD; quantidade em toneladas;
    - 271000 (heading inteiro do BACI) publicado tambem sob 271012;
    - linhas HS6 de 9403/2208 dos top-6 exportadores vao para o CSV de
      valor unitario (p90 global).
    """
    import zipfile

    reverse = _reverse_source_map(game_ids)
    values: Dict[str, Dict[str, float]] = {}
    weights: Dict[str, Dict[str, float]] = {}
    unit: Dict[str, Dict[str, List[float]]] = {}

    with zipfile.ZipFile(zip_path) as archive:
        country_text = archive.read(BACI_COUNTRY_CSV).decode("utf-8-sig")
        code_to_iso: Dict[str, str] = {}
        for row in csv.DictReader(io.StringIO(country_text)):
            code = (row.get("country_code") or "").strip()
            iso = (row.get("country_iso3") or "").strip()
            if code and iso:
                code_to_iso[code] = iso
        code_to_iso["490"] = "S19"

        with archive.open(BACI_YEAR_CSV) as raw:
            text = io.TextIOWrapper(raw, encoding="utf-8", newline="")
            reader = csv.reader(text)
            header = next(reader)
            if [h.strip() for h in header[:6]] != ["t", "i", "j", "k", "v", "q"]:
                raise SystemExit("ERRO: BACI com cabecalho inesperado: %s" % header)
            for row in reader:
                if len(row) < 6:
                    continue
                product = row[3].strip()
                if len(product) != 6:
                    continue
                src = code_to_iso.get(row[1].strip())
                if not src or src not in reverse:
                    continue
                try:
                    value = float(row[4]) * 1000.0
                    weight = float(row[5])
                except (TypeError, ValueError):
                    continue
                vals = values.setdefault(src, {})
                wts = weights.setdefault(src, {})
                codes = []
                if product[:2] in REQ_CHAPTERS:
                    codes.append(product[:2])
                if product[:4] in REQ_HEADINGS:
                    codes.append(product[:4])
                if product in REQ_HS6:
                    codes.append(product)
                if product in BACI_HS6_ALIAS:
                    codes.append(BACI_HS6_ALIAS[product])
                for code in codes:
                    vals[code] = vals.get(code, 0.0) + value
                    wts[code] = wts.get(code, 0.0) + weight
                if product[:4] in ("9403", "2208"):
                    slot = unit.setdefault(src, {}).setdefault(product, [0.0, 0.0])
                    slot[0] += value
                    slot[1] += weight

    rows = []
    for src, entry in values.items():
        for code, value in entry.items():
            rows.append({
                "iso3": src,
                "year": BACI_YEAR,
                "cmd": code,
                "value": "%.2f" % value,
                "netWgt": "%.6f" % weights.get(src, {}).get(code, 0.0),
            })
    rows.sort(key=lambda r: (r["iso3"], r["cmd"]))

    # duplica para os ids do jogo que resolvem para cada ISO3 da fonte
    out_rows = []
    for row in rows:
        for game_id in reverse.get(row["iso3"], []):
            out_rows.append(dict(row, iso3=game_id))
    out_rows.sort(key=lambda r: (r["iso3"], r["cmd"]))
    tmp_exports = exports_path + ".part"
    with open(tmp_exports, "w", encoding="utf-8", newline="\n") as fh:
        writer = csv.DictWriter(fh, fieldnames=["iso3", "year", "cmd", "value", "netWgt"],
                                lineterminator="\n")
        writer.writeheader()
        writer.writerows(out_rows)
    os.replace(tmp_exports, exports_path)

    # valor unitario: top-6 exportadores por 9403 e por 2208 (sem duplicar alias)
    top = {}
    for kind, heading in (("furniture", "9403"), ("spirits", "2208")):
        ranked = sorted(
            ((src, values[src].get(heading, 0.0)) for src in values),
            key=lambda item: item[1], reverse=True,
        )
        top[kind] = [src for src, value in ranked[:6] if value > 0]
    unit_rows = []
    for src, codes in unit.items():
        for product, (value, weight) in codes.items():
            kind = "furniture" if product.startswith("9403") else "spirits"
            if src not in top[kind]:
                continue
            primary = src if src in reverse.get(src, []) else reverse.get(src, [None])[0]
            if primary is None:
                continue
            unit_rows.append({
                "iso3": primary,
                "year": BACI_YEAR,
                "kind": kind,
                "cmd": product,
                "value": "%.2f" % value,
                "netWgt": "%.6f" % weight,
            })
    unit_rows.sort(key=lambda r: (r["kind"], r["cmd"], r["iso3"]))
    tmp_unit = unit_path + ".part"
    with open(tmp_unit, "w", encoding="utf-8", newline="\n") as fh:
        writer = csv.DictWriter(
            fh, fieldnames=["iso3", "year", "kind", "cmd", "value", "netWgt"],
            lineterminator="\n")
        writer.writeheader()
        writer.writerows(unit_rows)
    os.replace(tmp_unit, unit_path)
    print("BACI: %d exportadores, %d linhas de split, %d linhas de valor unitario"
          % (len(values), len(out_rows), len(unit_rows)))


def ensure_trade(cache: str, game_ids: Sequence[str]) -> Tuple[Tuple[str, str], Tuple[str, str]]:
    exports_path = os.path.join(cache, COMTRADE_EXPORTS_NAME)
    unit_path = os.path.join(cache, COMTRADE_UNIT_NAME)
    baci_path, _baci_sha = fetch_baci(cache)
    if not (os.path.exists(exports_path) and os.path.exists(unit_path)):
        build_baci_trade(exports_path, unit_path, baci_path, game_ids)
    exports_sha = common.sha256_of(exports_path)
    unit_sha = common.sha256_of(unit_path)
    for name, digest, pin in (
        (COMTRADE_EXPORTS_NAME, exports_sha, pin_or_none(SHA_EXPORTS)),
        (COMTRADE_UNIT_NAME, unit_sha, pin_or_none(SHA_UNIT)),
    ):
        if pin and digest != pin:
            print("ERRO: %s diverge do pin\n  esperado %s\n  obtido   %s"
                  % (name, pin, digest), file=sys.stderr)
            raise SystemExit(3)
    return (exports_path, exports_sha), (unit_path, unit_sha)


def read_comtrade(path: str) -> Dict[str, dict]:
    out: Dict[str, dict] = {}
    with open(path, encoding="utf-8") as fh:
        for row in csv.DictReader(fh):
            iso = row["iso3"]
            entry = out.setdefault(iso, {"year": int(row["year"]), "value": {}})
            entry["value"][row["cmd"]] = float(row["value"])
    return out


def ct_value(entry: Optional[dict], codes: Sequence[str]) -> float:
    if not entry:
        return 0.0
    values = entry["value"]
    return sum(values.get(code, 0.0) for code in codes)


def furniture_composition(entry: Optional[dict]) -> Optional[Tuple[float, float]]:
    """(share C31, share C32) do proxy de exportacao C31_C32; None sem dado."""
    if not entry:
        return None
    denominator = ct_value(entry, HS_C31_C32)
    if denominator <= 0:
        return None
    furniture = ct_value(entry, ["9401", "9402", "9403"]) / denominator
    jewelry = ct_value(entry, ["7113", "7114", "7116"]) / denominator
    return round(furniture, 9), round(jewelry, 9)


def parse_wdi(path: str) -> Dict[str, Dict[int, float]]:
    with open(path, encoding="utf-8") as fh:
        payload = json.load(fh)
    rows = payload[1] if isinstance(payload, list) and len(payload) > 1 else []
    out: Dict[str, Dict[int, float]] = {}
    for row in rows:
        iso = (row.get("countryiso3code") or "").upper()
        value = row.get("value")
        if not iso or value is None:
            continue
        try:
            year = int(row["date"])
            number = float(value)
        except (TypeError, ValueError):
            continue
        if not (2015 <= year <= 2024) or number <= 0:
            continue
        out.setdefault(iso, {})[year] = number
    return out


def parse_stan(path: str) -> Dict[str, Dict[int, Dict[Tuple[str, str], float]]]:
    out: Dict[str, Dict[int, Dict[Tuple[str, str], float]]] = {}
    with open(path, encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            iso = (row.get("REF_AREA") or "").upper()
            act = row.get("ACTIVITY") or ""
            measure = row.get("MEASURE") or ""
            if not iso or act not in ISIC_CLASSES or measure not in ("B1G", "P1"):
                continue
            raw = (row.get("OBS_VALUE") or "").strip()
            if not raw:
                continue
            try:
                year = int(row["TIME_PERIOD"])
                value = float(raw)
            except (TypeError, ValueError):
                continue
            out.setdefault(iso, {}).setdefault(year, {})[(act, measure)] = value
    return out


def stan_latest(by_year: Dict[int, Dict[Tuple[str, str], float]]) -> Optional[int]:
    counts = {}
    for year, cells in by_year.items():
        counts[year] = sum(
            1 for (act, measure), value in cells.items()
            if measure == "B1G" and value and value > 0
        )
    if not counts:
        return None
    max_n = max(counts.values())
    candidates = [y for y, n in counts.items() if n >= max_n - 2 and n >= 8]
    return max(candidates) if candidates else None


def parse_wiod(path: str) -> Dict[str, Dict[str, Dict[str, float]]]:
    """{iso: {industria: {VA, GO}}} para 2014."""
    try:
        import openpyxl
    except ImportError:
        raise SystemExit("ERRO: openpyxl necessario para ler o WIOD SEA")
    wb = openpyxl.load_workbook(path, read_only=True)
    ws = wb["DATA"]
    rows = ws.iter_rows(values_only=True)
    header = next(rows)
    try:
        year_index = list(header).index(2014)
    except ValueError:
        raise SystemExit("ERRO: WIOD SEA sem coluna 2014 no cabecalho")
    out: Dict[str, Dict[str, Dict[str, float]]] = {}
    for row in rows:
        if not row or not row[0]:
            continue
        iso = str(row[0]).upper()
        variable = row[1]
        code = row[3]
        if variable not in ("VA", "GO") or code not in WIOD_INDUSTRIES:
            continue
        value = row[year_index]
        if value is None:
            continue
        try:
            number = float(value)
        except (TypeError, ValueError):
            continue
        out.setdefault(iso, {}).setdefault(code, {})[variable] = number
    return out


# ---------------------------------------------------------------------------
# mix ISIC
# ---------------------------------------------------------------------------

def full_vector(values: Dict[str, float]) -> Dict[str, float]:
    total = sum(v for v in values.values() if v and v > 0)
    if total <= 0:
        return {}
    return {key: value / total for key, value in values.items() if value and value > 0}


def renorm(vector: Dict[str, float]) -> Dict[str, float]:
    total = sum(vector.values())
    if total <= 0:
        return {}
    return {key: value / total for key, value in vector.items()}


def stan_vector(by_year: Dict[int, Dict[Tuple[str, str], float]],
                year: int) -> Dict[str, float]:
    cells = by_year.get(year) or {}
    values = {
        act: value for (act, measure), value in cells.items()
        if measure == "B1G" and value and value > 0
    }
    return full_vector(values)


def wiod_vector(entry: Dict[str, Dict[str, float]],
                subsplit_c1012: Dict[str, float],
                subsplit_c1315: Dict[str, float],
                comp: Optional[Tuple[float, float]]) -> Dict[str, float]:
    values = {code: entry.get(code, {}).get("VA", 0.0) for code in WIOD_INDUSTRIES}
    values = {code: value for code, value in values.items() if value > 0}
    if not values:
        return {}
    total = sum(values.values())
    vector: Dict[str, float] = {}
    for code, value in values.items():
        share = value / total
        if code == "C10-C12":
            for cls, ratio in subsplit_c1012.items():
                vector[cls] = vector.get(cls, 0.0) + share * ratio
        elif code == "C13-C15":
            for cls, ratio in subsplit_c1315.items():
                vector[cls] = vector.get(cls, 0.0) + share * ratio
        elif code == "C31_C32":
            if comp is not None and comp[0] is not None and comp[1] is not None:
                vector["C31"] = vector.get("C31", 0.0) + share * comp[0]
                vector["C32"] = vector.get("C32", 0.0) + share * comp[1]
                rest = max(0.0, 1.0 - comp[0] - comp[1])
                vector["OTHER_C31_C32"] = vector.get("OTHER_C31_C32", 0.0) + share * rest
            else:
                vector["OTHER_C31_C32"] = vector.get("OTHER_C31_C32", 0.0) + share
        else:
            vector[code] = vector.get(code, 0.0) + share
    return renorm(vector)


def median_vector(vectors: Sequence[Dict[str, float]]) -> Dict[str, float]:
    if not vectors:
        return {}
    out: Dict[str, float] = {}
    for cls in VECTOR_KEYS:
        value, _n = median([v.get(cls) for v in vectors])
        if value is not None:
            out[cls] = value
    return renorm(out)


def group_median_vector(vectors: Sequence[Dict[str, float]],
                        groups: Sequence[str]) -> Dict[str, float]:
    return median_vector(vectors)


def split_combined(vectors: Sequence[Dict[str, float]],
                   classes: Sequence[str]) -> Dict[str, float]:
    """Mediana das shares relativas dentro de um grupo de classes (ex. C10-C12)."""
    ratios = []
    for vector in vectors:
        mass = sum(vector.get(cls, 0.0) for cls in classes)
        if mass <= 0:
            continue
        ratios.append({cls: vector.get(cls, 0.0) / mass for cls in classes})
    if not ratios:
        return {}
    out = {}
    for cls in classes:
        value, _n = median([r[cls] for r in ratios])
        if value is not None:
            out[cls] = value
    total = sum(out.values())
    if total <= 0:
        return {}
    return {cls: value / total for cls, value in out.items()}


# ---------------------------------------------------------------------------
# dentro da classe (split HS)
# ---------------------------------------------------------------------------

def within_observed(cat: dict, entry: Optional[dict],
                    above: Dict[str, float]) -> Optional[float]:
    """Share da categoria dentro da classe ISIC, pelas exportacoes HS."""
    if not entry:
        return None
    denominator_codes = cat["denominator"]
    if denominator_codes is None:
        return 1.0
    denominator = ct_value(entry, denominator_codes)
    if denominator <= 0:
        return None
    mapped = ct_value(entry, cat["hs"])
    if cat["id"] in ("furniture", "luxury_furniture"):
        furn = ct_value(entry, ["9401", "9402", "9403"])
        above_share = above.get("furniture", 0.0)
        if cat["id"] == "furniture":
            return (furn - ct_value(entry, ["9403"]) * above_share) / denominator
        return ct_value(entry, ["9403"]) * above_share / denominator
    if cat["id"] in ("alcohol", "premium_spirits"):
        spirits = ct_value(entry, ["2208"])
        above_share = above.get("spirits", 0.0)
        if cat["id"] == "alcohol":
            base = ct_value(entry, ["2203", "2204", "2205", "2206"])
            return (base + spirits * (1.0 - above_share)) / denominator
        return spirits * above_share / denominator
    return mapped / denominator


def normalize_within(shares: Dict[str, Optional[float]]) -> Dict[str, Optional[float]]:
    """Mantem as shares como vieram; se a soma por classe passar de 1, renormaliza."""
    for cls in ISIC_CLASSES:
        ids = [c["id"] for c in CATEGORIES if c["class"] == cls]
        total = sum(shares.get(cid) or 0.0 for cid in ids)
        if total > 1.0 + 1e-9 and total > 0:
            for cid in ids:
                if shares.get(cid) is not None:
                    shares[cid] = shares[cid] / total
    return shares


# ---------------------------------------------------------------------------
# build
# ---------------------------------------------------------------------------

def build_payload(cache: str) -> dict:
    game = nation_codes.game_nations()
    game_ids = [n["id"] for n in game]
    income = load_income_groups()
    populations = pop_by_nation()

    wdi_path, wdi_sha = fetch_wdi(cache)
    stan_path, stan_sha = fetch_stan(cache, game_ids)
    wiod_path, wiod_sha = fetch_wiod(cache)
    baci_path, baci_sha = fetch_baci(cache)

    (exports_path, exports_sha), (unit_path, unit_sha) = ensure_trade(cache, game_ids)

    wdi_year = parse_wdi(wdi_path)
    wdi = {
        iso: (max(years), years[max(years)])
        for iso, years in wdi_year.items() if years
    }
    stan = parse_stan(stan_path)
    wiod = parse_wiod(wiod_path)
    ct = read_comtrade(exports_path)

    if len(wdi) < 100:
        raise SystemExit("ERRO: WDI com apenas %d paises; fonte invalida" % len(wdi))
    if not stan:
        raise SystemExit("ERRO: STAN vazio; fonte invalida")
    if not wiod:
        raise SystemExit("ERRO: WIOD vazio; fonte invalida")
    if not ct:
        raise SystemExit(
            "ERRO: BACI sem nenhuma nacao; rode --fetch-only novamente "
            "(nada foi preenchido com proxy silencioso)"
        )
    total_8806 = sum(ct_value(entry, ["8806"]) for entry in ct.values())
    total_88 = sum(ct_value(entry, ["88"]) for entry in ct.values())
    drone_share = (total_8806 / total_88) if total_88 > 0 else None

    # unit values: recomputa do CSV coletado (p90 global de US$/kg)
    unit_payload = unit_metadata(unit_path)
    above = {
        "furniture": float(unit_payload["furniture"]["above_share"]),
        "spirits": float(unit_payload["spirits"]["above_share"]),
    }

    # ------------------------------------------------------------------
    # 1) nivel (MVA US$) por nacao
    # ------------------------------------------------------------------
    levels: Dict[str, dict] = {}
    level_observed: List[Tuple[str, float, int]] = []
    for iso in game_ids:
        spec = nation_codes.resolve(iso)
        source_code = str(spec["source_code"])
        found = wdi.get(source_code)
        if found:
            levels[iso] = {
                "usd": found[1], "year": found[0], "method": "wdi",
                "source_code": source_code, "flags": [],
            }
            level_observed.append((iso, found[1], found[0]))
        else:
            levels[iso] = {
                "usd": None, "year": None, "method": "pending",
                "source_code": source_code, "flags": ["level_proxy"],
            }

    observed_by_group: Dict[str, List[float]] = {}
    for iso, value, _year in level_observed:
        pop = populations.get(iso) or 0
        if pop <= 0:
            continue
        observed_by_group.setdefault(income.get(iso, "INX"), []).append(value / pop)
    global_per_capita, _n = median([v for values in observed_by_group.values()
                                    for v in values])
    level_group_median: Dict[str, Tuple[float, int]] = {}
    for group in GROUPS:
        med, count = median(observed_by_group.get(group, []))
        if med is None or count < PROXY_MIN_GROUP_N:
            med, count = global_per_capita, sum(len(v) for v in observed_by_group.values())
        level_group_median[group] = (med, count)

    for iso in game_ids:
        entry = levels[iso]
        if entry["usd"] is not None:
            spec = nation_codes.resolve(iso)
            if spec["method"] == "proxy_parent" and spec.get("parent_share"):
                entry["usd"] = entry["usd"] * float(spec["parent_share"])
                entry["flags"].append("parent_share_level")
            continue
        group = income.get(iso, "INX")
        per_capita, count = level_group_median[group]
        pop = populations.get(iso) or 0
        entry["usd"] = (per_capita or 0.0) * pop
        entry["method"] = "group_median_mva_per_capita"
        entry["group_n"] = count
        entry["flags"].append("level_proxy")

    # ------------------------------------------------------------------
    # 2) sub-splits de classes combinadas (C10-C12, C13-C15) via STAN
    # ------------------------------------------------------------------
    stan_latest_year: Dict[str, int] = {}
    stan_vectors: Dict[str, Dict[str, float]] = {}
    for iso, by_year in stan.items():
        year = stan_latest(by_year)
        if year is None:
            continue
        vector = stan_vector(by_year, year)
        if vector:
            stan_latest_year[iso] = year
            stan_vectors[iso] = vector

    subsplit_c1012 = split_combined(list(stan_vectors.values()),
                                    ["C10", "C11", "C12"])
    subsplit_c1315 = split_combined(list(stan_vectors.values()),
                                    ["C13", "C14", "C15"])

    # composicao C31/C32 por nacao (para WIOD) e mediana global de fallback
    comp_by_nation: Dict[str, Tuple[float, float]] = {}
    for iso, entry in ct.items():
        comp = furniture_composition(entry)
        if comp is not None:
            comp_by_nation[iso] = comp
    med_c31, _n31 = median([v[0] for v in comp_by_nation.values()])
    med_c32, _n32 = median([v[1] for v in comp_by_nation.values()])
    default_comp = (
        round(med_c31, 9) if med_c31 is not None else None,
        round(med_c32, 9) if med_c32 is not None else None,
    )

    # ------------------------------------------------------------------
    # 3) vetor de classes por nacao (STAN > WIOD > mediana de grupo)
    # ------------------------------------------------------------------
    mix_by_nation: Dict[str, dict] = {}
    observed_vectors: Dict[str, Dict[str, float]] = {}
    for iso in game_ids:
        if iso in stan_vectors:
            published = stan_vectors[iso]
            missing = [c for c in ISIC_CLASSES if c not in published]
            add: Dict[str, float] = {}
            gapfill_source = None
            if missing:
                if iso in wiod and wiod[iso]:
                    gap = wiod_vector(
                        wiod[iso], subsplit_c1012, subsplit_c1315,
                        comp_by_nation.get(iso) or default_comp,
                    )
                    gap_pub = sum(gap.get(c, 0.0) for c in published)
                    if gap_pub > 0:
                        for c in missing:
                            add[c] = gap.get(c, 0.0) / gap_pub
                        gapfill_source = "wiod"
                if not add and missing:
                    gapfill_source = "group_median_pending"
            vector = {c: v for c, v in published.items()}
            if add:
                mass = sum(add.values())
                base = {c: v / (1.0 + mass) for c, v in vector.items()}
                for c, value in add.items():
                    base[c] = base.get(c, 0.0) + value / (1.0 + mass)
                vector = base
            mix_by_nation[iso] = {
                "source": "stan", "year": stan_latest_year[iso],
                "shares": renorm(vector), "gapfill": missing,
                "gapfill_source": gapfill_source, "flags": [],
            }
            observed_vectors[iso] = mix_by_nation[iso]["shares"]
        elif iso in wiod and wiod[iso]:
            vector = wiod_vector(
                wiod[iso], subsplit_c1012, subsplit_c1315,
                comp_by_nation.get(iso) or default_comp,
            )
            mix_by_nation[iso] = {
                "source": "wiod", "year": 2014,
                "shares": renorm(vector), "gapfill": [],
                "gapfill_source": None,
                "flags": ["wiod_2014", "combined_classes_split"],
            }
            observed_vectors[iso] = mix_by_nation[iso]["shares"]

    # medianas de grupo (inclui nacoes proxy ainda sem vetor)
    group_vectors: Dict[str, Dict[str, float]] = {}
    group_n_by_group: Dict[str, int] = {}
    global_vector = median_vector(list(observed_vectors.values()))
    for group in GROUPS:
        members = [v for iso, v in observed_vectors.items()
                   if income.get(iso, "INX") == group]
        if len(members) >= PROXY_MIN_GROUP_N:
            group_vectors[group] = median_vector(members)
            group_n_by_group[group] = len(members)

    for iso in game_ids:
        if iso in mix_by_nation:
            entry = mix_by_nation[iso]
            if entry.get("gapfill_source") == "group_median_pending":
                # gapfill pelas medianas do grupo (C31/C32 e classes suprimidas)
                group = income.get(iso, "INX")
                base = group_vectors.get(group) or global_vector
                published = {c: v for c, v in entry["shares"].items()}
                missing = entry["gapfill"]
                pub_total = sum(base.get(c, 0.0) for c in published)
                add = {}
                if pub_total > 0:
                    for c in missing:
                        add[c] = base.get(c, 0.0) / pub_total
                mass = sum(add.values())
                scaled = {c: v / (1.0 + mass) for c, v in published.items()}
                for c, value in add.items():
                    scaled[c] = scaled.get(c, 0.0) + value / (1.0 + mass)
                entry["shares"] = renorm(scaled)
                entry["gapfill_source"] = "group_median"
                entry["flags"].append("mix_gapfill_proxy")
                entry["group_n"] = group_n_by_group.get(
                    group, len(observed_vectors))
            continue
        group = income.get(iso, "INX")
        base = group_vectors.get(group) or global_vector
        method = "group_median" if group in group_vectors else "global_median"
        mix_by_nation[iso] = {
            "source": method, "year": None, "shares": dict(base),
            "gapfill": [], "gapfill_source": None,
            "group_n": group_n_by_group.get(group, len(observed_vectors)),
            "flags": ["mix_proxy", "mix_%s" % method],
        }

    # ------------------------------------------------------------------
    # 4) razao output/VA por nacao
    # ------------------------------------------------------------------
    ova_observed: Dict[str, Tuple[float, int, str]] = {}
    for iso in game_ids:
        if iso in stan_vectors:
            year = stan_latest_year[iso]
            cells = stan[iso].get(year) or {}
            b1g = sum(v for (a, m), v in cells.items()
                      if m == "B1G" and a in ISIC_CLASSES and v and v > 0)
            p1 = sum(v for (a, m), v in cells.items()
                     if m == "P1" and a in ISIC_CLASSES and v and v > 0)
            if b1g > 0 and p1 > 0:
                ratio = p1 / b1g
                if 1.0 <= ratio <= 8.0:
                    ova_observed[iso] = (ratio, count_stan_classes(cells), "stan")
        elif iso in wiod and wiod[iso]:
            go = sum(wiod[iso].get(code, {}).get("GO", 0.0)
                     for code in WIOD_INDUSTRIES)
            va = sum(wiod[iso].get(code, {}).get("VA", 0.0)
                     for code in WIOD_INDUSTRIES)
            if go > 0 and va > 0:
                ratio = go / va
                if 1.0 <= ratio <= 8.0:
                    ova_observed[iso] = (ratio, len(WIOD_INDUSTRIES), "wiod")

    ova_group: Dict[str, Tuple[float, int]] = {}
    global_ova, _n = median([v[0] for v in ova_observed.values()])
    for group in GROUPS:
        vals = [v[0] for iso, v in ova_observed.items()
                if income.get(iso, "INX") == group]
        med, count = median(vals)
        if med is None or count < PROXY_MIN_GROUP_N:
            med, count = global_ova, len(ova_observed)
        ova_group[group] = (med, count)

    ova_by_nation: Dict[str, dict] = {}
    for iso in game_ids:
        if iso in ova_observed:
            ratio, _n, method = ova_observed[iso]
            ova_by_nation[iso] = {
                "ratio": ratio, "method": method,
                "year": stan_latest_year.get(iso, 2014 if iso in wiod else None),
                "flags": [],
            }
        else:
            group = income.get(iso, "INX")
            ratio, count = ova_group[group]
            ova_by_nation[iso] = {
                "ratio": ratio, "method": "group_median", "year": None,
                "group_n": count, "flags": ["output_va_proxy"],
            }

    # ------------------------------------------------------------------
    # 5) split intra-classe por nacao
    # ------------------------------------------------------------------
    within_by_nation: Dict[str, Dict[str, Optional[float]]] = {}
    for iso in game_ids:
        entry = ct.get(iso)
        shares = {}
        for cat in CATEGORIES:
            shares[cat["id"]] = within_observed(cat, entry, above)
        within_by_nation[iso] = normalize_within(shares)

    # medianas de grupo/global das shares dentro da classe
    within_group: Dict[str, Dict[str, float]] = {}
    within_global: Dict[str, float] = {}
    for group in GROUPS:
        members = [within_by_nation[iso] for iso in game_ids
                   if income.get(iso, "INX") == group
                   and any(v is not None for v in within_by_nation[iso].values())]
        within_group[group] = {}
        for cat in CATEGORIES:
            med, count = median([m.get(cat["id"]) for m in members])
            if med is not None and count >= PROXY_MIN_GROUP_N:
                within_group[group][cat["id"]] = med
    for cat in CATEGORIES:
        med, _count = median([within_by_nation[iso].get(cat["id"])
                              for iso in game_ids])
        if med is not None:
            within_global[cat["id"]] = med

    def within_for(iso: str, cat: dict) -> Tuple[Optional[float], str, int]:
        value = within_by_nation[iso].get(cat["id"])
        if value is not None:
            return value, "baci", 0
        group = income.get(iso, "INX")
        if cat["id"] in within_group.get(group, {}):
            return within_group[group][cat["id"]], "group_median", len(
                [1 for i in game_ids if income.get(i, "INX") == group
                 and within_by_nation[i].get(cat["id"]) is not None])
        if cat["id"] in within_global:
            return within_global[cat["id"]], "global_median", len(
                [1 for i in game_ids
                 if within_by_nation[i].get(cat["id"]) is not None])
        return None, "no_data", 0

    # ------------------------------------------------------------------
    # 6) monta categorias
    # ------------------------------------------------------------------
    drone_exporters = sum(
        1 for iso in game_ids if ct_value(ct.get(iso), ["8806"]) > 0
    )
    goods: Dict[str, dict] = {}
    for cat in CATEGORIES:
        nations_block: Dict[str, dict] = {}
        values = []
        for iso in game_ids:
            level = levels[iso]
            mix = mix_by_nation[iso]
            ova = ova_by_nation[iso]
            class_share = mix["shares"].get(cat["class"], 0.0)
            class_va = level["usd"] * class_share
            if cat["id"] == "drone" and drone_share is not None:
                within = drone_share
                split_method = "global_ratio"
                split_n = len(ct)
            else:
                within, split_method, split_n = within_for(iso, cat)
            if within is None:
                within = 0.0
            va = class_va * within
            value = va * (ova["ratio"] or 0.0)
            flags = []
            if level["method"] != "wdi":
                flags.append("level_proxy")
            if mix["source"] in ("group_median", "global_median"):
                flags.append("mix_proxy")
            if "mix_gapfill_proxy" in mix.get("flags", []):
                flags.append("mix_gapfill_proxy")
            if split_method != "baci":
                flags.append("split_%s" % split_method)
            if cat["id"] in FORCED_PROXY:
                flags.append("unit_value_p90" if cat.get("unit_value") else "proxy_declared")
            if cat.get("denominator"):
                flags.append("class_hs_proxy")

            status = "ok"
            if cat["id"] in FORCED_PROXY:
                status = "proxy"
            elif (level["method"] != "wdi"
                  or mix["source"] in ("group_median", "global_median")
                  or "mix_gapfill_proxy" in mix.get("flags", [])
                  or split_method not in ("baci",)):
                status = "proxy"
            else:
                years = [y for y in (level.get("year"), mix.get("year")) if y]
                year = min(years) if years else None
                if year is None:
                    status = "proxy"
                elif year >= OK_MIN_YEAR:
                    status = "ok"
                elif year >= STALE_MIN_YEAR:
                    status = "stale"
                else:
                    status = "proxy"
            year = None
            if status in ("ok", "stale"):
                years = [y for y in (level.get("year"), mix.get("year")) if y]
                year = min(years) if years else None

            group_n = None
            if status == "proxy":
                candidates = []
                if level.get("group_n"):
                    candidates.append(level["group_n"])
                if mix.get("group_n"):
                    candidates.append(mix["group_n"])
                if split_n:
                    candidates.append(split_n)
                if ova.get("group_n"):
                    candidates.append(ova["group_n"])
                group_n = max(candidates) if candidates else None
            if cat["id"] in ("luxury_furniture", "premium_spirits"):
                group_n = unit_payload[cat["unit_value"]]["n_lines"]
            elif cat["id"] == "drone":
                group_n = drone_exporters or None
            # exportacao e share exportavel
            exports = ct_value(ct.get(iso), cat["hs"])
            if cat["id"] in ("furniture", "luxury_furniture"):
                furn = ct_value(ct.get(iso), ["9401", "9402", "9403"])
                if cat["id"] == "furniture":
                    exports = furn - ct_value(ct.get(iso), ["9403"]) * above["furniture"]
                else:
                    exports = ct_value(ct.get(iso), ["9403"]) * above["furniture"]
            if cat["id"] in ("alcohol", "premium_spirits"):
                if cat["id"] == "alcohol":
                    exports = (ct_value(ct.get(iso), ["2203", "2204", "2205", "2206"])
                               + ct_value(ct.get(iso), ["2208"]) * (1 - above["spirits"]))
                else:
                    exports = ct_value(ct.get(iso), ["2208"]) * above["spirits"]
            export_share = None
            export_share_raw = None
            export_status = "no_data"
            export_base = value
            export_base_method = "current_value"
            if iso in ct:
                year_ct = ct[iso]["year"]
                export_status = ("ok" if year_ct >= OK_MIN_YEAR
                                 else "stale" if year_ct >= STALE_MIN_YEAR
                                 else "no_data")
                if level["method"] == "wdi":
                    source = str(level.get("source_code") or "")
                    base_level = wdi_year.get(source, {}).get(year_ct)
                    if base_level and level.get("usd"):
                        export_base = value * (base_level / level["usd"])
                        export_base_method = "wdi_level_%d" % year_ct
                if export_base > 0:
                    export_share_raw = exports / export_base
                    export_share = min(1.0, export_share_raw)
                    if export_share_raw > 1.0 + 1e-9:
                        flags.append("export_share_capped")
                elif exports > 0:
                    flags.append("exports_without_production")

            nations_block[iso] = {
                "value_usd": roundv(value, 2),
                "va_usd": roundv(va, 2),
                "share": 0.0,  # preenchido abaixo
                "class_share_of_manufacturing": roundv(class_share, 9),
                "within_class": roundv(within, 9),
                "status": status,
                "proxy_reason": (
                    "unit_value_p90_global"
                    if cat["id"] in ("luxury_furniture", "premium_spirits")
                    else "hs_8806_subset_of_C30" if cat["id"] == "drone"
                    else None
                ),
                "method": {
                    "level": level["method"],
                    "mix": mix["source"],
                    "split": split_method,
                    "output_va": ova["method"],
                },
                "group_n": group_n,
                "year": year,
                "export_usd": roundv(exports, 2) if iso in ct else None,
                "export_base_value_usd": roundv(export_base, 2) if iso in ct else None,
                "export_base_method": export_base_method if iso in ct else None,
                "export_share": roundv(export_share, 6),
                "export_share_raw": roundv(export_share_raw, 6),
                "export_status": export_status,
                "flags": flags,
            }
            values.append((iso, value))

        world_value = sum(v for _iso, v in values)
        world_va = sum(nations_block[iso]["va_usd"] for iso, _v in values)
        if world_value > 0:
            for iso, value in values:
                nations_block[iso]["share"] = roundv(value / world_value, 9)
        good = {
            "isic": cat["isic"],
            "class": cat["class"],
            "hs": cat["hs"],
            "hs_denominator": cat["denominator"],
            "year": None,
            "status": None,
            "status_counts": {},
            "world_value_usd": roundv(world_value, 2),
            "world_va_usd": roundv(world_va, 2),
            "world_export_usd": roundv(sum(
                nations_block[iso]["export_usd"] or 0.0 for iso, _v in values), 2),
            "nations": nations_block,
        }
        if cat.get("unit_value"):
            good["unit_value_split"] = {
                "method": "unit_value_p90_global",
                "scope": unit_payload["scope"],
                "kind": cat["unit_value"],
                "p90_usd_per_kg": unit_payload[cat["unit_value"]]["p90_usd_per_kg"],
                "above_share": unit_payload[cat["unit_value"]]["above_share"],
                "note": "premium = linhas HS6 de %s com valor unitario >= p90 (proxy declarado)"
                        % ("9403" if cat["unit_value"] == "furniture" else "2208"),
            }
        counts = {}
        for record in nations_block.values():
            counts[record["status"]] = counts.get(record["status"], 0) + 1
        good["status_counts"] = counts
        good["status"] = max(counts, key=counts.get) if counts else "no_data"
        years = [record["year"] for record in nations_block.values()
                 if record["year"]]
        if years:
            good["year"] = statistics.mode(years) if years else None
        goods[cat["id"]] = good

    return {
        "game_ids": game_ids,
        "income": income,
        "levels": levels,
        "mix": mix_by_nation,
        "ova": ova_by_nation,
        "goods": goods,
        "unit_payload": unit_payload,
        "sources": {
            "wdi": (wdi_path, wdi_sha),
            "stan": (stan_path, stan_sha),
            "wiod": (wiod_path, wiod_sha),
            "baci": (baci_path, baci_sha),
            "exports": (exports_path, exports_sha),
            "unit": (unit_path, unit_sha),
        },
        "above": above,
        "wdi": wdi,
        "wdi_year": wdi_year,
    }


def count_stan_classes(cells: Dict[Tuple[str, str], float]) -> int:
    return sum(1 for (a, m), v in cells.items()
               if m == "B1G" and a in ISIC_CLASSES and v and v > 0)


def unit_metadata(path: str) -> dict:
    """Apenda o bloco de metadados ao CSV de valor unitario (linha `#meta`)."""
    # O CSV nao guarda o p90; ele e' recalculado do proprio CSV no build.
    with open(path, encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    out = {"method": "unit_value_p90_global", "scope": "top6_exporters"}
    for kind in UNIT_LINES:
        pooled = {}
        for row in rows:
            if row["kind"] != kind:
                continue
            agg = pooled.setdefault(row["cmd"], [0.0, 0.0])
            agg[0] += float(row["value"])
            agg[1] += float(row["netWgt"])
        units = {cmd: v / w for cmd, (v, w) in pooled.items() if w > 0}
        cut = pct90(list(units.values()))
        if cut is None or len(units) < 4:
            raise SystemExit("ERRO: p90 indisponivel para %s" % kind)
        total = sum(v for v, _w in pooled.values())
        above = sum(pooled[cmd][0] for cmd in pooled if units.get(cmd, 0.0) >= cut)
        out[kind] = {
            "p90_usd_per_kg": round(cut, 6),
            "above_share": above / total if total > 0 else None,
            "n_lines": len(units),
        }
    return out


def payload_json(built: dict) -> dict:
    game_ids = built["game_ids"]
    income = built["income"]
    goods = built["goods"]
    levels = built["levels"]
    mix = built["mix"]

    # cobertura por categoria/grupo e top-5
    by_category = {}
    by_group = {group: {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
                for group in GROUPS}
    by_group_category = {}
    top5 = {}
    for cat in CATEGORIES:
        record = goods[cat["id"]]
        counts = {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
        for iso, entry in record["nations"].items():
            counts[entry["status"]] = counts.get(entry["status"], 0) + 1
            group = income.get(iso, "INX")
            by_group[group][entry["status"]] += 1
            by_group_category.setdefault(group, {}).setdefault(
                cat["id"], {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
            )[entry["status"]] += 1
        by_category[cat["id"]] = {
            **counts,
            "world_value_usd": record["world_value_usd"],
        }
        ranked = sorted(record["nations"].items(),
                        key=lambda item: item[1]["value_usd"], reverse=True)
        top5[cat["id"]] = [
            {"nation": iso, "value_usd": entry["value_usd"],
             "share": entry["share"], "status": entry["status"]}
            for iso, entry in ranked[:5]
        ]

    # status geral por nacao (nivel+mix, sem os proxies declarados de categoria)
    nations_block = {}
    nation_status = {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
    for iso in game_ids:
        level = levels[iso]
        entry_mix = mix[iso]
        if level["method"] != "wdi" or entry_mix["source"] in ("group_median", "global_median"):
            status = "proxy"
        elif "mix_gapfill_proxy" in entry_mix.get("flags", []):
            status = "proxy"
        else:
            years = [y for y in (level.get("year"), entry_mix.get("year")) if y]
            year = min(years) if years else None
            if year is None:
                status = "proxy"
            elif year >= OK_MIN_YEAR:
                status = "ok"
            elif year >= STALE_MIN_YEAR:
                status = "stale"
            else:
                status = "proxy"
        nation_status[status] += 1
        nations_block[iso] = {
            "status": status,
            "group": income.get(iso, "INX"),
            "source_code": level.get("source_code"),
            "level_usd": roundv(level["usd"], 2),
            "level_year": level.get("year"),
            "level_method": level["method"],
            "level_group_n": level.get("group_n"),
            "mix_source": entry_mix["source"],
            "mix_year": entry_mix.get("year"),
            "mix_gapfill": entry_mix.get("gapfill") or [],
            "output_va": roundv(built["ova"][iso].get("ratio"), 6),
            "export_year": built["exports_year"].get(iso),
            "flags": sorted(set(level.get("flags", []) + entry_mix.get("flags", []))),
        }

    # anchor check: soma das 16 x MVA mundial do WDI
    world_level = sum(levels[iso]["usd"] or 0.0 for iso in game_ids)
    world_va = sum(goods[cat["id"]]["world_va_usd"] for cat in CATEGORIES)
    world_output = sum(goods[cat["id"]]["world_value_usd"] for cat in CATEGORIES)
    world_mva_wdi = sum(levels[iso]["usd"] or 0.0 for iso in game_ids
                        if levels[iso]["method"] == "wdi")

    sources = []
    for key, sid, role, publisher, url, vintage in (
        ("wdi", "wdi_manufacturing_value_added", "nivel: MVA por pais (US$ correntes)",
         "World Bank - World Development Indicators (NV.IND.MANF.CD)", WDI_URL, "2015-2024"),
        ("stan", "oecd_stan_2025", "mix: VA/output por ISIC Rev.4 (B1G/P1)",
         "OECD STAN 2025 edition (OECD.STI.PIE:DSD_STAN@DF_STAN_2025)", stan_url(game_ids), "2015-2024"),
        ("wiod", "wiod_sea_2016", "gapfill C31/C32 e mix alternativo (VA/GO por ISIC)",
         "WIOD 2016 release - Socio Economic Accounts (DOI 10.34894/PJ2M1C)", WIOD_URL, "2000-2014"),
        ("baci", "baci_hs22_2022",
         "split intra-classe e share exportavel (exportacoes HS6 por exportador; base UN Comtrade)",
         BACI_PUBLISHER, BACI_URL, "2022"),
        ("exports", "baci_goods_exports",
         "derivado: exportacao por exportador x cmd (split intra-classe e share exportavel)",
         "OpenGS data_pipeline (derivado de CEPII BACI HS22 2022)", BACI_URL, "2022"),
        ("unit", "baci_unit_values",
         "derivado: linhas HS6 de 9403/2208 dos top-6 exportadores (p90)",
         "OpenGS data_pipeline (derivado de CEPII BACI HS22 2022)", BACI_URL, "2022"),
    ):
        path, sha = built["sources"][key]
        sources.append(dict(
            common.source_entry(sid, os.path.basename(path), publisher, url,
                                RETRIEVED, path, sha),
            role=role,
            vintage=vintage,
        ))
        if key == "stan":
            sources[-1]["query"] = STAN_QUERY.format(areas="<179 ids do jogo>",
                                                     acts=STAN_ACTS)
        if key in ("exports", "unit"):
            sources[-1]["derived"] = True
            sources[-1]["upstream"] = "baci_hs22_2022"

    coverage = {
        "nations_total": len(game_ids),
        "nations_with_data": len(nations_block),
        "nations_no_data": 0,
        "nations_usable": nation_status.get("ok", 0) + nation_status.get("stale", 0),
        "by_status": nation_status,
        "by_method": {
            "level": _count_method(levels, "method"),
            "mix": _count_method(mix, "source"),
        },
        "by_category": by_category,
        "by_group": by_group,
        "by_group_category": by_group_category,
        "top5_by_category": top5,
        "no_data": [],
    }

    payload = {
        "version": 1,
        "dataset": "goods_production_2026",
        "source": (
            "WDI NV.IND.MANF.CD (nivel) + OECD STAN 2025 (mix ISIC Rev.4) + "
            "WIOD SEA 2016 (gapfill/mix 2014) + CEPII BACI HS22 V202401b "
            "(exportacoes 2022, base UN Comtrade: split HS e share exportavel); "
            "UNIDO INDSTAT4 nao usada (licenca fechada)"
        ),
        "url": "https://data.worldbank.org/indicator/NV.IND.MANF.CD",
        "retrieved": RETRIEVED,
        "units": {
            "value_usd": "valor bruto da producao atribuido a categoria (US$ correntes)",
            "va_usd": "valor adicionado atribuido a categoria (US$ correntes)",
            "share": "value_usd / world_value_usd da categoria (0..1, soma 1)",
            "export_share": (
                "exportacao FOB da categoria (BACI 2022) / valor de producao no "
                "ano da exportacao (0..1, teto 1)"
            ),
            "export_base_value_usd": (
                "valor de producao do ano da exportacao (nivel WDI do mesmo ano x "
                "mix x split x output/VA); igual a value_usd quando nao ha WDI no ano"
            ),
            "export_share_raw": "razao crua antes do teto (pode passar de 1)",
            "within_class": "exportacao do HS mapeado / proxy HS da classe ISIC",
            "year": "ano efetivo (min entre nivel e mix) quando ok/stale",
        },
        "selection": {
            "categories": CATEGORY_IDS,
            "isic_map": {
                cat["id"]: {
                    "isic": cat["isic"],
                    "class": cat["class"],
                    "hs": cat["hs"],
                    "class_hs_denominator": cat["denominator"],
                }
                for cat in CATEGORIES
            },
            "level_rule": (
                "WDI NV.IND.MANF.CD, ano mais recente 2015-2024; ausente -> "
                "mediana do grupo de renda de MVA per capita x populacao do jogo"
            ),
            "mix_rule": (
                "STAN 2025 (B1G, ultimo ano com >= 8 classes) > WIOD SEA 2014 "
                "> mediana do grupo de renda (ou global); classes combinadas e "
                "C31/C32 sao abertas com medianas do STAN e BACI"
            ),
            "split_rule": (
                "exportacao nacional do HS mapeado (BACI 2022) / proxy HS da "
                "classe; sem dado nacional -> mediana do grupo -> mediana global"
            ),
            "export_share_rule": (
                "exportacao FOB da categoria (BACI 2022) / valor de producao do "
                "ano da exportacao; teto 1 com export_share_raw e flag "
                "export_share_capped"
            ),
            "output_va_rule": (
                "P1/B1G (STAN) ou GO/VA (WIOD), aceito em [1,8]; fora disso "
                "ou ausente -> mediana do grupo de renda"
            ),
            "status_rule": {
                "ok": "ano efetivo >= 2023 e nenhum componente proxy",
                "stale": "ano efetivo 2000-2022 (WIOD 2014 entra aqui) e nenhum proxy",
                "proxy": "nivel/mix/split por mediana de grupo ou proxy declarado "
                         "(luxury_furniture, premium_spirits, drone)",
                "no_data": "sem grupo de renda nem mediana global (nao ocorre nesta leva)",
            },
            "assumptions": [
                "A-17-1: dentro da categoria o bem e' homogeneo; share de valor = share de quantidade",
                "A-17-2: 'iconica' e' planta de pais produtor top, nunca empresa real",
            ],
        },
        "sources": sources,
        "income_reference": {
            "file": "labor_market_2026.json",
            "field": "income_group_by_nation",
            "note": "mesma classificacao do Banco Mundial usada em D3; nenhuma segunda tabela",
        },
        "income_group_by_nation": {iso: income.get(iso, "INX") for iso in game_ids},
        "coverage": coverage,
        "anchor_check": {
            "rule": "apenas relatorio: nunca sobrescreve o WDI nem o arquivo",
            "world_mva_usd_wdi": roundv(world_mva_wdi, 2),
            "world_mva_usd_including_proxy": roundv(world_level, 2),
            "world_va_usd_mapped": roundv(world_va, 2),
            "world_output_usd": roundv(world_output, 2),
            "mapped_va_share_of_mva": roundv(world_va / world_level, 6) if world_level else None,
            "implied_output_over_va": roundv(world_output / world_va, 6) if world_va else None,
        },
        "unit_value_split": {
            "method": "unit_value_p90_global",
            "scope": built["unit_payload"]["scope"],
            "furniture": built["unit_payload"]["furniture"],
            "spirits": built["unit_payload"]["spirits"],
            "note": (
                "p90 por kg nas linhas HS6 de 9403/2208 dos top-6 exportadores; "
                "linhas de partes (ex. 940399) podem distorcer o corte"
            ),
        },
        "verification": [
            "UN Comtrade API publica (preview, sem chave) devolveu 429 de forma "
            "persistente na rede do agente; troca declarada para CEPII BACI HS22 "
            "V202401b (base UN Comtrade). BACI 2022 e' o vintage mais novo do "
            "release: split/exportavel saem stale, nunca ok.",
            "BACI HS22 agrega 2710.12 em 271000: gasoline recebe o heading 2710 "
            "inteiro (C19); overstatement declarado, a confirmar com Comtrade 6-digit.",
            "drone usa o ratio global 8806/(chapter 88) sobre C30: C30 inclui "
            "navios/trens, entao o ratio nacional inflaria paises estaleiros; proxy declarado.",
            "UNIDO INDSTAT4 (canonica do pedido) nao e' open license: nao baixada "
            "nem redistribuida; o caminho aberto WDI+STAN+WIOD+BACI cobre o contrato.",
            "OECD STAN 2025 nao publica C31/C32: gapfill pelo WIOD 2014 (C31_C32), "
            "com split C31/C32 por exportacao; proxy declarado.",
            "WIOD 2014 e' vintage antigo (stale) para as 43 economias que dependem dele.",
            "p90 de valor unitario e' global (top-6 exportadores de 9403/2208 no "
            "BACI), aplicado a todas as nacoes; proxy declarado para "
            "luxury_furniture/premium_spirits (linhas de partes podem distorcer o US$/kg).",
            "Nivel de nacoes sem WDI (ex. BGR, TWN, PRK, VEN) e' mediana de grupo x "
            "populacao: proxy declarado, nunca interpolacao.",
            "Paises fora do STAN/WIOD (ex. VNM, BGD, KHM) usam a mediana do grupo "
            "para o mix: especializacao em calcado/vestuario pode ser subestimada.",
            "medicine/antibiotics/vaccines usam HS 3004/2941/3002.4x sobre o chapter "
            "30; a composicao de exportacao pode divergir da producao domestica.",
            "Taiwan e' 'Other Asia, nes' (S19/490) no BACI; ESH/Kosovo nao reportam.",
            "ISL/NZL/CHL/COL/CRI/ISR nao estao no WIOD e dependem da mediana do "
            "grupo para C31/C32; CHE esta no WIOD.",
        ],
        "code_resolution": nation_codes.code_resolution_block(),
        "nations": nations_block,
        "goods": goods,
    }
    # export_year vem do BACI lido no build
    return payload


def _count_method(mapping: Dict[str, dict], key: str) -> Dict[str, int]:
    out: Dict[str, int] = {}
    for entry in mapping.values():
        value = entry.get(key)
        if value is None:
            continue
        out[str(value)] = out.get(str(value), 0) + 1
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None)
    ap.add_argument("--fetch-only", action="store_true")
    ap.add_argument("--build-only", action="store_true")
    args = ap.parse_args()

    cache = common.cache_dir(args.cache or default_cache())
    game_ids = [n["id"] for n in nation_codes.game_nations()]

    if not args.build_only:
        fetch_wdi(cache)
        fetch_stan(cache, game_ids)
        fetch_wiod(cache)
        fetch_baci(cache)
        if args.fetch_only:
            ensure_trade(cache, game_ids)
            print("fetch-only: fontes no cache %s" % cache)
            return 0

    built = build_payload(cache)
    # export_year por nacao (para o bloco `nations`)
    ct = read_comtrade(built["sources"]["exports"][0])
    built["exports_year"] = {iso: entry["year"] for iso, entry in ct.items()}
    payload = payload_json(built)

    cov = payload["coverage"]
    print(
        "cobertura: ok=%d stale=%d proxy=%d no_data=%d (nacoes %d/%d)"
        % (
            cov["by_status"].get("ok", 0),
            cov["by_status"].get("stale", 0),
            cov["by_status"].get("proxy", 0),
            cov["by_status"].get("no_data", 0),
            cov["nations_with_data"],
            cov["nations_total"],
        )
    )
    for cat in CATEGORY_IDS:
        block = cov["by_category"][cat]
        print(
            "  %-18s ok=%3d stale=%3d proxy=%3d no_data=%3d world=%.3e"
            % (cat, block.get("ok", 0), block.get("stale", 0),
               block.get("proxy", 0), block.get("no_data", 0),
               block.get("world_value_usd") or 0.0)
        )
    for group in GROUPS:
        block = cov["by_group"][group]
        print(
            "  grupo %-3s ok=%4d stale=%4d proxy=%4d no_data=%4d"
            % (group, block["ok"], block["stale"], block["proxy"], block["no_data"])
        )
    print("anchor: MVA WDI=%.3e VA mapeado=%.3e output=%.3e (output/VA=%.3f)"
          % (payload["anchor_check"]["world_mva_usd_wdi"] or 0.0,
             payload["anchor_check"]["world_va_usd_mapped"] or 0.0,
             payload["anchor_check"]["world_output_usd"] or 0.0,
             payload["anchor_check"]["implied_output_over_va"] or 0.0))
    print("pins:")
    for key in ("wdi", "stan", "wiod", "baci", "exports", "unit"):
        print("  %s = %s" % (key.upper(), built["sources"][key][1]))
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    # O indice `_sources.json` NAO e' tocado nesta leva: o bloco `sources[]`
    # do proprio goods_production_2026.json carrega URL + SHA-256 + vintage.
    # (commit G1 restrito a script + JSON + validador)
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    return 0


if __name__ == "__main__":
    sys.exit(main())
