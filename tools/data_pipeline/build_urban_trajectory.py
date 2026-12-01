#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D2 - constroi `data/definitions/population/urban_trajectory_wup.json`.

Fonte: UN DESA Population Division, **World Urbanization Prospects: the 2025
Revision** (WUP2025), arquivo
`WUP2025-F15-National-Definitions_percPop_by_category.xlsx`, aba `Urban`
(percentual da populacao vivendo em areas urbanas pela definicao NACIONAL),
1950-2050, ano-base **2026**.

O plano (§6, D2) pede "UN WUP 2024". Nao existe revisao WUP de 2024: a revisao
vigente e a de **2025** (publicada depois do WPP2024) e e ela que traz a serie
ate 2050 com 2026 no meio da serie. A divergencia esta declarada aqui e no
README do pipeline; a serie usada e a do WUP, nao uma derivada.

O que sai por nacao:

  urban_share_by_year  {2026..2050}: nivel (fracao 0..1) exatamente como publicado
  delta_by_year        {2026..2050}: urban_share(y) - urban_share(2026)

`delta_by_year` e o que o R5f consome: o modelo soma a VARIACAO da trajetoria ao
proprio nivel do mundo, entao o nivel absoluto nunca vira alvo (plano §2.6).

Validacao cruzada (nao sobrescreve nada): as 10 nacoes de
`data/definitions/population/urban_share_reference.json` (World Bank
SP.URB.TOTL.IN.ZS, 2025) sao comparadas com o valor de 2025 do WUP. Divergencia
> 1,0 p.p. e marcada em `validation.anomalies` e contada no console - as duas
fontes derivam da mesma familia WUP, mas por definicoes/vintages diferentes.

Uso:

    python tools/data_pipeline/build_urban_trajectory.py [--check] [--cache DIR]
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from typing import Dict, List

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(ROOT, "data", "definitions", "population", "urban_trajectory_wup.json")
SOURCES_JSON = os.path.join(ROOT, "data", "definitions", "population", "_sources.json")
WB_REFERENCE = os.path.join(ROOT, "data", "definitions", "population", "urban_share_reference.json")

RETRIEVED = "2026-12-01"
BASE_YEAR = 2026
LAST_YEAR = 2050
ANCHOR_TOLERANCE_PP = 1.0

URL = (
    "https://population.un.org/wup/assets/Download/Countries%20and%20Aggregates/"
    "WUP2025-F15-National-Definitions_percPop_by_category.xlsx"
)
NAME = "WUP2025-F15-National-Definitions_percPop_by_category.xlsx"
PUBLISHER = "UN DESA Population Division - World Urbanization Prospects 2025"
LANDING = "https://population.un.org/wup/"


