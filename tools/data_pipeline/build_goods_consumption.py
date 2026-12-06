#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""G5 (ESCALA §17.4.1) — constroi
`data/definitions/economy/goods_consumption_shares.json`.

O split do orcamento `B_n` (cesta nao-servico, §13.10) por categoria de bem
NAO e inventado: vem do MESMO ICP 2021 que ja' entrega `t` e `sigma`
(`food_consumption_shares.json`, `service_consumption_shares.json`). O
pipeline e' irmao de `build_service_consumption.py` e reusa o export publico
pinado por SHA-256 no cache (`OPENGS_TMP/r6/sevcons`).

Mapa COICOP -> 16 categorias (declarado; o ICP nao desce ao produto):

  03 vestuario/calcado         -> clothes, shoes
  05 mobiliario/manutencao     -> furniture, appliances
  06 saude                     -> medicine, antibiotics, vaccines
  08 comunicacao               -> phone
  09 recreacao/cultura         -> computer, drone           (proxy: 09 e'
                                                              "actual" e ja'
                                                              entra em sigma;
                                                              o split e' do
                                                              dado)
  02 bebidas alcoolicas        -> alcohol, premium_spirits
  07 transporte                -> car (07.1), gasoline (07.2 residual)
  12 bens/servicos diversos    -> jewelry, luxury_furniture

O split DENTRO de cada rubrica usa o valor de producao mundial do G1
(`goods_production_2026.json.world_value_usd`), porque o ICP publica so' a
rubrica-mae. E' um proxy declarado (`method=production_value_split`), nunca
um numero escolhido a mao.

Cobertura: nacao do jogo sem linha ICP herda a MEDIANA DO GRUPO DE RENDA e o
registro sai `proxy`; sem grupo, fica fora (`no_data`, nunca interpolada).
2021 e' `stale` pela regra §17.1.5 (ano < 2023), declarado.

Uso:
    python tools/data_pipeline/build_goods_consumption.py           # escreve
    python tools/data_pipeline/build_goods_consumption.py --check   # so relata
    python tools/data_pipeline/build_goods_consumption.py --cache G:/opengs_tmp/r6/sevcons
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from typing import Dict, List, Optional

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import build_service_consumption as service_builder  # noqa: E402
import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "goods_consumption_shares.json"
)
ECO_SOURCES = os.path.join(ROOT, "data", "definitions", "economy", "_sources.json")
GOODS_PRODUCTION_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "goods_production_2026.json"
)
LABOR_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "labor_market_2026.json"
)

RETRIEVED = "2026-12-06"
YEAR = 2021
CACHE_SUBDIR = ("r6", "sevcons")

# Produto -> rubrica COICOP-mae. O peso dentro da rubrica vem do G1.
PRODUCTS: List[str] = [
    "clothes", "shoes", "phone", "computer", "gasoline", "medicine",
    "antibiotics", "vaccines", "furniture", "luxury_furniture",
    "appliances", "alcohol", "premium_spirits", "jewelry", "car", "drone",
]

# classes de split por rubrica; a soma e' normalizada em `_rubric_weights`.
RUBRIC_SPLITS: Dict[str, List[str]] = {
    "1103000": ["clothes", "shoes"],
    "1105000": ["furniture", "appliances"],
    "9080000": ["medicine", "antibiotics", "vaccines"],
    "1102000": ["alcohol", "premium_spirits"],
    "9110000": ["computer", "drone"],
    "9140000": ["jewelry", "luxury_furniture"],
}

COICOP_LABEL = {
    "1102000": "02 bebidas alcoolicas, tabaco",
    "1103000": "03 vestuario e calcado",
    "1105000": "05 mobiliario e manutencao do lar",
    "9080000": "06 saude (actual)",
    "1107000": "07 transporte (total)",
    "1107100": "07.1 veiculos",
    "1107300": "07.3 servicos de transporte",
    "1108000": "08 comunicacao",
    "9110000": "09 recreacao e cultura (actual)",
    "9140000": "12 bens e servicos diversos (actual)",
}


def _median(values: List[float]) -> Optional[float]:
    values = sorted(values)
    if not values:
        return None
    middle = len(values) // 2
    if len(values) % 2:
        return values[middle]
    return (values[middle - 1] + values[middle]) / 2.0


def default_cache(override: Optional[str] = None) -> str:
    if override:
        path = os.path.abspath(override)
    else:
        root = os.environ.get("OPENGS_TMP") or common.DEFAULT_TMP
        path = os.path.join(root, *CACHE_SUBDIR)
    os.makedirs(path, exist_ok=True)
    return path


