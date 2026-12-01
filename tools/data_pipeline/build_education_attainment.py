#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D1 - constroi `data/definitions/population/education_attainment.json`.

Fuentes (ambas publicas, citaveis, com SHA-256 pinado no cabecalho do JSON):

  barro_lee  Barro, R. & Lee, J. (2013). "A New Data Set of Educational
             Attainment in the World, 1950-2010", v2.2, arquivo
             `BL2013_MF_v2.2.csv` (ambos os sexos, idades de 5 em 5 anos).
             https://barro-lee.github.io/ (repo: barrolee/BarroLeeDataSet)
             Ano semeado: 2010 - ultimo ano OBSERVADO da v2.2 (R5-D5).
  unesco_uis UNESCO Institute for Statistics, API publica, indicador
             `MYS.1T8.AG25T99` = media de anos de estudo, populacao 25+.
             https://api.uis.unesco.org/api/public/
             Uso limitado a COMPLEMENTO: preenche a media NACIONAL das nacoes
             que nao existem no Barro-Lee. Nao entra nas faixas de idade -
             a UIS publica esse indicador so para 25+, e abrir por faixa a
             partir de uma media nacional seria interpolacao inventada.

Regras (R5_plano.md §6 D1 e §2.5):

  * faixas: as 8 do R5 (0-14, 15-24, 25-34, 35-44, 45-54, 55-64, 65-74, 75+);
  * faixa 0-14: `yr_sch = 0` e `share_level = [1,0,0]` POR CONSTRUCAO (o
    Barro-Lee comeca em 15 anos; escolaridade da faixa escolar e zero);
  * faixas 1..7: `yr_sch` e a media do Barro-Lee ponderada pela POPULACAO da
    propria fonte (coluna `pop`, em milhares) - nenhum peso inventado;
  * `share_level` = [lu+lp, ls, lh]: as tres bandas de anos (<8 / 8-12 / >12)
    aproximadas pela ATENDIMENTO (sem instrucao+primario / secundario /
    superior). E uma medida de NIVEL, nao de anos - declarado em
    `share_level_basis`; o valor cru do Barro-Lee fica em `attainment`;
  * nação ausente na fonte -> `no_data` (nunca interpolada).

Uso:

    python tools/data_pipeline/build_education_attainment.py            # escreve
    python tools/data_pipeline/build_education_attainment.py --check    # so relata
    python tools/data_pipeline/build_education_attainment.py --cache G:/opengs_tmp/r5dados
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
import sys
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(ROOT, "data", "definitions", "population", "education_attainment.json")
SOURCES_JSON = os.path.join(ROOT, "data", "definitions", "population", "_sources.json")

RETRIEVED = "2026-12-01"
SEED_YEAR = 2010

BL_URL = "https://barrolee.github.io/BarroLeeDataSet/BLData/BL2013_MF_v2.2.csv"
BL_NAME = "BL2013_MF_v2.2.csv"
BL_PUBLISHER = "Barro & Lee (2013), Educational Attainment Dataset v2.2"
BL_LANDING = "https://barro-lee.github.io/"

UIS_URL = (
    "https://api.uis.unesco.org/api/public/data/indicators"
    "?indicator=MYS.1T8.AG25T99&start=%d&end=%d" % (SEED_YEAR, SEED_YEAR)
)
UIS_NAME = "uis_MYS_1T8_AG25T99_%d.json" % SEED_YEAR
UIS_PUBLISHER = "UNESCO Institute for Statistics (UIS), API publica"

# (clave da faixa, idade minima, idade maxima) - as 8 faixas do R5
BANDS: List[Tuple[str, int, int]] = [
    ("age_0_14", 0, 14),
    ("age_15_24", 15, 24),
    ("age_25_34", 25, 34),
    ("age_35_44", 35, 44),
    ("age_45_54", 45, 54),
    ("age_55_64", 55, 64),
    ("age_65_74", 65, 74),
    ("age_75_plus", 75, 999),
]

