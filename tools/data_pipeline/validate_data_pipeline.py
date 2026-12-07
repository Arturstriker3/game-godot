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
    monotonicidade da série urbana, faixas de idade esperadas, shares das 16
    categorias de bens e status `ok`/`stale`/`proxy`/`no_data`).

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
    "goods_production_2026": os.path.join(
        ECO_DIR, "goods_production_2026.json"
    ),
    "ports_2026": os.path.join(ECO_DIR, "ports_2026.json"),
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
    entries = cov.get("no_data", []) or []
    # C4 (ESCALA §15.4): nacao `no_data` preenchida por PROXY declarado
    # (`proxy: true` / `proxy_status: "proxy"`) continua na lista como
    # PROVENIENCIA do preenchimento, mas NAO e' mais ausencia de dado: ela
    # entra em `nations` e nao conta em `nations_no_data` (a contagem ja'
    # publicada no coverage e' `nations_with_data=179, nations_no_data=0`).
    def _proxy_filled(entry: dict) -> bool:
        return entry.get("proxy_status") == "proxy" or entry.get("proxy") is True

    listed = {entry["nation"] for entry in entries
              if isinstance(entry, dict) and not _proxy_filled(entry)}
    filled = {entry["nation"] for entry in entries
              if isinstance(entry, dict) and _proxy_filled(entry)}
    if no_data is not None and len(listed) != no_data:
        errors.append("%s: nations_no_data=%s != %s entradas sem proxy"
                      % (name, no_data, len(listed)))
    present = set((payload.get("nations") or {}).keys())
    if present & listed:
        errors.append("%s: nacao em `nations` e em `no_data`: %s"
                      % (name, sorted(present & listed)))
    missing_proxy = filled - present
    if missing_proxy:
        errors.append("%s: proxy em `no_data` fora de `nations`: %s"
                      % (name, sorted(missing_proxy)))
    if present | listed | filled != set(nation_codes.game_ids()):
        errors.append("%s: nacoes do jogo nao classificadas: %s"
                      % (name, sorted(set(nation_codes.game_ids()) - present - listed - filled)))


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


GOODS_CATEGORIES = [
    "clothes", "shoes", "phone", "computer", "gasoline", "medicine",
    "antibiotics", "vaccines", "furniture", "luxury_furniture", "appliances",
    "alcohol", "premium_spirits", "jewelry", "car", "drone",
]
GOODS_STATUSES = ("ok", "stale", "proxy", "no_data")
GOODS_OK_MIN_YEAR = 2023
GOODS_STALE_MIN_YEAR = 2000
GROUPS5 = ("HIC", "UMC", "LMC", "LIC", "INX")