def read_urban_sheet(path: str) -> Dict[str, Dict[int, float]]:
    """{ISO3: {ano: percentual 0..100}} das linhas de pais (LocType == 4)."""
    import pandas as pd

    frame = pd.read_excel(path, sheet_name="Urban", header=0)
    if "LocType" not in frame.columns or "ISO3_Code" not in frame.columns:
        raise SystemExit("colunas inesperadas na aba Urban: %s" % list(frame.columns[:10]))

    year_columns: Dict[int, str] = {}
    for column in frame.columns:
        text = str(column)
        try:
            year = int(float(text))
        except ValueError:
            continue
        if 1950 <= year <= LAST_YEAR:
            year_columns[year] = column

    out: Dict[str, Dict[int, float]] = {}
    for _, row in frame.iterrows():
        if str(row["LocType"]) != "4":
            continue
        iso = row.get("ISO3_Code")
        if not isinstance(iso, str) or not iso.strip():
            continue
        iso = iso.strip()
        series: Dict[int, float] = {}
        for year, column in year_columns.items():
            value = row[column]
            if value is None or (isinstance(value, float) and value != value):
                continue
            series[year] = float(value)
        if series:
            out[iso] = series
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None)
    args = ap.parse_args()

    cache = common.cache_dir(args.cache)
    path, sha = common.fetch(URL, NAME, cache)
    urban = read_urban_sheet(path)

    nations: Dict[str, object] = {}
    no_data: List[dict] = []
    by_method: Dict[str, int] = {}
    series_problems: List[dict] = []

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        src = spec["source_code"]
        raw = urban.get(src)
        if not raw:
            no_data.append(
                {
                    "nation": code,
                    "source_code": src,
                    "reason": "ausente no WUP2025 (F15, definicao nacional)",
                }
            )
            continue

        missing = [y for y in range(BASE_YEAR, LAST_YEAR + 1) if y not in raw]
        if missing:
            no_data.append(
                {
                    "nation": code,
                    "source_code": src,
                    "reason": "WUP2025 sem valor em %d ano(s) de %d..%d"
                    % (len(missing), BASE_YEAR, LAST_YEAR),
                }
            )
            continue

        share = {str(y): round(raw[y] / 100.0, 6) for y in range(BASE_YEAR, LAST_YEAR + 1)}
        base = share[str(BASE_YEAR)]
        delta = {y: round(share[y] - base, 6) for y in share}
        if any(share[y] < 0 or share[y] > 1 for y in share):
            series_problems.append({"nation": code, "issue": "nivel fora de [0,1]"})

        entry = {
            "urban_share_by_year": share,
            "delta_by_year": delta,
            "base_year": BASE_YEAR,
            "last_year": LAST_YEAR,
            "method": spec["method"],
            "confidence": spec["confidence"],
        }
        if spec.get("note"):
            entry["note"] = spec["note"]
        if src in raw and 2025 in raw:
            entry["wup_2025"] = round(raw[2025] / 100.0, 6)
        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    # --- validacao cruzada contra as 10 ancoras do World Bank (nao sobrescreve)
    validation: Dict[str, object] = {"tolerance_pp": ANCHOR_TOLERANCE_PP, "anchors": {}, "anomalies": []}
    if os.path.exists(WB_REFERENCE):
        with open(WB_REFERENCE, encoding="utf-8") as fh:
            reference = json.load(fh)
        for code, ref in (reference.get("nations") or {}).items():
            spec = nation_codes.resolve(code)
            raw = urban.get(spec["source_code"])
            wb_value = ref.get("urban_share")
            if not raw or wb_value is None or 2025 not in raw:
                validation["anchors"][code] = {"world_bank": wb_value, "wup": None}
                continue
            wup_value = raw[2025] / 100.0
            diff_pp = round((wup_value - wb_value) * 100.0, 3)
            validation["anchors"][code] = {
                "world_bank_2025": round(wb_value, 6),
                "wup_2025": round(wup_value, 6),
                "diff_pp": diff_pp,
            }
            if abs(diff_pp) > ANCHOR_TOLERANCE_PP:
                validation["anomalies"].append(
                    {"nation": code, "diff_pp": diff_pp, "note": "divergencia > 1 p.p.; nada foi sobrescrito"}
                )
    else:
        validation["note"] = "urban_share_reference.json ausente; validacao nao executada"

    payload = {
        "version": 1,
        "dataset": "urban_trajectory_wup",
        "source": (
            "UN DESA Population Division, World Urbanization Prospects: the 2025 Revision "
            "(WUP2025), percentage urban by national definition"
        ),
        "url": LANDING,
        "retrieved": RETRIEVED,
        "base_year": BASE_YEAR,
        "last_year": LAST_YEAR,
        "units": {
            "urban_share_by_year": "fracao da populacao em areas urbanas (definicao nacional)",
            "delta_by_year": "urban_share(y) - urban_share(2026), em fracao (x100 = p.p.)",
        },
        "sources": [
            common.source_entry(
                "wup2025_f15", NAME, PUBLISHER, URL, RETRIEVED, path, sha
            )
        ],
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data
        ),
        "code_resolution": nation_codes.code_resolution_block(),
        "validation": validation,
        "series_problems": series_problems,
        "nations": nations,
    }

    print(
        "cobertura: %d/%d nacoes com serie %d..%d (no_data: %d)"
        % (len(nations), len(nation_codes.game_ids()), BASE_YEAR, LAST_YEAR, len(no_data))
    )
    anomalies = validation.get("anomalies") or []
    if anomalies:
        print(
            "ATENCAO: %d ancora(s) com divergencia > %.1f p.p. vs World Bank: %s"
            % (len(anomalies), ANCHOR_TOLERANCE_PP,
               ", ".join("%s %+.2f" % (a["nation"], a["diff_pp"]) for a in anomalies))
        )
    else:
        print("validacao: 10 ancoras dentro de %.1f p.p." % ANCHOR_TOLERANCE_PP)

    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        SOURCES_JSON,
        "urban_trajectory_wup",
        {
            "file": "urban_trajectory_wup.json",
            "builder": "tools/data_pipeline/build_urban_trajectory.py",
            "retrieved": RETRIEVED,
            "coverage": payload["coverage"]["nations_with_data"],
            "sources": payload["sources"],
        },
    )
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    return 0


if __name__ == "__main__":
    sys.exit(main())
