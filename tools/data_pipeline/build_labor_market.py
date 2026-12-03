#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D3 - constroi `data/definitions/economy/labor_market_2026.json`.

Duas fontes publicas, citaveis e pinadas por SHA-256:

  ilostat   ILOSTAT (OIT), indicador `UNE_DEAP_SEX_AGE_RT_A` - taxa de
            desemprego por sexo e idade, serie harmonizada/estimada da OIT.
            API publica do ILOSTAT (rplumber): uma linha por
            ref_area/sexo/classe de idade/ano.
            https://ilostat.ilo.org/  (https://rplumber.ilo.org/data/)
            Uso: sexo `SEX_T` (ambos), classe `AGE_YTHADULT_YGE15` (15+),
            ANO MAIS RECENTE disponivel para o pais (o ano usado por nacao
            vai publicado em `unemployment_year`).
  world_bank World Bank "Country and Lending Groups", arquivo oficial
            `CLASS.xlsx` (aba `List of economies`): a classificacao de renda
            vigente do Banco Mundial por economia.
            https://databank.worldbank.org/data/download/site-content/CLASS.xlsx

O plano (§6, D3) pede ILOSTAT + "World Bank country classification FY2026".
O arquivo CLASS.xlsx nao carrega o rotulo do exercicio fiscal no corpo da
planilha; o que ele traz e a lista vigente na data da coleta (2026-12-01).
Isso esta declarado em `income_classification.note` - nao inventamos "FY2026".

Regras: nacao sem linha no ILOSTAT -> `unemployment_rate: null` e entrada em
`coverage.no_data` (nunca interpolada); a classificacao de renda e independente
e sai em `income_group` mesmo quando a taxa falta.

Uso:

    python tools/data_pipeline/build_labor_market.py [--check] [--cache DIR]