def check_goods_production(name: str, payload: dict, errors: List[str]) -> None:
    ids = set(nation_codes.game_ids())
    goods = payload.get("goods") or {}
    if set(goods) != set(GOODS_CATEGORIES):
        errors.append(
            "%s: categorias %s != 16 esperadas" % (name, sorted(goods))
        )
    coverage = payload.get("coverage") or {}
    by_category = coverage.get("by_category") or {}
    by_group = coverage.get("by_group") or {}
    group_category = coverage.get("by_group_category") or {}

    for cat in GOODS_CATEGORIES:
        block = goods.get(cat)
        if not block:
            errors.append("%s: categoria ausente `%s`" % (name, cat))
            continue
        nations = block.get("nations") or {}
        present = set(nations)
        if present != ids:
            errors.append(
                "%s/%s: nacoes faltando=%s extra=%s"
                % (name, cat, sorted(ids - present), sorted(present - ids))
            )
        counts = {status: 0 for status in GOODS_STATUSES}
        shares_sum = 0.0
        values_sum = 0.0
        for iso, record in nations.items():
            if iso not in ids:
                errors.append("%s/%s: nacao fora de nations.json: %s" % (name, cat, iso))
                continue
            value = record.get("value_usd")
            if value is None or value < 0:
                errors.append("%s/%s/%s: value_usd invalido: %s" % (name, cat, iso, value))
            else:
                values_sum += value
            share = record.get("share")
            if share is None or not (0.0 <= share <= 1.0):
                errors.append("%s/%s/%s: share fora de [0,1]: %s" % (name, cat, iso, share))
            else:
                shares_sum += share
            status = record.get("status")
            counts[status] = counts.get(status, 0) + 1
            year = record.get("year")
            if status == "ok":
                if not isinstance(year, int) or year < GOODS_OK_MIN_YEAR:
                    errors.append("%s/%s/%s: ok com year=%s" % (name, cat, iso, year))
            elif status == "stale":
                if not isinstance(year, int) or not (GOODS_STALE_MIN_YEAR <= year <= 2022):
                    errors.append("%s/%s/%s: stale com year=%s" % (name, cat, iso, year))
            elif status == "proxy":
                if record.get("group_n") is None and not record.get("proxy_reason"):
                    errors.append("%s/%s/%s: proxy sem group_n/proxy_reason" % (name, cat, iso))
                if year is not None:
                    errors.append("%s/%s/%s: proxy com year=%s" % (name, cat, iso, year))
            elif status == "no_data":
                if record.get("value_usd") not in (0, 0.0):
                    errors.append("%s/%s/%s: no_data com value_usd!=0" % (name, cat, iso))
            else:
                errors.append("%s/%s/%s: status inesperado: %s" % (name, cat, iso, status))
            export_share = record.get("export_share")
            if export_share is not None and not (0.0 <= export_share <= 1.0):
                errors.append("%s/%s/%s: export_share fora de [0,1]: %s"
                              % (name, cat, iso, export_share))
            raw = record.get("export_share_raw")
            if raw is not None and raw < 0:
                errors.append("%s/%s/%s: export_share_raw negativo" % (name, cat, iso))
            within = record.get("within_class")
            if within is not None and not (0.0 <= within <= 1.0):
                errors.append("%s/%s/%s: within_class fora de [0,1]: %s"
                              % (name, cat, iso, within))
            class_share = record.get("class_share_of_manufacturing")
            if class_share is not None and not (0.0 <= class_share <= 1.0):
                errors.append("%s/%s/%s: class_share_of_manufacturing fora de [0,1]: %s"
                              % (name, cat, iso, class_share))

        if abs(shares_sum - 1.0) > 1e-6:
            errors.append("%s/%s: shares somam %.9f" % (name, cat, shares_sum))
        world = block.get("world_value_usd")
        if world is None or world <= 0:
            errors.append("%s/%s: world_value_usd invalido: %s" % (name, cat, world))
        elif abs(world - values_sum) > 1e-6 * max(1.0, world):
            errors.append("%s/%s: world_value_usd %.3f != soma %.3f"
                          % (name, cat, world, values_sum))
        declared = block.get("status_counts") or {}
        for status in GOODS_STATUSES:
            if declared.get(status, 0) != counts[status]:
                errors.append("%s/%s: status_counts[%s]=%s != %s"
                              % (name, cat, status, declared.get(status, 0), counts[status]))
        if cat in ("luxury_furniture", "premium_spirits"):
            unit = block.get("unit_value_split") or {}
            if unit.get("method") != "unit_value_p90_global":
                errors.append("%s/%s: unit_value_split.method != unit_value_p90_global" % (name, cat))
            above = unit.get("above_share")
            if above is None or not (0.0 < above <= 1.0):
                errors.append("%s/%s: above_share invalido: %s" % (name, cat, above))
            if counts.get("proxy", 0) != len(ids):
                errors.append("%s/%s: luxury/premium deveria ser proxy em todas as nacoes" % (name, cat))
        if cat == "drone":
            if counts.get("proxy", 0) != len(ids):
                errors.append("%s/%s: drone deveria ser proxy em todas as nacoes" % (name, cat))

        declared_cat = by_category.get(cat) or {}
        for status in GOODS_STATUSES:
            if declared_cat.get(status, 0) != counts[status]:
                errors.append("%s: coverage.by_category[%s][%s]=%s != %s"
                              % (name, cat, status, declared_cat.get(status, 0), counts[status]))

    # cobertura por grupo: cada celula nacao x categoria conta uma vez
    expected_group = {group: {status: 0 for status in GOODS_STATUSES}
                      for group in GROUPS5}
    expected_group_cat: Dict[str, Dict[str, Dict[str, int]]] = {}
    income = payload.get("income_group_by_nation") or {}
    if set(income) != ids:
        errors.append("%s: income_group_by_nation nao cobre as nacoes do jogo" % name)
    for cat in GOODS_CATEGORIES:
        for iso, record in (goods.get(cat, {}).get("nations") or {}).items():
            group = income.get(iso, "INX")
            status = record.get("status")
            if group in expected_group and status in GOODS_STATUSES:
                expected_group[group][status] += 1
                expected_group_cat.setdefault(group, {}).setdefault(
                    cat, {s: 0 for s in GOODS_STATUSES}
                )[status] += 1
    for group in GROUPS5:
        declared = by_group.get(group) or {}
        for status in GOODS_STATUSES:
            if declared.get(status, 0) != expected_group[group][status]:
                errors.append("%s: coverage.by_group[%s][%s]=%s != %s"
                              % (name, group, status, declared.get(status, 0),
                                 expected_group[group][status]))
        for cat in GOODS_CATEGORIES:
            declared_cat = (group_category.get(group) or {}).get(cat) or {}
            for status in GOODS_STATUSES:
                expected = expected_group_cat.get(group, {}).get(cat, {}).get(status, 0)
                if declared_cat.get(status, 0) != expected:
                    errors.append(
                        "%s: by_group_category[%s][%s][%s]=%s != %s"
                        % (name, group, cat, status, declared_cat.get(status, 0), expected)
                    )

    total_cells = len(GOODS_CATEGORIES) * len(ids)
    if sum(sum(v.values()) for v in expected_group.values()) != total_cells:
        errors.append("%s: by_group nao soma %d celulas nacao x categoria" % (name, total_cells))

    if not payload.get("anchor_check"):
        errors.append("%s: sem anchor_check" % name)
    unit = payload.get("unit_value_split") or {}
    for kind in ("furniture", "spirits"):
        block = unit.get(kind) or {}
        cut = block.get("p90_usd_per_kg")
        if cut is None or cut <= 0:
            errors.append("%s: unit_value_split.%s sem p90 valido" % (name, kind))
    if not payload.get("verification"):
        errors.append("%s: sem bloco verification (substituicoes declaradas)" % name)


