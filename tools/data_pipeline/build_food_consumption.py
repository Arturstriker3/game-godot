#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""H5 (D-ESC-21/22) - constroi `data/definitions/economy/food_consumption_shares.json`.

Extrai a participacao da comida no consumo das familias a partir do MESMO
export do ICP 2021 ja baixado por `build_service_consumption.py` (rubrica
1101000 "Alimentos e bebidas nao alcoolicas"). Nao faz download novo e nao
altera o arquivo de servicos.

Denominadores (D-ESC-21; ver ESCALA_desenho.md §13.0/§13.1):

  share_food_hfce = food / HFCE (9100000)   <- a regua do jogo (consumo das
                                              familias)
  share_food_aic  = food / AIC  (9020000)   <- publicado como secundario;
                                              inclui provisao publica

Tambem publica `food_ppp_usd_per_capita_year` (nivel PPP de 2021 dividido pela
populacao do cenario) APENAS para auditoria/plausibilidade: o XGS do jogo nao
tem numerario em dolar nem nivel de preco (F5), entao o nivel fica FORA da
regra de ancora (ESCALA_desenho.md §13.1).

Nacao sem dado no ICP fica AUSENTE de `nations` e listada em
`coverage.no_data`; a mediana do grupo de renda (`group_medians`, calculada
sobre as nacoes COM dado) e o fallback declarado do carregador. Nenhum valor
por pais e inventado.

Uso:

    python tools/data_pipeline/build_food_consumption.py           # escreve
    python tools/data_pipeline/build_food_consumption.py --check   # so relata
    python tools/data_pipeline/build_food_consumption.py --cache G:/opengs_tmp/r6/sevcons
