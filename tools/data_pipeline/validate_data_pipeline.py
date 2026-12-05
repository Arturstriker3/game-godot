#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Valida as saidas do `tools/data_pipeline` sem tocar no codigo do jogo.

Checa, para cada JSON que existir:

  * cabecalho completo (`source`, `url`, `retrieved`, `sources` com `url`,
    `retrieved` e `sha256` de 64 hex);
  * cobertura coerente: `nations_total == 179`,
    `nations_with_data + nations_no_data == nations_total`;
  * nenhuma nação em `nations` sem entrada em `no_data` e vice-versa;
  * nenhum NaN/Infinity em qualquer número;
  * invariantes por dataset (soma de `share_level`, soma dos pesos de morte,
    monotonicidade da série urbana, faixas de idade esperadas).

Uso:

    python tools/data_pipeline/validate_data_pipeline.py
    python tools/data_pipeline/validate_data_pipeline.py --dataset education_attainment

Sai com código != 0 em qualquer falha (serve para CI).
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import sys
from typing import Dict, List

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
POP_DIR = os.path.join(ROOT, "data", "definitions", "population")
ECO_DIR = os.path.join(ROOT, "data", "definitions", "economy")

DATASETS = {
    "education_attainment": os.path.join(POP_DIR, "education_attainment.json"),
    "mortality_by_age_2026": os.path.join(POP_DIR, "mortality_by_age_2026.json"),
    "urban_trajectory_wup": os.path.join(POP_DIR, "urban_trajectory_wup.json"),
    "labor_market_2026": os.path.join(ECO_DIR, "labor_market_2026.json"),
    "service_consumption_shares": os.path.join(
        ECO_DIR, "service_consumption_shares.json"
    ),
    "food_consumption_shares": os.path.join(
        ECO_DIR, "food_consumption_shares.json"
    ),
    "sector_employment_2026": os.path.join(
        ECO_DIR, "sector_employment_2026.json"
    ),
}

BANDS8 = [
    "age_0_14",
    "age_15_24",
    "age_25_34",
    "age_35_44",
    "age_45_54",
    "age_55_64",
    "age_65_74",
    "age_75_plus",
]

HEX64 = re.compile(r"^[0-9a-f]{64}$")


def walk_numbers(node, path="$") -> List[tuple]:
    out = []
    if isinstance(node, dict):
        for key, value in node.items():
            out.extend(walk_numbers(value, "%s.%s" % (path, key)))
    elif isinstance(node, list):
        for index, value in enumerate(node):
            out.extend(walk_numbers(value, "%s[%d]" % (path, index)))
    elif isinstance(node, float):
        out.append((path, node))
    return out


def check_header(name: str, payload: dict, errors: List[str]) -> None:
    for key in ("version", "dataset", "source", "url", "retrieved", "sources"):
        if key not in payload:
            errors.append("%s: cabecalho sem `%s`" % (name, key))
    for src in payload.get("sources", []):
        for key in ("file", "publisher", "url", "retrieved", "sha256", "bytes"):
            if key not in src:
                errors.append("%s: fonte `%s` sem `%s`" % (name, src.get("file"), key))
        if not HEX64.match(str(src.get("sha256", ""))):
            errors.append("%s: sha256 invalido em `%s`" % (name, src.get("file")))
        if not str(src.get("url", "")).startswith("http"):
            errors.append("%s: url invalida em `%s`" % (name, src.get("file")))


def check_coverage(name: str, payload: dict, errors: List[str]) -> None:
    cov = payload.get("coverage") or {}
    total = cov.get("nations_total")
    with_data = cov.get("nations_with_data")
    no_data = cov.get("nations_no_data")
    if total != len(nation_codes.game_ids()):
        errors.append("%s: nations_total=%s (esperado 179)" % (name, total))
    if with_data is None or no_data is None or with_data + no_data != total:
        errors.append(
            "%s: cobertura incoerente (%s + %s != %s)" % (name, with_data, no_data, total)
        )
    listed = {entry["nation"] for entry in cov.get("no_data", [])}
    present = set((payload.get("nations") or {}).keys())
    if present & listed:
        errors.append("%s: nacao em `nations` e em `no_data`: %s"
                      % (name, sorted(present & listed)))
    if present | listed != set(nation_codes.game_ids()):
        errors.append("%s: nacoes do jogo nao classificadas: %s"
                      % (name, sorted(set(nation_codes.game_ids()) - present - listed)))