_CITY_IDS = None


def city_ids() -> set:
    global _CITY_IDS
    if _CITY_IDS is None:
        path = os.path.join(ROOT, "data", "definitions", "scenario", "cities.json")
        with open(path, encoding="utf-8") as fh:
            _CITY_IDS = {str(row["id"]) for row in json.load(fh)}
    return _CITY_IDS


def check_ports(name: str, payload: dict, errors: List[str]) -> None:
    ports = payload.get("ports") or []
    cov = payload.get("coverage") or {}
    if not ports:
        errors.append("%s: lista `ports` vazia" % name)
        return
    ids = set(nation_codes.game_ids())
    cities = city_ids()
    seen = set()
    counts = {"ok": 0, "stale": 0, "proxy": 0, "no_data": 0}
    data_counts: Dict[str, int] = {}
    cap_sum = 0.0
    throughput_sum = 0.0
    status_ok = {"ok", "stale", "proxy", "no_data"}
    data_ok = {"observed_port", "observed_country", "unknown"}
    for row in ports:
        pid = str(row.get("id") or "")
        if not pid:
            errors.append("%s: porto sem id" % name)
            continue
        if pid in seen:
            errors.append("%s: id de porto duplicado: %s" % (name, pid))
        seen.add(pid)
        for key in ("name", "nation", "landmass"):
            if not row.get(key):
                errors.append("%s/%s: campo `%s` vazio" % (name, pid, key))
        if row.get("nation") not in ids:
            errors.append("%s/%s: nacao fora de nations.json: %s"
                          % (name, pid, row.get("nation")))
        x = row.get("x")
        y = row.get("y")
        if x is None or not (0.0 <= float(x) <= 5000.0):
            errors.append("%s/%s: x fora de [0,5000]: %s" % (name, pid, x))
        if y is None or not (0.0 <= float(y) <= 2500.0):
            errors.append("%s/%s: y fora de [0,2500]: %s" % (name, pid, y))
        host = row.get("port_of")
        if host and host not in cities:
            errors.append("%s/%s: port_of nao existe em cities.json: %s"
                          % (name, pid, host))
        status = row.get("status")
        if status not in status_ok:
            errors.append("%s/%s: status inesperado: %s" % (name, pid, status))
            continue
        counts[status] += 1
        data_status = row.get("data_status")
        if data_status not in data_ok:
            errors.append("%s/%s: data_status inesperado: %s"
                          % (name, pid, data_status))
        data_counts[data_status] = data_counts.get(data_status, 0) + 1
        throughput = float(row.get("throughput_t_year") or 0.0)
        capacity = float(row.get("capacity_t_per_day") or 0.0)
        if throughput < 0 or capacity < 0:
            errors.append("%s/%s: throughput/capacidade negativos" % (name, pid))
        factor = row.get("a_n")
        if factor is not None and not (0.0 < float(factor) < 1.5):
            errors.append("%s/%s: a_n fora de (0,1.5): %s" % (name, pid, factor))
        if status == "no_data":
            if throughput != 0 or capacity != 0:
                errors.append("%s/%s: no_data com throughput/capacidade != 0"
                              % (name, pid))
            if data_status != "unknown":
                errors.append("%s/%s: no_data com data_status != unknown"
                              % (name, pid))
        elif status == "proxy":
            if row.get("proxy_reason") is None:
                errors.append("%s/%s: proxy sem proxy_reason" % (name, pid))
        else:
            expected_year = (payload.get("stale_year")
                             if status == "stale"
                             else payload.get("reference_year"))
            if row.get("throughput_reference_year") != expected_year:
                errors.append(
                    "%s/%s: %s com throughput_reference_year=%s (esperado %s)"
                    % (name, pid, status, row.get("throughput_reference_year"),
                       expected_year))
            if throughput <= 0:
                errors.append("%s/%s: %s com throughput <= 0" % (name, pid, status))
            if factor is not None:
                want = float(factor) * throughput / 365.0
                if abs(capacity - want) > 0.01:
                    errors.append(
                        "%s/%s: capacidade %.6f != a_n*R/365 %.6f"
                        % (name, pid, capacity, want))
            else:
                if capacity != 0:
                    errors.append("%s/%s: sem a_n e capacidade != 0" % (name, pid))
        cap_sum += capacity
        throughput_sum += throughput

    for status in ("ok", "stale", "proxy", "no_data"):
        declared = (cov.get("by_status") or {}).get(status, 0)
        if declared != counts[status]:
            errors.append("%s: coverage.by_status[%s]=%s != %s"
                          % (name, status, declared, counts[status]))
    for data_status, count in data_counts.items():
        declared = (cov.get("by_data_status") or {}).get(data_status, 0)
        if declared != count:
            errors.append("%s: coverage.by_data_status[%s]=%s != %s"
                          % (name, data_status, declared, count))
    if cov.get("ports_seeded") != len(ports):
        errors.append("%s: ports_seeded=%s != len(ports)=%s"
                      % (name, cov.get("ports_seeded"), len(ports)))
    if cov.get("ports_total") != len(ports) + (cov.get("ports_unmapped") or 0):
        errors.append("%s: ports_total != seeded + unmapped" % name)
    world = payload.get("world_totals") or {}
    if abs(float(world.get("seeded_capacity_t_per_day") or 0.0) - cap_sum) > 0.5:
        errors.append("%s: seeded_capacity_t_per_day nao soma os portos" % name)
    if abs(float(world.get("seeded_throughput_t_year") or 0.0)
           - throughput_sum) > 0.5:
        errors.append("%s: seeded_throughput_t_year nao soma os portos" % name)
    cross = world.get("unctad_crosscheck") or {}
    if cross.get("status") != "ok":
        errors.append("%s: UNCTAD crosscheck status=%s" % (name, cross.get("status")))
    for key in ("delta_import_pct", "delta_export_pct"):
        value = cross.get(key)
        if value is None or abs(float(value)) > 10.0:
            errors.append("%s: UNCTAD %s fora de +/-10%%: %s" % (name, key, value))
    audit = payload.get("audit") or {}
    for key in ("rotterdam", "panama", "egypt"):
        if not (audit.get(key) or {}).get("present"):
            errors.append("%s: audit.%s.present=false" % (name, key))
    if len(audit.get("top10") or []) != 10:
        errors.append("%s: audit.top10 sem 10 portos" % name)
    if not cov.get("unmapped"):
        errors.append("%s: coverage.unmapped vazio (deveria listar os fora)" % name)


