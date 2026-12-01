#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D6 - constroi `data/definitions/population/mortality_by_age_2026.json`.

Fonte: UN DESA Population Division, World Population Prospects 2024 (WPP2024),
Standard Projections, variante Medium. Tres arquivos da MESMA familia ja usada
por `tools/build_age_structure.py` (SHAs identicos aos pinados la):

  WPP2024_DeathsBySingleAgeSex_Medium_2024-2100.csv.gz   mortes por idade simples
  WPP2024_PopulationByAge5GroupSex_Medium.csv.gz         populacao por faixa de 5
  WPP2024_Demographic_Indicators_Medium.csv.gz           LEx, CDR, Deaths

O plano (§6, D6) cita `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz`; esse arquivo
nao existe na publicacao do WPP2024 (que traz mortes por **idade simples**). A
agregacao para as 8 faixas e feita aqui, a partir do arquivo de idade simples -
mesma fonte, nenhum numero novo.

O que sai por nacao:

  death_weight8[i] = mx_i / (Sum d / Sum p)      com mx_i = mortes_i / pop_i (2026)

  Ou seja: indice de mortalidade relativa por faixa, normalizado para que a
  media ponderada por populacao seja 1. A reparticao de mortes do nucleo
  (`mortality_month` normaliza `shape` por `shape_total`) usa so a RAZAO entre
  os pesos, entao essa normalizacao preserva o total de mortes por construcao.
  O gradiente 65-74 / 75+ (que o legado de 5 faixas nao tinha) sai direto daqui.

  e0_wpp    LEx do WPP2024 (2026), para validacao do e0 derivado do modelo (§2.3)
  deaths_2026, population_2026, crude_death_rate_per_1000: mesma fonte, cru.

Nacao ausente na fonte -> `coverage.no_data` (nunca interpolada); a duplicacao
de peso do legado continua sendo o fallback declarado (§2.3/H1).

Uso:

    python tools/data_pipeline/build_mortality_weights.py [--check] [--cache DIR]