def check_finite(name: str, payload: dict, errors: List[str]) -> None:
    for path, value in walk_numbers(payload):
        if math.isnan(value) or math.isinf(value):
            errors.append("%s: numero nao finito em %s" % (name, path))


def check_education(name: str, payload: dict, errors: List[str]) -> None:
    for code, entry in payload["nations"].items():
        if entry.get("year") != payload.get("seed_year"):
            errors.append("%s: %s com ano != seed_year" % (name, code))
        if entry.get("estimated") is not False:
            errors.append("%s: %s deveria ter estimated=false" % (name, code))
        for band in BANDS8:
            value = entry.get(band)
            if value is None:
                continue
            if "yr_sch" not in value or value["yr_sch"] < 0:
                errors.append("%s: %s/%s sem yr_sch valido" % (name, code, band))
            share = value.get("share_level")
            if share is None:
                continue
            if len(share) != 3 or any(s < 0 for s in share):
                errors.append("%s: %s/%s share_level invalido" % (name, code, band))
            elif abs(sum(share) - 1.0) > 1e-4:
                errors.append(
                    "%s: %s/%s share_level soma %.6f" % (name, code, band, sum(share))
                )
        zero = entry.get("age_0_14")
        if zero and zero.get("yr_sch") != 0.0:
            errors.append("%s: %s faixa 0-14 deveria ter yr_sch = 0" % (name, code))


def check_mortality(name: str, payload: dict, errors: List[str]) -> None:
    for code, entry in payload["nations"].items():
        weights = entry.get("death_weight8")
        if not weights or len(weights) != 8:
            errors.append("%s: %s sem death_weight8 de 8 faixas" % (name, code))
            continue
        if any(w <= 0 for w in weights):
            errors.append("%s: %s peso de morte <= 0" % (name, code))
        e0 = entry.get("e0_wpp")
        if e0 is None or not (20.0 < e0 < 100.0):
            errors.append("%s: %s e0_wpp fora de faixa: %s" % (name, code, e0))
        total = entry.get("deaths_2026")
        if total is None or total <= 0:
            errors.append("%s: %s deaths_2026 invalido" % (name, code))


def check_urban(name: str, payload: dict, errors: List[str]) -> None:
    base = payload.get("base_year")
    last = payload.get("last_year")
    for code, entry in payload["nations"].items():
        series = entry.get("urban_share_by_year") or {}
        if str(base) not in series:
            errors.append("%s: %s sem ano-base %s" % (name, code, base))
            continue
        years = sorted(int(y) for y in series)
        if years[0] != base or years[-1] != last:
            errors.append("%s: %s serie %s..%s" % (name, code, years[0], years[-1]))
        values = [series[str(y)] for y in years]
        if any(v < 0 or v > 1 for v in values):
            errors.append("%s: %s share urbano fora de [0,1]" % (name, code))
        steps = [b - a for a, b in zip(values, values[1:])]
        if any(abs(s) > 0.02 for s in steps):
            errors.append("%s: %s salto anual > 2 p.p.: %s" % (name, code, max(steps, key=abs)))


def check_labor(name: str, payload: dict, errors: List[str]) -> None:
    for code, entry in payload["nations"].items():
        rate = entry.get("unemployment_rate")
        if rate is None:
            continue
        if not (0.0 <= rate <= 1.0):
            errors.append("%s: %s unemployment_rate fora de [0,1]: %s" % (name, code, rate))
        if entry.get("income_group") not in (
            "HIC", "UMC", "LMC", "LIC", "INX", None
        ):
            errors.append("%s: %s income_group inesperado" % (name, code))