"""

from __future__ import annotations

import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402
import build_service_consumption as svc  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "food_consumption_shares.json"
)
ECO_SOURCES = os.path.join(ROOT, "data", "definitions", "economy", "_sources.json")
LABOR_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "labor_market_2026.json"
)

RETRIEVED = svc.RETRIEVED
YEAR = svc.YEAR
# Mesmo cache do builder de servicos: reaproveita o export ja pinado.
CACHE_SUBDIR = ("r6", "sevcons")
FOOD_CODE = "1101000"
GROUPS = ("LIC", "LMC", "UMC", "HIC", "INX")


def _group_medians(nations: dict) -> dict:
    """Mediana de share_food_hfce/aic por grupo de renda (so nacoes com dado)."""
    out = {}
    for group in GROUPS:
        members = [
            entry for entry in nations.values()
            if entry.get("income_group") == group
        ]
        hfce = [entry["share_food_hfce"] for entry in members]
        aic = [entry["share_food_aic"] for entry in members]
        out[group] = {
            "n": len(members),
            "median_share_food_hfce": svc._round(svc._median(hfce), 6),
            "median_share_food_aic": svc._round(svc._median(aic), 6),
        }
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="nao escreve; so relata")
    parser.add_argument("--cache", default=None,
                        help="pasta dos exports (padrao OPENGS_TMP/r6/sevcons)")
    args = parser.parse_args()

    if args.cache:
        cache = os.path.abspath(args.cache)
    else:
        root = os.environ.get("OPENGS_TMP") or common.DEFAULT_TMP
        cache = os.path.join(root, *CACHE_SUBDIR)
    os.makedirs(cache, exist_ok=True)

    pp_path, pp_sha = svc._databank_fetch(svc.PP_NAME, cache)
    wb_path, wb_sha = svc._wb_countries_fetch(cache)

    _, pp_rows = svc.parse_export(pp_path)
    with open(wb_path, encoding="utf-8") as fh:
        wb_payload = json.load(fh)
    name2iso = {country["name"]: country["id"] for country in wb_payload[1]}

    def iso_of(name: str):
        return name2iso.get(name) or svc.NAME_ALIASES.get(name)

    iso2pp = {}
    for name, values in pp_rows.items():
        iso = iso_of(name)
        if iso:
            iso2pp[iso] = values

    with open(LABOR_JSON, encoding="utf-8") as fh:
        labor = json.load(fh)
    income_group = labor.get("income_group_by_nation", {})
    populations = nation_codes.game_population()

    nations = {}
    no_data = []
    by_method = {}
    inconsistent = []

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        iso = spec["source_code"]
        pp = iso2pp.get(iso)
        if pp is None:
            no_data.append({
                "nation": code,
                "source_code": iso,
                "reason": "ausente no ICP 2021 (DataBank)",
            })
            continue

        hfce = pp.get("9100000")
        aic_total = pp.get("9020000")
        food = pp.get(FOOD_CODE)

        sane = (
            hfce is not None
            and aic_total is not None
            and food is not None
            and 0.0 < hfce <= aic_total
            and 0.0 < food < hfce
        )
        if not sane:
            inconsistent.append(code)
            no_data.append({
                "nation": code,
                "source_code": iso,
                "reason": "linha inconsistente no export do ICP 2021",
            })
            continue

        share_hfce = food / hfce
        share_aic = food / aic_total
        if not (0.0 < share_hfce < 1.0) or not (0.0 < share_aic < 1.0):
            inconsistent.append(code)
            no_data.append({
                "nation": code,
                "source_code": iso,
                "reason": "share de comida derivado fora de (0,1)",
            })
            continue

        population = float(populations.get(code) or 0.0)
        per_capita = None
        per_capita_note = None
        if spec["method"] == "proxy_parent":
            per_capita_note = (
                "despesa da nacao-mae dividida pela populacao da nacao-proxy: "
                "nivel nao comparavel (fora da regra)"
            )
        elif population > 0.0:
            per_capita = round(food * 1e9 / population, 6)
        else:
            per_capita_note = "populacao ausente no cenario"

        entry = {
            "year": YEAR,
            "source": "world_bank_icp_2021",
            "source_dataset": "ICP-2021-Cycle DataBank (PP.CD)",
            "income_group": income_group.get(code),
            "method": spec["method"],
            "confidence": spec["confidence"],
            "basis": "food_share_of_household_final_consumption",
            "share_food_hfce": round(share_hfce, 6),
            "share_food_aic": round(share_aic, 6),
            "food_ppp_usd_bn": round(food, 4),
            "hfce_ppp_usd_bn": round(hfce, 4),
            "aic_ppp_usd_bn": round(aic_total, 4),
            "food_ppp_usd_per_capita_year": per_capita,
        }
        if per_capita_note:
            entry["food_ppp_usd_per_capita_note"] = per_capita_note
        if spec.get("note"):
            entry["note"] = spec["note"]

        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    if inconsistent:
        print(
            "nota: %d nacao(oes) sem dado utilizavel no export: %s"
            % (len(inconsistent), ", ".join(sorted(inconsistent)))
        )

    group_medians = _group_medians(nations)

    world_food = sum(entry["food_ppp_usd_bn"] for entry in nations.values())
    world_hfce = sum(entry["hfce_ppp_usd_bn"] for entry in nations.values())
    world_aic = sum(entry["aic_ppp_usd_bn"] for entry in nations.values())
    hfce_values = [entry["share_food_hfce"] for entry in nations.values()]
    aic_values = [entry["share_food_aic"] for entry in nations.values()]

    anchors = {
        code: {
            "share_food_hfce": nations[code]["share_food_hfce"],
            "share_food_aic": nations[code]["share_food_aic"],
        }
        for code in ("USA", "NGA", "IND", "BRA", "ETH", "BGD", "SGP", "SAU")
        if code in nations
    }

    sources = [
        svc._source(
            "wb_icp2021_ppp_expenditure",
            svc.PP_NAME,
            "World Bank - International Comparison Program (ICP) 2021, DataBank "
            "(Expenditure, PPP-based, US$ billions)",
            svc.DATABANK_EMBED,
            pp_path,
            pp_sha,
            "despesa PPP por rubrica, 2021 (rubrica 1101000 = alimentos)",
        ),
        svc._source(
            "wb_countries",
            svc.WB_NAME,
            "World Bank API v2 - country list",
            svc.WB_COUNTRIES_URL,
            wb_path,
            wb_sha,
            "nome do pais -> ISO3 / regiao (mapeamento)",
        ),
    ]

    diagnostics = {
        "world_share_food_hfce_weighted": (
            round(world_food / world_hfce, 6) if world_hfce > 0.0 else None
        ),
        "world_share_food_aic_weighted": (
            round(world_food / world_aic, 6) if world_aic > 0.0 else None
        ),
        "world_median_share_food_hfce": svc._round(svc._median(hfce_values), 6),
        "world_median_share_food_aic": svc._round(svc._median(aic_values), 6),
        "distinct_nations": len(nations),
        "anchors": anchors,
        "limitations": (
            "O ICP 2021 publica HFCE (consumo final das familias) e AIC "
            "(consumo individual efetivo, inclui provisao publica). A regua do "
            "jogo e' HFCE; AIC e' publicado como secundario. O nivel PPP per "
            "capita e' auditoria e NAO entra na regra de ancora (o XGS nao tem "
            "numerario em dolar nem nivel de preco). Nacao sem linha usa a "
            "mediana do grupo de renda, declarada em `group_medians`."
        ),
    }

    payload = {
        "version": 1,
        "dataset": "food_consumption_shares",
        "source": (
            "World Bank International Comparison Program (ICP) 2021, DataBank "
            "(referencia 2021; despesa PPP por rubrica; 1101000 alimentos)"
        ),
        "url": svc.DATABANK_LANDING,
        "retrieved": RETRIEVED,
        "year": YEAR,
        "license": (
            "World Bank Open Data (CC BY 4.0); resultados do ICP 2021 sao "
            "estimativas estatisticas, nao estatisticas nacionais oficiais"
        ),
        "units": {
            "share_food_hfce": "fracao do HFCE (0..1)",
            "share_food_aic": "fracao do AIC (0..1)",
            "food_ppp_usd_bn": "bilhoes de US$ PPP de 2021",
            "hfce_ppp_usd_bn": "consumo final das familias em US$ PPP bilhoes",
            "aic_ppp_usd_bn": "consumo individual efetivo em US$ PPP bilhoes",
            "food_ppp_usd_per_capita_year": (
                "US$ PPP de 2021 por pessoa/ano (auditoria; fora da regra)"
            ),
        },
        "categories": [{
            "key": "food",
            "code": FOOD_CODE,
            "coicop": "01",
            "label": "Alimentos e bebidas nao alcoolicas",
            "basis": "household",
        }],
        "sources": sources,
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data
        ),
        "code_resolution": nation_codes.code_resolution_block(),
        "group_medians": group_medians,
        "diagnostics": diagnostics,
        "nations": nations,
    }

    print(
        "cobertura: %d/%d nacoes com dado (no_data: %d)"
        % (len(nations), len(nation_codes.game_ids()), len(no_data))
    )
    print("mediana food/HFCE por grupo de renda:")
    for group in GROUPS:
        row = group_medians[group]
        value = row["median_share_food_hfce"]
        print(
            "  %-4s n=%-3d mediana=%s"
            % (group, row["n"], "%.4f" % value if value is not None else "-")
        )
    world = diagnostics["world_share_food_hfce_weighted"]
    print("mundo (peso HFCE) food/HFCE = %s"
          % ("%.4f" % world if world is not None else "-"))
    for code, row in anchors.items():
        print("  %s: HFCE %.4f / AIC %.4f"
              % (code, row["share_food_hfce"], row["share_food_aic"]))

    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        ECO_SOURCES,
        "food_consumption_shares",
        {
            "file": os.path.basename(OUT_JSON),
            "builder": "tools/data_pipeline/build_food_consumption.py",
            "retrieved": RETRIEVED,
            "coverage": payload["coverage"]["nations_with_data"],
            "sources": sources,
        },
    )
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    print("indice de fontes: %s" % ECO_SOURCES)
    return 0


if __name__ == "__main__":
    sys.exit(main())