# grupos de 5 anos do Barro-Lee -> indice da faixa (1..7); 0-14 vem por construcao
GROUP_TO_BAND: Dict[Tuple[int, int], int] = {
    (15, 19): 1,
    (20, 24): 1,
    (25, 29): 2,
    (30, 34): 2,
    (35, 39): 3,
    (40, 44): 3,
    (45, 49): 4,
    (50, 54): 4,
    (55, 59): 5,
    (60, 64): 5,
    (65, 69): 6,
    (70, 74): 6,
    (75, 999): 7,
}

SHARE_LEVEL_RULE = (
    "share_level = [lu + lp, ls, lh] do Barro-Lee (sem instrucao ou primario | "
    "secundario | superior), normalizado pela soma; aproxima as bandas de anos "
    "<8 / 8-12 / >12 por NIVEL de atendimento - nao e a distribuicao de anos"
)

# Codigos LEGADOS do Banco Mundial usados pelo Barro-Lee, com o rotulo do proprio
# arquivo como prova (o par so e aplicado se o rotulo bater).
BL_LEGACY_CODES: Dict[str, Tuple[str, str]] = {
    "MDA": ("ROM", "Republic of Moldova"),
    "SRB": ("SER", "Serbia"),
}


def _f(value: Optional[str]) -> Optional[float]:
    if value is None:
        return None
    value = value.strip()
    if not value or value.upper() in ("NA", "N/A", ".", ".."):
        return None
    try:
        return float(value)
    except ValueError:
        return None


