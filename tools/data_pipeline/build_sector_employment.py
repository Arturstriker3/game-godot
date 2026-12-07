#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""ESCALA leva 3 - constroi `data/definitions/economy/sector_employment_2026.json`.

Uma fonte publica, citavel e pinada por SHA-256 (ESCALA_desenho.md §11.1):

  ilostat   ILOSTAT (OIT), indicador `EMP_TEMP_SEX_ECO_NB_A` - emprego por
            sexo e atividade economica, estimativas modeladas da OIT (milhares
            de pessoas). API publica do ILOSTAT (rplumber); uma linha por
            ref_area/sexo/classe/ano.
            https://ilostat.ilo.org/  (https://rplumber.ilo.org/data/)
            Uso: sexo `SEX_T`; setores `ECO_SECTOR_AGR`, `ECO_SECTOR_IND`,
            `ECO_SECTOR_SER` (+ `ECO_SECTOR_TOTAL`/`ECO_SECTOR_NAG` so para
            diagnostico). ANO MAIS RECENTE por nacao em que os tres setores
            existem, dentro da janela 2015-2025 (publicado em `year`).

Regras (§11.1):

  * `status`: `ok` (year >= 2022), `stale` (2015-2021), `proxy` (< 2015 ou
    serie sem os tres setores). Nacao sem nenhum ano completo -> `no_data`,
    fora de `nations` (nunca interpolada);
  * `agri/industry/services` = setor / (agr + ind + ser), fecham em 1 por
    construcao (o servico absorve o residuo do arredondamento);
  * `not_classified` = `ECO_SECTOR_X` / total (residuo quando X falta). O
    `ECO_SECTOR_NAG` do arquivo e o agregado NAO-AGRICOLA (AGR + NAG = TOTAL),
    nao "nao classificado"; ele sai como `non_agriculture_share` (diagnostico);
  * `proxy` = mediana das shares observadas do grupo de renda na amostra
    `ok` (group_median); grupo com < 5 observacoes ou `INX` -> mediana
    global; `proxy_parent` (SOL) usa o pais-mae (SOM), declarado. As
    medianas sao renormalizadas para fechar em 1 e as cruas ficam no bloco
    `proxy`;
  * o grupo de renda vem de `labor_market_2026.json`
    (`income_group_by_nation`), nunca de uma segunda tabela;
  * `anchor_check` compara USA/NGA/IND/BRA/DEU com as ancoras v1 de
    `sector_employment.json` - so relatorio, nunca sobrescreve.

Uso:

    python tools/data_pipeline/build_sector_employment.py [--check] [--cache DIR]