"""

from __future__ import annotations

import argparse
import csv
import os
import sys
from typing import Dict, List, Optional

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(ROOT, "data", "definitions", "economy", "labor_market_2026.json")

RETRIEVED = "2026-12-01"

ILO_URL = (
    "https://rplumber.ilo.org/data/indicator/"
    "?id=UNE_DEAP_SEX_AGE_RT_A&type=code&format=.csv&lang=en"
)
ILO_NAME = "ilostat_UNE_DEAP_SEX_AGE_RT_A.csv"
ILO_PUBLISHER = "ILOSTAT (International Labour Organization)"
ILO_LANDING = "https://ilostat.ilo.org/"
ILO_SEX = "SEX_T"
ILO_CLASSIF = "AGE_YTHADULT_YGE15"

WB_URL = "https://databank.worldbank.org/data/download/site-content/CLASS.xlsx"
WB_NAME = "CLASS.xlsx"
WB_PUBLISHER = "World Bank - Country and Lending Groups"

WB_LABELS = {
    "High income": "HIC",
    "Upper middle income": "UMC",
    "Lower middle income": "LMC",
    "Low income": "LIC",
}


def read_ilostat(path: str) -> Dict[str, dict]:
    """{ref_area: {'year': int, 'rate_pct': float, 'source': str, 'obs_status': str}}"""
    out: Dict[str, dict] = {}
    with open(path, encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if row.get("sex") != ILO_SEX or row.get("classif1") != ILO_CLASSIF:
                continue
            raw = (row.get("obs_value") or "").strip()
            if not raw:
                continue
            try:
                year = int(float(row["time"]))
                value = float(raw)
            except (TypeError, ValueError):
                continue
            code = row["ref_area"].strip()
            current = out.get(code)
            if current is not None and current["year"] >= year:
                continue
            out[code] = {
                "year": year,
                "rate_pct": value,
                "source": row.get("source", ""),
                "obs_status": row.get("obs_status", ""),
            }
    return out


def read_wb_income(path: str) -> Dict[str, str]:
    """{ISO3: HIC|UMC|LMC|LIC|INX}"""
    import pandas as pd

    frame = pd.read_excel(path, sheet_name="List of economies", header=0)
    out: Dict[str, str] = {}
    for _, row in frame.iterrows():
        code = row.get("Code")
        label = row.get("Income group")
        if not isinstance(code, str) or not isinstance(label, str):
            continue
        out[code.strip()] = WB_LABELS.get(label.strip(), "INX")
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None)
    args = ap.parse_args()

    cache = common.cache_dir(args.cache)
    ilo_path, ilo_sha = common.fetch(ILO_URL, ILO_NAME, cache)
    wb_path, wb_sha = common.fetch(WB_URL, WB_NAME, cache)

    ilostat = read_ilostat(ilo_path)
    income = read_wb_income(wb_path)

    nations: Dict[str, object] = {}
    no_data: List[dict] = []
    by_method: Dict[str, int] = {}
    years: Dict[int, int] = {}
    missing_income: List[str] = []
    income_by_nation: Dict[str, str] = {}

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        src = spec["source_code"]
        row = ilostat.get(src)
        group: Optional[str] = income.get(src)

        if spec["method"] == "proxy_parent" and group is None:
            group = income.get("SOM")

        if group is None:
            missing_income.append(code)
            group = "INX"  # codigo do Banco Mundial para "nao classificado"
        income_by_nation[code] = group

        if row is None:
            no_data.append(
                {
                    "nation": code,
                    "source_code": src,
                    "reason": "ILOSTAT sem linha %s/%s" % (ILO_SEX, ILO_CLASSIF),
                }
            )
            continue

        years[row["year"]] = years.get(row["year"], 0) + 1
        entry = {
            "unemployment_rate": round(row["rate_pct"] / 100.0, 6),
            "unemployment_year": row["year"],
            "unemployment_rate_pct": round(row["rate_pct"], 3),
            "ilostat_source": row["source"],
            "income_group": group,
            "method": spec["method"],
            "confidence": spec["confidence"],
        }
        if row.get("obs_status"):
            entry["obs_status"] = row["obs_status"]
        if spec.get("note"):
            entry["note"] = spec["note"]
        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    with_rate = sum(1 for v in nations.values() if v.get("unemployment_rate") is not None)
    income_counts: Dict[str, int] = {}
    for group in income_by_nation.values():
        income_counts[group] = income_counts.get(group, 0) + 1

    payload = {
        "version": 1,
        "dataset": "labor_market_2026",
        "source": (
            "ILOSTAT UNE_DEAP_SEX_AGE_RT_A (taxa de desemprego, ambos os sexos, 15+) "
            "+ World Bank Country and Lending Groups (CLASS.xlsx)"
        ),
        "url": ILO_LANDING,
        "retrieved": RETRIEVED,
        "units": {
            "unemployment_rate": "fracao da forca de trabalho (0..1)",
            "unemployment_rate_pct": "percentual, como publicado",
            "unemployment_year": "ano da observacao/estimativa usada",
            "income_group": "HIC | UMC | LMC | LIC | INX (nao classificado)",
        },
        "selection": {
            "sex": ILO_SEX,
            "age_class": ILO_CLASSIF,
            "year_rule": "ano mais recente disponivel por pais (publicado em unemployment_year)",
        },
        "sources": [
            common.source_entry("ilostat_une", ILO_NAME, ILO_PUBLISHER, ILO_URL,
                                RETRIEVED, ilo_path, ilo_sha),
            common.source_entry("world_bank_class", WB_NAME, WB_PUBLISHER, WB_URL,
                                RETRIEVED, wb_path, wb_sha),
        ],
        "income_classification": {
            "file": WB_NAME,
            "sheet": "List of economies",
            "note": (
                "CLASS.xlsx nao rotula o exercicio fiscal no corpo da planilha; "
                "esta e a classificacao vigente na data de coleta (2026-12-01)"
            ),
            "missing_nations": missing_income,
        },
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), with_rate, by_method, no_data
        ),
        "income_counts": income_counts,
        "income_group_by_nation": income_by_nation,
        "unemployment_years": {str(k): v for k, v in sorted(years.items())},
        "code_resolution": nation_codes.code_resolution_block(),
        "nations": nations,
    }

    print(
        "cobertura desemprego: %d/%d nacoes (no_data: %d); renda: %s"
        % (with_rate, len(nation_codes.game_ids()), len(no_data), income_counts)
    )
    if missing_income:
        print("sem classificacao de renda: %s" % ", ".join(missing_income))
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    return 0


if __name__ == "__main__":
    sys.exit(main())