def check_service(name: str, payload: dict, errors: List[str]) -> None:
    for code, entry in payload["nations"].items():
        if entry.get("year") != payload.get("year"):
            errors.append("%s: %s com ano != year" % (name, code))
        total = entry.get("share_total")
        if total is None or not (0.0 < total < 1.0):
            errors.append("%s: %s share_total fora de (0,1): %s" % (name, code, total))
        household = entry.get("share_total_household_hfce")
        if household is None or not (0.0 < household < 1.0):
            errors.append(
                "%s: %s share_total_household_hfce fora de (0,1): %s"
                % (name, code, household)
            )
        shares = entry.get("shares_of_aic") or {}
        if not shares:
            errors.append("%s: %s sem shares_of_aic" % (name, code))
            continue
        if abs(sum(shares.values()) - total) > 1e-4:
            errors.append(
                "%s: %s shares_of_aic soma %.6f != share_total %.6f"
                % (name, code, sum(shares.values()), total)
            )
        for key, value in shares.items():
            if not (0.0 <= value < 1.0):
                errors.append(
                    "%s: %s shares_of_aic[%s] fora de [0,1): %s"
                    % (name, code, key, value)
                )


def check_food(name: str, payload: dict, errors: List[str]) -> None:
    for code, entry in payload["nations"].items():
        if entry.get("year") != payload.get("year"):
            errors.append("%s: %s com ano != year" % (name, code))
        hfce = entry.get("share_food_hfce")
        aic = entry.get("share_food_aic")
        if hfce is None or not (0.0 < hfce < 1.0):
            errors.append("%s: %s share_food_hfce fora de (0,1): %s"
                          % (name, code, hfce))
        if aic is None or not (0.0 < aic < 1.0):
            errors.append("%s: %s share_food_aic fora de (0,1): %s"
                          % (name, code, aic))
        if hfce is not None and aic is not None and aic > hfce + 1e-6:
            errors.append(
                "%s: %s share_food_aic > share_food_hfce (AIC deveria ser o "
                "denominador maior): %s > %s" % (name, code, aic, hfce)
            )
        food = entry.get("food_ppp_usd_bn")
        hfce_bn = entry.get("hfce_ppp_usd_bn")
        aic_bn = entry.get("aic_ppp_usd_bn")
        if food is None or hfce_bn is None or aic_bn is None:
            errors.append("%s: %s sem food/hfce/aic_ppp_usd_bn" % (name, code))
        elif not (0.0 < food < hfce_bn <= aic_bn):
            errors.append(
                "%s: %s despesas fora de 0 < food < hfce <= aic: %s/%s/%s"
                % (name, code, food, hfce_bn, aic_bn)
            )
        per_capita = entry.get("food_ppp_usd_per_capita_year")
        if per_capita is not None and per_capita <= 0:
            errors.append("%s: %s food per capita <= 0: %s"
                          % (name, code, per_capita))
    groups = payload.get("group_medians") or {}
    for group in ("LIC", "LMC", "UMC", "HIC"):
        block = groups.get(group) or {}
        if not isinstance(block.get("n"), int):
            errors.append("%s: group_medians[%s] sem n" % (name, group))
            continue
        if block["n"] > 0:
            median = block.get("median_share_food_hfce")
            if median is None or not (0.0 < median < 1.0):
                errors.append("%s: group_medians[%s] mediana invalida: %s"
                              % (name, group, median))
    world = (payload.get("diagnostics") or {}).get(
        "world_share_food_hfce_weighted")
    if world is None or not (0.0 < world < 1.0):
        errors.append("%s: world_share_food_hfce_weighted invalido: %s"
                      % (name, world))