def load_production_values() -> Dict[str, float]:
    if not os.path.exists(GOODS_PRODUCTION_JSON):
        raise SystemExit("G1 ausente: %s" % GOODS_PRODUCTION_JSON)
    with open(GOODS_PRODUCTION_JSON, encoding="utf-8") as fh:
        data = json.load(fh)
    values: Dict[str, float] = {}
    for key, entry in data.get("goods", {}).items():
        values[key] = max(0.0, float(entry.get("world_value_usd", 0.0)))
    missing = [p for p in PRODUCTS if values.get(p, 0.0) <= 0.0]
    if missing:
        raise SystemExit(
            "G1 sem world_value_usd para: %s" % ", ".join(sorted(missing))
        )
    return values


def rubric_weights(production: Dict[str, float]) -> Dict[str, Dict[str, float]]:
    weights: Dict[str, Dict[str, float]] = {}
    for code, products in RUBRIC_SPLITS.items():
        total = sum(production[p] for p in products)
        if total <= 0.0:
            raise SystemExit("split de %s sem valor de producao" % code)
        weights[code] = {p: production[p] / total for p in products}
    return weights


def product_expenditure(pp: Dict[str, float],
                        weights: Dict[str, Dict[str, float]]) -> Dict[str, float]:
    """Rubricas ICP -> valor atribuido a cada uma das 16 categorias."""
    def get(code: str) -> float:
        value = pp.get(code)
        return max(0.0, float(value)) if value is not None else 0.0

    out: Dict[str, float] = {}
    for code in ("1103000", "1105000", "9080000", "1102000", "9110000",
                 "9140000"):
        base = get(code)
        for product, weight in weights[code].items():
            out[product] = base * weight
    out["phone"] = get("1108000")
    out["car"] = get("1107100")
    # 07.2 (operacao do transporte pessoal: combustivel/manutencao) e' o
    # residual publicado da rubrica-mae; nao ha' linha 07.2 separada no export.
    out["gasoline"] = max(0.0, get("1107000") - get("1107100")
                          - get("1107300"))
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="nao escreve; so relata")
    parser.add_argument("--cache", default=None,
                        help="pasta dos exports (padrao OPENGS_TMP/r6/sevcons)")
    args = parser.parse_args()

    cache = default_cache(args.cache)
    pp_path, pp_sha = service_builder._databank_fetch(
        service_builder.PP_NAME, cache)
    wb_path, wb_sha = service_builder._wb_countries_fetch(cache)

    _, pp_rows = service_builder.parse_export(pp_path)
    with open(wb_path, encoding="utf-8") as fh:
        wb_payload = json.load(fh)
    name2iso = {c["name"]: c["id"] for c in wb_payload[1]}

    def iso_of(name: str) -> Optional[str]:
        return name2iso.get(name) or service_builder.NAME_ALIASES.get(name)

    iso2pp: Dict[str, Dict[str, float]] = {}
    for name, values in pp_rows.items():
        iso = iso_of(name)
        if iso:
            iso2pp[iso] = values

    with open(LABOR_JSON, encoding="utf-8") as fh:
        labor = json.load(fh)
    income_group = labor.get("income_group_by_nation", {})

    production = load_production_values()
    weights = rubric_weights(production)

    raw_nations: Dict[str, dict] = {}
    missing: List[dict] = []
    by_method: Dict[str, int] = {}

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        iso = spec["source_code"]
        pp = iso2pp.get(iso)
        if pp is None:
            missing.append({
                "nation": code,
                "source_code": iso,
                "reason": "ausente no ICP 2021 (DataBank)",
            })
            continue
        expenditure = product_expenditure(pp, weights)
        total = sum(expenditure.values())
        if not (total > 0.0):
            missing.append({
                "nation": code,
                "source_code": iso,
                "reason": "rubricas COICOP de bens ausentes/zeradas",
            })
            continue
        shares = {p: expenditure[p] / total for p in PRODUCTS}
        raw_nations[code] = {
            "year": YEAR,
            "source": "world_bank_icp_2021",
            "source_dataset": "ICP-2021-Cycle DataBank (PP.CD)",
            "income_group": income_group.get(code),
            "method": spec["method"],
            "confidence": spec["confidence"],
            "status": "stale",
            "split_method": "production_value_split",
            "basis": "household_expenditure_coicop",
            "shares": {p: round(shares[p], 9) for p in PRODUCTS},
            "expenditure_ppp_usd_bn": {
                p: round(expenditure[p], 6) for p in PRODUCTS
                if expenditure[p] > 0.0
            },
            "gross_basket_ppp_usd_bn": round(total, 6),
        }
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    # Mediana do grupo de renda por produto (fallback declarado).
    groups = ("LIC", "LMC", "UMC", "HIC", "INX")
    proxies: Dict[str, Dict[str, float]] = {}
    for group in groups:
        members = [e for e in raw_nations.values()
                   if e.get("income_group") == group]
        if not members:
            continue
        shares = {}
        for product in PRODUCTS:
            values = [float(e["shares"][product]) for e in members]
            median = _median(values)
            shares[product] = round(median, 9) if median is not None else 0.0
        total = sum(shares.values())
        if total > 0.0:
            for product in PRODUCTS:
                shares[product] = shares[product] / total
        proxies[group] = shares

    nations: Dict[str, dict] = {}
    for code, entry in raw_nations.items():
        nations[code] = entry
    no_data: List[dict] = []
    for item in missing:
        code = item["nation"]
        group = income_group.get(code)
        if group and group in proxies:
            nations[code] = {
                "year": YEAR,
                "source": "world_bank_icp_2021",
                "source_dataset": "ICP-2021-Cycle DataBank (PP.CD)",
                "income_group": group,
                "method": "proxy",
                "confidence": "low",
                "status": "proxy",
                "split_method": "group_median",
                "basis": "household_expenditure_coicop",
                "shares": dict(proxies[group]),
                "note": "mediana do grupo de renda (nunca interpolada)",
            }
        else:
            no_data.append(item)

    # Validacao: nenhuma share negativa; soma por nacao = 1 +/- 1e-6.
    for code, entry in nations.items():
        shares = entry["shares"]
        total = sum(shares.values())
        if not (abs(total - 1.0) <= 1e-6):
            print("ERRO: %s soma %r" % (code, total), file=sys.stderr)
            return 1
        for product, value in shares.items():
            if value < 0.0 or value > 1.0:
                print("ERRO: %s.%s=%r" % (code, product, value), file=sys.stderr)
                return 1

    synthetic = [e for e in raw_nations.values()
                 if max(e["shares"].values()) < 0.02 or min(
                     e["shares"].values()) < 0.0]
    diagnostics = {
        "products": PRODUCTS,
        "rubric_splits": RUBRIC_SPLITS,
        "production_value_split": {
            p: round(production[p], 4) for p in PRODUCTS
        },
        "nations_with_icp": len(raw_nations),
        "nations_proxy_group": sum(
            1 for e in nations.values() if e.get("status") == "proxy"),
        "degenerate_share_nations": [e.get("nation") for e in synthetic],
        "limitations": (
            "O ICP 2021 publica rubricas COICOP-mae; o split dentro delas usa "
            "o valor de producao mundial do G1 (proxy declarado). 06, 09 e 12 "
            "sao publicadas como 'actual' (familias + governo) e ja' entram "
            "em sigma; o recorte so-familias nao existe no release publico. "
            "07.2 (gasolina) e' o residual 07 - 07.1 - 07.3 da mesma tabela."
        ),
    }

    sources = [
        service_builder._source(
            "wb_icp2021_ppp_expenditure_goods",
            service_builder.PP_NAME,
            "World Bank - ICP 2021, DataBank (Expenditure, PPP-based, "
            "US$ billions)",
            service_builder.DATABANK_EMBED,
            pp_path,
            pp_sha,
            "despesa PPP por rubrica COICOP, 2021 (split da cesta de bens)",
        ),
        service_builder._source(
            "wb_countries_goods",
            service_builder.WB_NAME,
            "World Bank API v2 - country list",
            service_builder.WB_COUNTRIES_URL,
            wb_path,
            wb_sha,
            "nome do pais -> ISO3 (mapeamento)",
        ),
    ]

    payload = {
        "version": 1,
        "dataset": "goods_consumption_shares",
        "source": (
            "World Bank International Comparison Program (ICP) 2021, DataBank "
            "(despesa PPP por rubrica COICOP); split intra-rubrica pelo valor "
            "de producao mundial do G1 (goods_production_2026.json)"
        ),
        "url": "https://databank.worldbank.org/source/icp-2021",
        "retrieved": RETRIEVED,
        "year": YEAR,
        "license": (
            "World Bank Open Data (CC BY 4.0); resultados do ICP 2021 sao "
            "estimativas estatisticas, nao estatisticas nacionais oficiais"
        ),
        "units": {
            "shares": "fracao do gasto em bens da cesta por categoria (0..1, soma 1)",
            "expenditure_ppp_usd_bn": "bilhoes de US$ PPP de 2021 atribuidos a categoria",
        },
        "coicop": COICOP_LABEL,
        "sources": sources,
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data),
        "code_resolution": nation_codes.code_resolution_block(),
        "proxy_by_group": proxies,
        "diagnostics": diagnostics,
        "nations": nations,
    }

    print("cobertura: %d/%d nacoes (no_data: %d)"
          % (len(nations), len(nation_codes.game_ids()), len(no_data)))
    for group in groups:
        if group not in proxies:
            continue
        top = sorted(proxies[group].items(), key=lambda kv: -kv[1])[:4]
        print("  mediana %-4s %s" % (
            group, ", ".join("%s=%.3f" % (k, v) for k, v in top)))
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        ECO_SOURCES,
        "goods_consumption_shares",
        {
            "file": os.path.basename(OUT_JSON),
            "builder": "tools/data_pipeline/build_goods_consumption.py",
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