def read_barro_lee(path: str) -> Dict[str, Dict[str, dict]]:
    """{codigo_fonte: {'bands': {idx: {...}}, 'national': {...}}}"""
    out: Dict[str, Dict[str, dict]] = {}
    with open(path, encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if row.get("sex") != "MF" or _f(row.get("year")) != float(SEED_YEAR):
                continue
            code = row["WBcode"].strip()
            age_from = int(float(row["agefrom"]))
            age_to = int(float(row["ageto"]))
            pop = _f(row.get("pop"))
            entry = out.setdefault(
                code, {"bands": {}, "national": None, "country": row.get("country", "")}
            )
            if (age_from, age_to) == (15, 999):
                entry["national"] = row
                continue
            band_index = GROUP_TO_BAND.get((age_from, age_to))
            if band_index is None:
                continue
            entry["bands"].setdefault(band_index, []).append(
                {"row": row, "pop": pop or 0.0}
            )
    return out


def band_from_groups(groups: List[dict]) -> Optional[dict]:
    """Media ponderada por populacao dos grupos de 5 anos de uma faixa."""
    total_pop = 0.0
    acc = {"yr_sch": 0.0, "yr_sch_pri": 0.0, "yr_sch_sec": 0.0, "yr_sch_ter": 0.0}
    acc_levels = {"lu": 0.0, "lp": 0.0, "ls": 0.0, "lh": 0.0}
    used = 0

    for group in groups:
        row = group["row"]
        pop = group["pop"]
        yr_sch = _f(row.get("yr_sch"))
        levels = {k: _f(row.get(k)) for k in acc_levels}
        if yr_sch is None or pop <= 0 or any(v is None for v in levels.values()):
            continue
        total_pop += pop
        used += 1
        acc["yr_sch"] += yr_sch * pop
        for key in ("yr_sch_pri", "yr_sch_sec", "yr_sch_ter"):
            value = _f(row.get(key))
            if value is not None:
                acc[key] += value * pop
        for key, value in levels.items():
            acc_levels[key] += value * pop

    if used == 0 or total_pop <= 0:
        return None

    yr_sch = acc["yr_sch"] / total_pop
    levels = {k: v / total_pop for k, v in acc_levels.items()}
    level_sum = sum(levels.values())
    if level_sum <= 0:
        share = None
    else:
        share = [
            round((levels["lu"] + levels["lp"]) / level_sum, 6),
            round(levels["ls"] / level_sum, 6),
            round(levels["lh"] / level_sum, 6),
        ]
    out = {
        "yr_sch": round(yr_sch, 4),
        "share_level": share,
        "yr_sch_pri": round(acc["yr_sch_pri"] / total_pop, 4),
        "yr_sch_sec": round(acc["yr_sch_sec"] / total_pop, 4),
        "yr_sch_ter": round(acc["yr_sch_ter"] / total_pop, 4),
        "attainment": {k: round(v, 3) for k, v in levels.items()},
        "pop_thousands": round(total_pop, 3),
        "groups": used,
    }
    return out


def read_uis(path: str) -> Dict[str, float]:
    """{geoUnit: media_nacional_de_anos_de_estudo} para o ano semeado."""
    with open(path, encoding="utf-8") as fh:
        payload = json.load(fh)
    out: Dict[str, float] = {}
    for rec in payload.get("records", []):
        if rec.get("year") != SEED_YEAR or rec.get("value") is None:
            continue
        if rec.get("qualifier"):
            continue
        out[rec["geoUnit"]] = float(rec["value"])
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None, help="pasta de download (padrao OPENGS_TMP/r5dados)")
    args = ap.parse_args()

    cache = common.cache_dir(args.cache)
    bl_path, bl_sha = common.fetch(BL_URL, BL_NAME, cache)

    uis_path = None
    uis_sha = None
    uis_error = None
    try:
        uis_path, uis_sha = common.fetch(UIS_URL, UIS_NAME, cache)
    except Exception as exc:  # fonte secundaria: falha nao derruba o D1
        uis_error = "%s: %s" % (type(exc).__name__, exc)
        print("aviso: UNESCO UIS indisponivel (%s)" % uis_error, file=sys.stderr)

    bl = read_barro_lee(bl_path)
    uis = read_uis(uis_path) if uis_path else {}

    nations: Dict[str, object] = {}
    no_data: List[dict] = []
    partial_bands: List[dict] = []
    by_method: Dict[str, int] = {}
    diffs: List[float] = []

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        src = spec["source_code"]
        entry_bl = bl.get(src)
        if entry_bl is None and code in BL_LEGACY_CODES:
            legacy, label = BL_LEGACY_CODES[code]
            candidate = bl.get(legacy)
            if candidate and candidate.get("country") == label:
                src = legacy
                entry_bl = candidate
                spec = dict(spec)
                spec["method"] = "legacy_wbcode"
                spec["note"] = "Barro-Lee usa o codigo WB legado %s (%s)" % (legacy, label)

        if entry_bl is None:
            reason = "ausente no Barro-Lee v2.2 (2010)"
            record = {"nation": code, "source_code": src, "reason": reason}
            if src in uis:
                record["uis_national_yr_sch_25plus"] = round(uis[src], 4)
                record["note"] = (
                    "UNESCO UIS publica so a media nacional 25+; sem abertura por faixa"
                )
            no_data.append(record)
            continue

        bands: Dict[str, dict] = {
            "age_0_14": {
                "yr_sch": 0.0,
                "share_level": [1.0, 0.0, 0.0],
                "by_construction": True,
            }
        }
        missing_bands: List[str] = []
        for index, (key, _lo, _hi) in enumerate(BANDS):
            if index == 0:
                continue
            groups = entry_bl["bands"].get(index) or []
            value = band_from_groups(groups)
            if value is None:
                missing_bands.append(key)
                continue
            bands[key] = value

        if missing_bands:
            partial_bands.append(
                {"nation": code, "source_code": src, "bands_missing": missing_bands}
            )
            if len(missing_bands) > 1:
                del bands
                continue

        national = None
        if entry_bl["national"] is not None:
            row = entry_bl["national"]
            national = {
                "yr_sch": _f(row.get("yr_sch")),
                "share_level": None,
            }
            levels = {k: _f(row.get(k)) for k in ("lu", "lp", "ls", "lh")}
            if all(v is not None for v in levels.values()):
                s = sum(levels.values())
                if s > 0:
                    national["share_level"] = [
                        round((levels["lu"] + levels["lp"]) / s, 6),
                        round(levels["ls"] / s, 6),
                        round(levels["lh"] / s, 6),
                    ]
            if national["yr_sch"] is not None:
                national["yr_sch"] = round(national["yr_sch"], 4)

        # diagnostico: media 15+ publicada vs a agregada das 7 faixas
        weighted = None
        if all(BANDS[i][0] in bands and "pop_thousands" in bands[BANDS[i][0]]
               for i in range(1, 8)):
            total = sum(bands[BANDS[i][0]]["pop_thousands"] for i in range(1, 8))
            weighted = sum(
                bands[BANDS[i][0]]["yr_sch"] * bands[BANDS[i][0]]["pop_thousands"]
                for i in range(1, 8)
            ) / total
        if weighted is not None and national and national["yr_sch"] is not None:
            diffs.append((abs(weighted - national["yr_sch"]), code))

        entry: Dict[str, object] = {
            "year": SEED_YEAR,
            "source": "barro_lee",
            "source_dataset": "BL2013_MF_v2.2",
            "estimated": False,
            "sex": "MF",
            "method": spec["method"],
            "confidence": spec["confidence"],
            "share_level_basis": "barro_lee_attainment",
        }
        if spec.get("note"):
            entry["note"] = spec["note"]
        entry.update({k: v for k, v in bands.items()})
        if national is not None:
            entry["age_15_plus_published"] = national
        for band_key in missing_bands:
            entry[band_key] = None
        if src in uis:
            entry["uis_cross_check"] = {
                "year": SEED_YEAR,
                "yr_sch_25plus": round(uis[src], 4),
            }
        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    diffs.sort(reverse=True)
    diagnostics = {
        "band_aggregation_vs_published_15plus": {
            "n": len(diffs),
            "max_abs_diff_years": round(diffs[0][0], 4) if diffs else None,
            "max_nation": diffs[0][1] if diffs else None,
            "median_abs_diff_years": (
                round(diffs[len(diffs) // 2][0], 4) if diffs else None
            ),
            "note": (
                "media 15+ publicada pelo Barro-Lee x agregacao das 7 faixas "
                "ponderada pela coluna `pop` da mesma fonte; o residuo vem de a "
                "linha agregada usar os pesos de populacao do proprio Barro-Lee, "
                "que nao sao exatamente a soma dos grupos arredondados"
            ),
        }
    }

    sources = [
        common.source_entry(
            "barro_lee_2013_v2.2", BL_NAME, BL_PUBLISHER, BL_URL, RETRIEVED, bl_path, bl_sha
        )
    ]
    if uis_path:
        sources.append(
            common.source_entry(
                "unesco_uis_MYS.1T8.AG25T99", UIS_NAME, UIS_PUBLISHER, UIS_URL,
                RETRIEVED, uis_path, uis_sha
            )
        )

    payload = {
        "version": 1,
        "dataset": "education_attainment",
        "source": (
            "Barro & Lee (2013) Educational Attainment Dataset v2.2 (2010, ambos os sexos) "
            "+ UNESCO UIS MYS.1T8.AG25T99 (complemento nacional)"
        ),
        "url": BL_LANDING,
        "retrieved": RETRIEVED,
        "seed_year": SEED_YEAR,
        "license": "CC BY 4.0 (Barro-Lee) / CC BY-SA 3.0 IGO (UIS); citacao obrigatoria",
        "units": {
            "yr_sch": "anos de estudo (media), 0 na faixa 0-14 por construcao",
            "share_level": "fracao [<8 anos, 8-12 anos, >12 anos] aproximada por nivel",
            "pop_thousands": "milhares de pessoas (coluna `pop` do Barro-Lee)",
        },
        "bands": [
            {"key": k, "min_age": lo, "max_age": None if hi > 200 else hi}
            for k, lo, hi in BANDS
        ],
        "share_level_rule": SHARE_LEVEL_RULE,
        "barro_lee_groups": [
            {"from": f, "to": None if t > 999 - 200 else t, "band": BANDS[b][0]}
            for (f, t), b in sorted(GROUP_TO_BAND.items())
        ],
        "sources": sources,
        "sources_failed": [] if not uis_error else [
            {"id": "unesco_uis_MYS.1T8.AG25T99", "url": UIS_URL, "error": uis_error}
        ],
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data
        ),
        "partial_bands": partial_bands,
        "code_resolution": nation_codes.code_resolution_block(),
        "diagnostics": diagnostics,
        "nations": nations,
    }

    print(
        "cobertura: %d/%d nacoes com faixas (no_data: %d, faixas parciais: %d)"
        % (len(nations), len(nation_codes.game_ids()), len(no_data), len(partial_bands))
    )
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        SOURCES_JSON,
        "education_attainment",
        {
            "file": "education_attainment.json",
            "builder": "tools/data_pipeline/build_education_attainment.py",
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