def write_ports_report(path: str, name: str, payload: dict,
                       errors: List[str]) -> None:
    cov = payload.get("coverage") or {}
    report = {
        "dataset": name,
        "retrieved": payload.get("retrieved"),
        "generated_from": os.path.relpath(DATASETS[name], ROOT).replace("\\", "/"),
        "sha256_json": common_sha(DATASETS[name]),
        "sources": [
            {key: src.get(key) for key in (
                "id", "file", "publisher", "url", "retrieved", "bytes",
                "sha256", "role", "vintage", "status", "blocker",
            )}
            for src in (payload.get("sources") or [])
        ],
        "coverage": {
            "ports_total": cov.get("ports_total"),
            "ports_seeded": cov.get("ports_seeded"),
            "ports_unmapped": cov.get("ports_unmapped"),
            "nations_total": cov.get("nations_total"),
            "nations_with_data": cov.get("nations_with_data"),
            "nations_no_data": cov.get("nations_no_data"),
            "by_status": cov.get("by_status"),
            "by_data_status": cov.get("by_data_status"),
            "by_income_group": cov.get("by_income_group"),
            "by_region": cov.get("by_region"),
            "by_method": cov.get("by_method"),
            "no_data_nations": [entry.get("nation")
                                for entry in (cov.get("no_data") or [])],
            "unmapped": (cov.get("unmapped") or [])[:20],
        },
        "world_totals": payload.get("world_totals"),
        "audit": payload.get("audit"),
        "validation": {
            "ok": not errors,
            "errors": errors,
        },
    }
    folder = os.path.dirname(os.path.abspath(path))
    if folder:
        os.makedirs(folder, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(report, fh, ensure_ascii=False, indent=2, sort_keys=False)
        fh.write("\n")
    print("relatorio: %s" % path)


CHECKS = {
    "education_attainment": check_education,
    "mortality_by_age_2026": check_mortality,
    "urban_trajectory_wup": check_urban,
    "labor_market_2026": check_labor,
    "service_consumption_shares": check_service,
    "food_consumption_shares": check_food,
    "sector_employment_2026": check_sector_employment,
    "goods_production_2026": check_goods_production,
    "ports_2026": check_ports,
}


def write_coverage_report(path: str, name: str, payload: dict,
                          errors: List[str]) -> None:
    """Relatorio de cobertura publicado fora do repo (G:/opengs_tmp/...)."""
    cov = payload.get("coverage") or {}
    report = {
        "dataset": name,
        "retrieved": payload.get("retrieved"),
        "generated_from": os.path.relpath(DATASETS[name], ROOT).replace("\\", "/"),
        "sha256_json": common_sha(DATASETS[name]),
        "sources": [
            {key: src.get(key) for key in (
                "id", "file", "publisher", "url", "retrieved", "bytes",
                "sha256", "role", "vintage",
            )}
            for src in (payload.get("sources") or [])
        ],
        "coverage": {
            "nations_total": cov.get("nations_total"),
            "nations_with_data": cov.get("nations_with_data"),
            "nations_no_data": cov.get("nations_no_data"),
            "nations_by_status": cov.get("by_status"),
            "by_method": cov.get("by_method"),
            "by_category": cov.get("by_category"),
            "by_group": cov.get("by_group"),
            "by_group_category": cov.get("by_group_category"),
            "top5_by_category": cov.get("top5_by_category"),
        },
        "anchor_check": payload.get("anchor_check"),
        "unit_value_split": payload.get("unit_value_split"),
        "validation": {
            "ok": not errors,
            "errors": errors,
        },
        "needs_verification": payload.get("verification"),
    }
    folder = os.path.dirname(os.path.abspath(path))
    if folder:
        os.makedirs(folder, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(report, fh, ensure_ascii=False, indent=2, sort_keys=False)
        fh.write("\n")
    print("relatorio: %s" % path)


def common_sha(path: str) -> str:
    import hashlib

    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dataset", default=None, help="valida so um dataset")
    ap.add_argument("--report", default=None,
                    help="grava relatorio de cobertura do goods_production_2026")
    ap.add_argument("--ports-report", default=None,
                    help="grava relatorio de cobertura do ports_2026")
    args = ap.parse_args()

    errors: List[str] = []
    checked = 0
    goods_payload = None
    goods_errors: List[str] = []
    ports_payload = None
    ports_errors: List[str] = []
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
        if name == "goods_production_2026":
            goods_payload = payload
            goods_errors = errors[errors_before:]
        if name == "ports_2026":
            ports_payload = payload
            ports_errors = errors[errors_before:]

    if args.report and goods_payload is not None:
        write_coverage_report(args.report, "goods_production_2026",
                              goods_payload, goods_errors)
    if args.ports_report and ports_payload is not None:
        write_ports_report(args.ports_report, "ports_2026",
                           ports_payload, ports_errors)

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