"""

from __future__ import annotations

import argparse
import csv
import os
import statistics
import sys
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
ECO_DIR = os.path.join(ROOT, "data", "definitions", "economy")
OUT_JSON = os.path.join(ECO_DIR, "sector_employment_2026.json")
SOURCES_INDEX = os.path.join(ECO_DIR, "_sources.json")
LABOR_JSON = os.path.join(ECO_DIR, "labor_market_2026.json")
V1_JSON = os.path.join(ECO_DIR, "sector_employment.json")

RETRIEVED = "2026-12-04"

ILO_URL = (
    "https://rplumber.ilo.org/data/indicator/"
    "?id=EMP_TEMP_SEX_ECO_NB_A&type=code&format=.csv&lang=en"
)
ILO_NAME = "ilostat_EMP_TEMP_SEX_ECO_NB_A.csv"
ILO_PUBLISHER = "ILOSTAT (International Labour Organization)"
ILO_LANDING = "https://ilostat.ilo.org/"
# vintage de controle do §11.1.1 (04/12/2026); trocar o pin e decisao explicita
ILO_SHA256 = "7ee93c023443e913100bb1b766859c9c3ae7f0bab0149f3e78b50c69f993d1ea"

INDICATOR = "EMP_TEMP_SEX_ECO_NB_A"
# o campo `indicator` do CSV publicado sai sem o sufixo `_A`
INDICATOR_FILE = "EMP_TEMP_SEX_ECO_NB"
SEX = "SEX_T"

AGR = "ECO_SECTOR_AGR"
IND = "ECO_SECTOR_IND"
SER = "ECO_SECTOR_SER"
TOTAL = "ECO_SECTOR_TOTAL"
NAG = "ECO_SECTOR_NAG"  # agregado nao-agricola (AGR + NAG = TOTAL), NAO "nao classificado"
NAG_X = "ECO_SECTOR_X"  # "nao classificado" de fato
SECTORS = (AGR, IND, SER)
DIAGNOSTIC = (TOTAL, NAG, NAG_X)

YEAR_MIN = 2015
YEAR_MAX = 2025
OK_MIN_YEAR = 2022
PROXY_MIN_GROUP_N = 5
CACHE_SUBDIR = ("r6", "ilo_sector")

ANCHOR_NATIONS = ("USA", "NGA", "IND", "BRA", "DEU")


def default_cache() -> str:
    root = os.environ.get("OPENGS_TMP") or common.DEFAULT_TMP
    return os.path.join(root, *CACHE_SUBDIR)


def read_ilostat(path: str) -> Dict[str, Dict[Tuple[int, str], Tuple[float, str]]]:
    """{ref_area: {(ano, classif1): (valor_milhares, obs_status)}}"""
    by: Dict[str, Dict[Tuple[int, str], Tuple[float, str]]] = {}
    with open(path, encoding="utf-8-sig", newline="") as fh:
        for row in csv.DictReader(fh):
            if row.get("sex") != SEX:
                continue
            if not (row.get("indicator") or "").startswith(INDICATOR_FILE):
                continue
            classif = row.get("classif1")
            if classif not in SECTORS + DIAGNOSTIC:
                continue
            raw = (row.get("obs_value") or "").strip()
            if not raw:
                continue
            try:
                year = int(float(row["time"]))
                value = float(raw)
            except (TypeError, ValueError):
                continue
            if year > YEAR_MAX:
                continue  # janela aceita termina em 2025
            code = (row.get("ref_area") or "").strip()
            by.setdefault(code, {})[(year, classif)] = (
                value,
                (row.get("obs_status") or "").strip(),
            )
    return by


def latest_complete(series: Dict[Tuple[int, str], Tuple[float, str]]) -> Optional[dict]:
    """Ano mais recente (<= 2025) com os tres setores; total/nag se houver."""
    years = sorted({year for (year, _classif) in series})
    for year in reversed(years):
        pairs = {classif: series.get((year, classif)) for classif in SECTORS}
        if any(value is None for value in pairs.values()):
            continue
        values = {classif: pairs[classif][0] for classif in SECTORS}
        if sum(values.values()) <= 0:
            continue
        total = series.get((year, TOTAL))
        nag = series.get((year, NAG))
        nag_x = series.get((year, NAG_X))
        return {
            "year": year,
            "values": values,
            "total": total[0] if total else None,
            "nag": nag[0] if nag else None,
            "nag_x": nag_x[0] if nag_x else None,
            "obs_status": pairs[AGR][1],
        }
    return None


def closed_shares(values: Dict[str, float]) -> Tuple[float, float, float]:
    """Shares dos tres setores fechando em 1 (servico absorve o residuo)."""
    base = values[AGR] + values[IND] + values[SER]
    agri = round(values[AGR] / base, 6)
    industry = round(values[IND] / base, 6)
    return agri, industry, round(1.0 - agri - industry, 6)


def ratio(numerator: Optional[float], denominator: Optional[float]) -> Optional[float]:
    if numerator is None or denominator is None or denominator <= 0:
        return None
    return round(numerator / denominator, 6)


def not_classified_share(row: dict) -> Optional[float]:
    """ECO_SECTOR_X / total; na ausencia de X, o residuo total-(agr+ind+ser).

    `ECO_SECTOR_NAG` NAO e "nao classificado": no arquivo AGR + NAG = TOTAL
    (agregado nao-agricola). O nao classificado de fato e `ECO_SECTOR_X`.
    """
    total = row["total"]
    if total is None or total <= 0:
        return None
    if row["nag_x"] is not None:
        return round(row["nag_x"] / total, 6)
    residual = total - (row["values"][AGR] + row["values"][IND] + row["values"][SER])
    if residual < -1e-6 * total:
        return None
    return round(max(residual, 0.0) / total, 6)


def median_or_none(values: List[Optional[float]]) -> Tuple[Optional[float], int]:
    clean = [value for value in values if value is not None]
    if not clean:
        return None, 0
    return round(statistics.median(clean), 6), len(clean)


def load_income_groups() -> Dict[str, str]:
    import json

    with open(LABOR_JSON, encoding="utf-8") as fh:
        labor = json.load(fh)
    groups = labor.get("income_group_by_nation") or {}
    if not groups:
        raise SystemExit(
            "ERRO: %s sem `income_group_by_nation` (grupo de renda e D3)"
            % os.path.relpath(LABOR_JSON, ROOT)
        )
    return groups


def load_v1_anchors() -> Dict[str, dict]:
    import json

    if not os.path.exists(V1_JSON):
        return {}
    with open(V1_JSON, encoding="utf-8") as fh:
        payload = json.load(fh)
    out: Dict[str, dict] = {}
    for anchor in payload.get("anchors") or []:
        tag = anchor.get("tag")
        if not tag:
            continue
        out[tag] = {
            "agriculture": anchor.get("agriculture"),
            "industry": anchor.get("industry"),
            "informal": anchor.get("informal"),
        }
    return out


def group_medians(sample: List[dict]) -> dict:
    """Medianas por setor de uma amostra ok, renormalizadas para fechar em 1."""
    agri_raw, _n = median_or_none([s["agri"] for s in sample])
    ind_raw, _n = median_or_none([s["industry"] for s in sample])
    ser_raw, _n = median_or_none([s["services"] for s in sample])
    agri = ind = ser = None
    if agri_raw is not None and ind_raw is not None and ser_raw is not None:
        base = agri_raw + ind_raw + ser_raw
        if base > 0:
            agri = round(agri_raw / base, 6)
            ind = round(ind_raw / base, 6)
            ser = round(1.0 - agri - ind, 6)
    share_of_total, n_share = median_or_none([s["share_of_total"] for s in sample])
    not_classified, n_nag = median_or_none([s["not_classified"] for s in sample])
    non_agriculture, n_nag_aggr = median_or_none(
        [s["non_agriculture_share"] for s in sample]
    )
    return {
        "group_n": len(sample),
        "group_years": sorted({s["year"] for s in sample}),
        "agri": agri,
        "industry": ind,
        "services": ser,
        "median_shares_raw": {
            "agri": agri_raw,
            "industry": ind_raw,
            "services": ser_raw,
        },
        "share_of_total": share_of_total,
        "share_of_total_n": n_share,
        "not_classified": not_classified,
        "not_classified_n": n_nag,
        "non_agriculture_share": non_agriculture,
        "non_agriculture_n": n_nag_aggr,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true", help="nao escreve; reporta cobertura")
    ap.add_argument("--cache", default=None)
    args = ap.parse_args()

    cache = common.cache_dir(args.cache or default_cache())
    ilo_path, ilo_sha = common.fetch(ILO_URL, ILO_NAME, cache, forced_sha=ILO_SHA256)
    series_by_area = read_ilostat(ilo_path)
    income = load_income_groups()
    ids = nation_codes.game_ids()

    # 1) observado: ano mais recente completo por nacao (com a resolucao de codigo)
    observed: Dict[str, dict] = {}
    no_data: List[dict] = []
    for code in ids:
        spec = nation_codes.resolve(code)
        source_code = spec["source_code"]
        row = latest_complete(series_by_area.get(source_code, {}))
        group = income.get(code) or ("LIC" if code == "SOL" else "INX")
        if spec["method"] == "proxy_parent" and group == "INX":
            group = income.get(source_code, "INX")
        if row is None:
            no_data.append(
                {
                    "nation": code,
                    "source_code": source_code,
                    "reason": (
                        "ILOSTAT sem ano com ECO_SECTOR_AGR/IND/SER para %s"
                        % source_code
                    ),
                }
            )
            continue
        agri, industry, services = closed_shares(row["values"])
        observed[code] = {
            "agri": agri,
            "industry": industry,
            "services": services,
            "share_of_total": ratio(row["values"][SER], row["total"]),
            "not_classified": not_classified_share(row),
            "non_agriculture_share": ratio(row["nag"], row["total"]),
            "year": row["year"],
            "observed_year": None,
            "group": group,
            "source_code": source_code,
            "obs_status": row["obs_status"],
            "note": spec.get("note"),
            "employment_thousands": {
                "agriculture": row["values"][AGR],
                "industry": row["values"][IND],
                "services": row["values"][SER],
                "total": row["total"],
                "not_classified": row["nag"],
            },
        }

    # 2) amostra ok (>= 2022), uma observacao por ref_area (SOL nao duplica SOM)
    ok_sample: Dict[str, dict] = {}
    for code, entry in observed.items():
        if entry["year"] < OK_MIN_YEAR:
            continue
        if entry["source_code"] in ok_sample:
            continue
        ok_sample[entry["source_code"]] = {
            "agri": entry["agri"],
            "industry": entry["industry"],
            "services": entry["services"],
            "share_of_total": entry["share_of_total"],
            "not_classified": entry["not_classified"],
            "non_agriculture_share": entry["non_agriculture_share"],
            "year": entry["year"],
            "group": entry["group"],
        }
    sample_list = list(ok_sample.values())
    global_median = group_medians(sample_list)
    medians: Dict[str, dict] = {}
    for group in ("HIC", "UMC", "LMC", "LIC", "INX"):
        members = [s for s in sample_list if s["group"] == group]
        if members:
            medians[group] = group_medians(members)

    # 3) entrada por nacao
    nations: Dict[str, dict] = {}
    by_status: Dict[str, int] = {}
    by_method: Dict[str, int] = {}
    for code, entry in observed.items():
        spec = nation_codes.resolve(code)
        year = entry["year"]
        if spec["method"] == "proxy_parent" and code == "SOL":
            status = "ok" if year >= OK_MIN_YEAR else ("stale" if year >= YEAR_MIN else "proxy")
        elif year >= OK_MIN_YEAR:
            status = "ok"
        elif year >= YEAR_MIN:
            status = "stale"
        else:
            status = "proxy"

        payload: Dict[str, object] = {
            "agri": entry["agri"],
            "industry": entry["industry"],
            "services": entry["services"],
            "share_of_total": entry["share_of_total"],
            "not_classified": entry["not_classified"],
            "non_agriculture_share": entry["non_agriculture_share"],
            "year": year,
            "status": status,
            "method": spec["method"],
            "group": entry["group"],
            "group_n": None,
            "source": "ILOSTAT %s" % INDICATOR,
            "confidence": spec["confidence"] if status != "proxy" else "low",
            "employment_thousands": entry["employment_thousands"],
        }
        if entry["obs_status"]:
            payload["obs_status"] = entry["obs_status"]
        if entry["note"]:
            payload["note"] = entry["note"]

        if status == "stale":
            payload["confidence"] = "medium"

        # serie pre-2015 (ou sem os tres setores): vira proxy declarado
        if status == "proxy":
            base = medians.get(entry["group"])
            if base is None or base["group_n"] < PROXY_MIN_GROUP_N:
                base = global_median
                method = "global_median"
            else:
                method = "group_median"
            payload.update(
                {
                    "agri": base["agri"],
                    "industry": base["industry"],
                    "services": base["services"],
                    "share_of_total": base["share_of_total"],
                    "not_classified": base["not_classified"],
                    "non_agriculture_share": base["non_agriculture_share"],
                    "year": None,
                    "observed_year": year,
                    "method": method,
                    "group_n": base["group_n"],
                    "source": "ILOSTAT %s/%s" % (INDICATOR, entry["group"]),
                    "confidence": "low",
                    "employment_thousands": None,
                    "note": (
                        "ultimo ano com os tres setores: %d (fora da janela %d-%d); "
                        "proxy declarado pela mediana do grupo %s"
                        % (year, YEAR_MIN, YEAR_MAX, entry["group"])
                    ),
                }
            )
            if code == "CHN":
                payload["note"] += (
                    "; depois de 2000 a ILOSTAT publica so agricultura + agregado "
                    "nao-agricola (NAG), sem IND/SER separados"
                )
            payload.pop("obs_status", None)

        nations[code] = payload
        by_status[status] = by_status.get(status, 0) + 1
        by_method[payload["method"]] = by_method.get(payload["method"], 0) + 1

    # C4 (ESCALA §15.4): as nacoes SEM nenhum ano completo recebem a MESMA
    # regra de proxy declarada do arquivo (mediana do grupo, renormalizada;
    # < PROXY_MIN_GROUP_N ou INX -> mediana global). A linha entra em `nations`
    # como status=proxy e a flag `proxy` fica no diagnostico - nenhum numero
    # novo e' inventado. E' o que faz KNA/DMA/LBY etc. serem semeados no
    # day0_realistic em vez do `continue` de no_data.
    proxy_fill: List[dict] = []
    for entry in no_data:
        code = entry["nation"]
        group = income.get(code) or ("LIC" if code == "SOL" else "INX")
        base = medians.get(group)
        method = "group_median"
        if base is None or base["group_n"] < PROXY_MIN_GROUP_N:
            base = global_median
            method = "global_median"
        nations[code] = {
            "agri": base["agri"],
            "industry": base["industry"],
            "services": base["services"],
            "share_of_total": base["share_of_total"],
            "not_classified": base["not_classified"],
            "non_agriculture_share": base["non_agriculture_share"],
            "year": None,
            "status": "proxy",
            "method": method,
            "group": group,
            "group_n": base["group_n"],
            "source": "ILOSTAT %s/%s" % (INDICATOR, group),
            "confidence": "low",
            "employment_thousands": None,
            "proxy": True,
            "note": (
                "no_data setorial (nenhum ano com AGR/IND/SER); proxy declarado "
                "pela mediana %s %s, renormalizada para fechar em 1"
                % (
                    "do grupo" if method == "group_median" else "global",
                    group,
                )
            ),
        }
        by_status["proxy"] = by_status.get("proxy", 0) + 1
        by_method[method] = by_method.get(method, 0) + 1
        entry["proxy"] = True
        entry["proxy_status"] = "proxy"
        entry["proxy_method"] = method
        entry["proxy_group"] = group
        proxy_fill.append({"nation": code, "group": group, "method": method})

    total_ids = len(ids)
    usable = by_status.get("ok", 0) + by_status.get("stale", 0)

    # 4) anchor check contra as ancoras v1 (so relatorio)
    v1 = load_v1_anchors()
    anchor_check: Dict[str, object] = {
        "rule": (
            "apenas relatorio: compara com as ancoras v1 de sector_employment.json; "
            "nunca sobrescreve o arquivo v1"
        ),
        "reference": "data/definitions/economy/sector_employment.json",
        "nations": {},
    }
    for code in ANCHOR_NATIONS:
        entry = nations.get(code)
        old = v1.get(code)
        if entry is None or old is None:
            anchor_check["nations"][code] = {"status": "unavailable"}
            continue
        old_agri = old.get("agriculture")
        old_industry = old.get("industry")
        old_services = None
        if old_agri is not None and old_industry is not None:
            old_services = round(1.0 - old_agri - old_industry, 6)
        anchor_check["nations"][code] = {
            "v1": {
                "agriculture": old_agri,
                "industry": old_industry,
                "services_implied": old_services,
                "informal": old.get("informal"),
            },
            "ilo": {
                "agri": entry["agri"],
                "industry": entry["industry"],
                "services": entry["services"],
                "year": entry["year"] if entry.get("status") != "proxy" else entry.get("observed_year"),
                "status": entry["status"],
            },
            "delta": {
                "agri": None
                if old_agri is None
                else round((entry["agri"] or 0.0) - old_agri, 6),
                "industry": None
                if old_industry is None
                else round((entry["industry"] or 0.0) - old_industry, 6),
                "services": None
                if old_services is None
                else round((entry["services"] or 0.0) - old_services, 6),
            },
        }

    payload = {
        "version": 1,
        "dataset": "sector_employment_2026",
        "source": (
            "ILOSTAT EMP_TEMP_SEX_ECO_NB_A (emprego por sexo e atividade economica, "
            "estimativas modeladas, milhares) + grupos de renda de labor_market_2026.json"
        ),
        "url": ILO_LANDING,
        "retrieved": RETRIEVED,
        "units": {
            "agri": "fracao do emprego nos tres setores (0..1, fecham em 1)",
            "industry": "fracao do emprego nos tres setores (0..1, fecham em 1)",
            "services": "fracao do emprego nos tres setores (0..1, fecham em 1)",
            "share_of_total": "servico / emprego total publicado (0..1)",
            "not_classified": (
                "ECO_SECTOR_X / total publicado, ou o residuo total-(agr+ind+ser) "
                "quando X falta (0..1)"
            ),
            "non_agriculture_share": (
                "ECO_SECTOR_NAG / total publicado (0..1); NAG e o agregado "
                "nao-agricola da ILOSTAT, NAO 'nao classificado' - diagnostico"
            ),
            "year": "ano da observacao usada (null no proxy por grupo)",
            "observed_year": "ultimo ano com os tres setores, quando virou proxy",
            "employment_thousands": "milhares de pessoas, como publicado",
            "group": "HIC | UMC | LMC | LIC | INX (nao classificado)",
        },
        "selection": {
            "indicator": INDICATOR,
            "indicator_file_value": INDICATOR_FILE,
            "sex": SEX,
            "sectors": [AGR, IND, SER],
            "diagnostic_classif": [TOTAL, NAG, NAG_X],
            "year_window": [YEAR_MIN, YEAR_MAX],
            "year_rule": (
                "ano mais recente <= 2025 com os tres setores; publicado em `year`"
            ),
            "status_rule": {
                "ok": "year >= %d" % OK_MIN_YEAR,
                "stale": "%d-%d" % (YEAR_MIN, OK_MIN_YEAR - 1),
                "proxy": "< %d ou serie sem os tres setores" % YEAR_MIN,
            },
            "share_rule": "setor / (agr + ind + ser); servico absorve o residuo do arredondamento",
            "not_classified_rule": (
                "ECO_SECTOR_X / total; sem X, residuo total-(agr+ind+ser). "
                "ECO_SECTOR_NAG nao e 'nao classificado': no arquivo AGR + NAG = TOTAL"
            ),
        },
        "sources": [
            dict(
                common.source_entry(
                    "ilostat_emp_sector",
                    ILO_NAME,
                    ILO_PUBLISHER,
                    ILO_URL,
                    RETRIEVED,
                    ilo_path,
                    ilo_sha,
                ),
                role="emprego por setor, ambos os sexos (milhares)",
            )
        ],
        "income_reference": {
            "file": "labor_market_2026.json",
            "field": "income_group_by_nation",
            "note": "mesma classificacao do Banco Mundial usada em D3; nenhuma segunda tabela",
        },
        "coverage": {
            "nations_total": total_ids,
            "nations_with_data": len(nations),
            "nations_no_data": total_ids - len(nations),
            "nations_usable": usable,
            "nations_observed": total_ids - len(proxy_fill),
            "by_status": by_status,
            "by_method": by_method,
            "no_data": no_data,
            "proxy_fill": proxy_fill,
        },
        "income_group_by_nation": {code: income.get(code, "INX") for code in ids},
        "proxy": {
            "rule": (
                "mediana das shares observadas do grupo de renda na amostra ok "
                "(year >= %d), renormalizada para fechar em 1; < %d observacoes "
                "ou INX -> mediana global" % (OK_MIN_YEAR, PROXY_MIN_GROUP_N)
            ),
            "min_group_n": PROXY_MIN_GROUP_N,
            "sample": (
                "uma observacao por ref_area ILOSTAT com os tres setores em ano ok; "
                "SOL->SOM nao duplica a observacao da Somalia"
            ),
            "groups": medians,
            "global": global_median,
        },
        "anchor_check": anchor_check,
        "code_resolution": nation_codes.code_resolution_block(),
        "nations": nations,
    }

    print(
        "cobertura: ok=%d stale=%d proxy=%d no_data=%d proxy_fill=%d "
        "(bruta %d/%d; usavel %d)"
        % (
            by_status.get("ok", 0),
            by_status.get("stale", 0),
            by_status.get("proxy", 0),
            len(no_data),
            len(proxy_fill),
            len(nations),
            total_ids,
            usable,
        )
    )
    for group in ("HIC", "UMC", "LMC", "LIC", "INX"):
        block = medians.get(group)
        if block:
            print(
                "mediana %s n=%d: agri=%s industry=%s services=%s"
                % (group, block["group_n"], block["agri"], block["industry"],
                   block["services"])
            )
    for code, block in anchor_check["nations"].items():
        if block.get("status") == "unavailable":
            print("anchor %s: indisponivel" % code)
            continue
        print(
            "anchor %s: v1 ser=%s -> ilo ser=%s (ano %s, %s)"
            % (
                code,
                block["v1"]["services_implied"],
                block["ilo"]["services"],
                block["ilo"]["year"],
                block["ilo"]["status"],
            )
        )
    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        SOURCES_INDEX,
        "sector_employment_2026",
        {
            "file": os.path.basename(OUT_JSON),
            "builder": "tools/data_pipeline/build_sector_employment.py",
            "retrieved": RETRIEVED,
            "coverage": payload["coverage"]["nations_with_data"],
            "sources": payload["sources"],
        },
    )
    print("escrito: %s" % OUT_JSON)
    print("sha256(json): %s" % digest)
    print("indice de fontes: %s" % SOURCES_INDEX)
    return 0


if __name__ == "__main__":
    sys.exit(main())