def check_sector_employment(name: str, payload: dict, errors: List[str]) -> None:
    statuses: Dict[str, int] = {}
    for code, entry in payload["nations"].items():
        shares = [entry.get("agri"), entry.get("industry"), entry.get("services")]
        if any(value is None for value in shares):
            errors.append("%s: %s sem agri/industry/services" % (name, code))
        else:
            if any(not (0.0 <= value <= 1.0) for value in shares):
                errors.append("%s: %s share de setor fora de [0,1]: %s"
                              % (name, code, shares))
            elif abs(sum(shares) - 1.0) > 1e-6:
                errors.append("%s: %s agri+industry+services = %.9f"
                              % (name, code, sum(shares)))
        status = entry.get("status")
        statuses[status] = statuses.get(status, 0) + 1
        year = entry.get("year")
        if status == "ok":
            if year is None or year < 2022:
                errors.append("%s: %s ok com year=%s" % (name, code, year))
        elif status == "stale":
            if year is None or not (2015 <= year <= 2021):
                errors.append("%s: %s stale com year=%s" % (name, code, year))
        elif status == "proxy":
            if year is not None:
                errors.append("%s: %s proxy com year observado=%s" % (name, code, year))
            group_n = entry.get("group_n")
            if not isinstance(group_n, int) or group_n < 5:
                errors.append("%s: %s proxy sem group_n >= 5: %s"
                              % (name, code, group_n))
        else:
            errors.append("%s: %s status inesperado: %s" % (name, code, status))
        share_total = entry.get("share_of_total")
        nag = entry.get("not_classified")
        for key, value in (("share_of_total", share_total),
                           ("not_classified", nag),
                           ("non_agriculture_share",
                            entry.get("non_agriculture_share"))):
            if value is not None and not (0.0 <= value <= 1.0):
                errors.append("%s: %s %s fora de [0,1]: %s"
                              % (name, code, key, value))
        if share_total is not None and nag is not None and share_total + nag > 1.0 + 1e-6:
            errors.append("%s: %s share_of_total + not_classified > 1" % (name, code))

    cov = payload.get("coverage") or {}
    declared = cov.get("by_status") or {}
    for status, count in declared.items():
        if statuses.get(status, 0) != count:
            errors.append("%s: coverage.by_status[%s]=%s != %s"
                          % (name, status, count, statuses.get(status, 0)))
    if sum(declared.values()) != len(payload["nations"]):
        errors.append("%s: by_status nao soma nations" % name)
    if cov.get("nations_with_data") != len(payload["nations"]):
        errors.append("%s: nations_with_data != len(nations)" % name)
    if cov.get("nations_usable") != declared.get("ok", 0) + declared.get("stale", 0):
        errors.append("%s: nations_usable != ok + stale" % name)
    groups = payload.get("income_group_by_nation") or {}
    if set(groups) != set(nation_codes.game_ids()):
        errors.append("%s: income_group_by_nation nao cobre as nacoes do jogo" % name)
    proxy = payload.get("proxy") or {}
    for group, block in (proxy.get("groups") or {}).items():
        values = [block.get("agri"), block.get("industry"), block.get("services")]
        if any(value is None for value in values):
            errors.append("%s: proxy %s sem mediana completa" % (name, group))
        elif abs(sum(values) - 1.0) > 1e-6:
            errors.append("%s: proxy %s mediana soma %.9f" % (name, group, sum(values)))
        if not isinstance(block.get("group_n"), int) or block["group_n"] < 5:
            errors.append("%s: proxy %s group_n < 5" % (name, group))
    global_block = proxy.get("global") or {}
    values = [global_block.get("agri"), global_block.get("industry"),
              global_block.get("services")]
    if any(value is None for value in values) or abs(sum(values) - 1.0) > 1e-6:
        errors.append("%s: proxy global invalido" % name)


CHECKS = {
    "education_attainment": check_education,
    "mortality_by_age_2026": check_mortality,
    "urban_trajectory_wup": check_urban,
    "labor_market_2026": check_labor,
    "service_consumption_shares": check_service,
    "food_consumption_shares": check_food,
    "sector_employment_2026": check_sector_employment,
}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dataset", default=None, help="valida so um dataset")
    args = ap.parse_args()

    errors: List[str] = []
    checked = 0
    for name, path in DATASETS.items():
        if args.dataset and args.dataset != name:
            continue
        if not os.path.exists(path):
            print("ausente (pulado): %s" % os.path.relpath(path, ROOT))
            continue
        with open(path, encoding="utf-8") as fh:
            payload = json.load(fh)
        checked += 1
        errors_before = len(errors)
        check_header(name, payload, errors)
        check_coverage(name, payload, errors)
        check_finite(name, payload, errors)
        CHECKS[name](name, payload, errors)
        status = "ok" if len(errors) == errors_before else "FALHA"
        print(
            "%s: %s (%d/%d nacoes)"
            % (
                name,
                status,
                payload["coverage"]["nations_with_data"],
                payload["coverage"]["nations_total"],
            )
        )

    if errors:
        print("\n%d erro(s):" % len(errors), file=sys.stderr)
        for err in errors:
            print("  - " + err, file=sys.stderr)
        return 1
    if checked == 0:
        print("nada para validar", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