"""

from __future__ import annotations

import argparse
import csv
import gzip
import os
import sys
from typing import Dict, List

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(ROOT, "data", "definitions", "population", "mortality_by_age_2026.json")
SOURCES_JSON = os.path.join(ROOT, "data", "definitions", "population", "_sources.json")

RETRIEVED = "2026-12-01"
YEAR = "2026"
VARIANT = "Medium"

WPP_BASE = (
    "https://population.un.org/wpp/assets/Excel%20Files/"
    "1_Indicator%20(Standard)/CSV_FILES"
)
WPP_LANDING = "https://population.un.org/wpp/"

FILES = {
    "deaths": (
        "WPP2024_DeathsBySingleAgeSex_Medium_2024-2100.csv.gz",
        "mortes por idade simples e sexo; usa DeathTotal",
    ),
    "population": (
        "WPP2024_PopulationByAge5GroupSex_Medium.csv.gz",
        "populacao por faixa de 5 anos; usa PopTotal",
    ),
    "indicators": (
        "WPP2024_Demographic_Indicators_Medium.csv.gz",
        "LEx, CDR, Deaths e populacao de 1 de julho",
    ),
}

BANDS: List[tuple] = [
    ("age_0_14", 0, 14),
    ("age_15_24", 15, 24),
    ("age_25_34", 25, 34),
    ("age_35_44", 35, 44),
    ("age_45_54", 45, 54),
    ("age_55_64", 55, 64),
    ("age_65_74", 65, 74),
    ("age_75_plus", 75, 999),
]


def band_index(age_start: int) -> int:
    for index, (_key, lo, hi) in enumerate(BANDS):
        if lo <= age_start <= hi:
            return index
    raise ValueError("idade fora das faixas: %d" % age_start)


def is_country_row(row: dict) -> bool:
    return row.get("LocTypeID") == "4" and row.get("Time") == YEAR and bool(row.get("ISO3_code"))


def read_deaths(path: str) -> Dict[str, List[float]]:
    out: Dict[str, List[float]] = {}
    with gzip.open(path, "rt", encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if not is_country_row(row):
                continue
            value = row.get("DeathTotal")
            if not value:
                continue
            iso = row["ISO3_code"]
            acc = out.setdefault(iso, [0.0] * len(BANDS))
            acc[band_index(int(row["AgeGrpStart"]))] += float(value)
    return out


def read_population(path: str) -> Dict[str, List[float]]:
    out: Dict[str, List[float]] = {}
    with gzip.open(path, "rt", encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if not is_country_row(row):
                continue
            value = row.get("PopTotal")
            if not value:
                continue
            start = int(row["AgeGrpStart"])
            if start > 100:
                continue
            iso = row["ISO3_code"]
            acc = out.setdefault(iso, [0.0] * len(BANDS))
            acc[band_index(start)] += float(value)
    return out


def read_indicators(path: str) -> Dict[str, dict]:
    out: Dict[str, dict] = {}
    with gzip.open(path, "rt", encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if not is_country_row(row):
                continue
            out[row["ISO3_code"]] = {
                "lex": float(row["LEx"]),
                "cdr": float(row["CDR"]),
                "deaths": float(row["Deaths"]),
                "pop": float(row["TPopulation1July"]),
            }
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None)
    args = ap.parse_args()

    cache = common.cache_dir(args.cache)
    paths = {}
    sources = []
    for key, (name, role) in FILES.items():
        path, sha = common.fetch(WPP_BASE + "/" + name, name, cache)
        paths[key] = path
        sources.append(
            common.source_entry(key, name, "UN DESA Population Division", WPP_BASE + "/" + name,
                                RETRIEVED, path, sha)
        )
        sources[-1]["role"] = role

    deaths = read_deaths(paths["deaths"])
    population = read_population(paths["population"])
    indicators = read_indicators(paths["indicators"])

    def pooled_mx(d: List[float], p: List[float]) -> float:
        total_d = sum(d)
        total_p = sum(p)
        if total_p <= 0:
            raise ValueError("populacao zero")
        return total_d / total_p

    nations: Dict[str, object] = {}
    no_data: List[dict] = []
    by_method: Dict[str, int] = {}
    weight_sums: List[float] = []
    deaths_cross: List[float] = []

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        src = spec["source_code"]
        missing = [
            key
            for key, table in (("deaths", deaths), ("population", population),
                               ("indicators", indicators))
            if src not in table
        ]
        if missing:
            no_data.append(
                {
                    "nation": code,
                    "source_code": src,
                    "reason": "ausente no WPP2024 (2026): %s" % ", ".join(missing),
                }
            )
            continue

        d = deaths[src]
        p = population[src]
        overall = pooled_mx(d, p)
        if overall <= 0:
            no_data.append({"nation": code, "source_code": src, "reason": "mortes zero"})
            continue

        weights = []
        for index in range(len(BANDS)):
            if p[index] <= 0:
                no_data.append(
                    {
                        "nation": code,
                        "source_code": src,
                        "reason": "populacao zero na faixa %s" % BANDS[index][0],
                    }
                )
                weights = []
                break
            weights.append(round((d[index] / p[index]) / overall, 6))
        if not weights:
            continue

        ind = indicators[src]
        total_deaths = sum(d)  # milhares, igual ao arquivo de indicadores (`Deaths`)
        weight_sums.append(
            sum(w * p[i] for i, w in enumerate(weights)) / sum(p)
        )
        deaths_cross.append(abs(total_deaths - ind["deaths"]))

        entry = {
            "death_weight8": weights,
            "deaths_2026": round(total_deaths, 6),
            "population_2026": round(sum(p), 3),
            "crude_death_rate_per_1000": round(ind["cdr"], 3),
            "e0_wpp": round(ind["lex"], 3),
            "method": spec["method"],
            "confidence": spec["confidence"],
        }
        if spec.get("note"):
            entry["note"] = spec["note"]
        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    diagnostics = {
        "weight_mean_by_population": {
            "min": round(min(weight_sums), 9) if weight_sums else None,
            "max": round(max(weight_sums), 9) if weight_sums else None,
            "note": "death_weight8 normalizado para media 1 ponderada por populacao",
        },
        "deaths_vs_indicators_max_abs_diff_thousands": {
            "value": round(max(deaths_cross), 6) if deaths_cross else None,
            "note": "soma das mortes por idade x coluna Deaths do arquivo de indicadores",
        },
    }

    payload = {
        "version": 1,
        "dataset": "mortality_by_age_2026",
        "source": (
            "UN DESA Population Division, World Population Prospects 2024 (WPP2024), "
            "Standard Projections, Medium variant, ano 2026"
        ),
        "url": WPP_LANDING,
        "retrieved": RETRIEVED,
        "year": int(YEAR),
        "variant": VARIANT,
        "units": {
            "death_weight8": (
                "indice de mortalidade relativa por faixa: (mortes_i/pop_i) / "
                "(Soma mortes/Soma pop); media ponderada por populacao = 1"
            ),
            "deaths_2026": "milhares de obitos (WPP2024)",
            "population_2026": "milhares de pessoas (WPP2024, 1 de julho)",
            "crude_death_rate_per_1000": "obitos por mil habitantes",
            "e0_wpp": "expectativa de vida ao nascer, ambos os sexos, anos",
        },
        "bands": [
            {"key": k, "min_age": lo, "max_age": None if hi > 200 else hi}
            for k, lo, hi in BANDS
        ],
        "sources": sources,
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data
        ),
        "code_resolution": nation_codes.code_resolution_block(),
        "diagnostics": diagnostics,
        "nations": nations,
    }

    print(
        "cobertura: %d/%d nacoes com death_weight8 (no_data: %d)"
        % (len(nations), len(nation_codes.game_ids()), len(no_data))
    )
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        SOURCES_JSON,
        "mortality_by_age_2026",
        {
            "file": "mortality_by_age_2026.json",
            "builder": "tools/data_pipeline/build_mortality_weights.py",
            "retrieved": RETRIEVED,
            "coverage": payload["coverage"]["nations_with_data"],
            "sources": sources,
        },
    )
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    return 0


if __name__ == "__main__":
    sys.exit(main())
