#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""D-SERV — constroi `data/definitions/economy/service_consumption_shares.json`.

Substitui, como DADO versionado, o proxy declarado do R6b
(`kServicesShareLic/Lmc/Umc/Hic` = 0,30/0,40/0,50/0,60 em `sim_constants.h`)
pela participacao REAL de servicos no consumo por pais. O codigo de consumo
continua usando o proxy ate uma leva futura do R6b re-caracteriza-lo.

Fonte (publica, citavel, pinada por SHA-256 no JSON):

  World Bank, International Comparison Program (ICP) 2021, DataBank
  (referencia 2021; resultados publicados em maio/2024).
  https://databank.worldbank.org/source/icp-2021

  Medida usada: "Expenditure, PPP-based (US$, billions)" do relatorio
  "ICP-2021-Cycle" (id 3a11040d), ano 2021, todas as 41 rubricas. Cada share
  e a razao entre duas despesas PPP da MESMA tabela/ano — portanto e
  independente do nivel de PPP e nao mistura vintages. A tabela de "share of
  AIC" do DataBank foi baixada e conferida, mas o export publico mistura
  colunas (colspan) em parte das linhas; por isso NAO e usada como fonte.

  O builder tambem baixa a lista de paises da API do Banco Mundial
  (nome -> ISO3), apenas para mapeamento.

Composicao COICOP/ICP da cesta de SERVICOS (documentada; ver README):

  inclui  07.3 servicos de transporte (1107300)  [so familias]
  inclui  08 comunicacao (1108000)               [so familias]
  inclui  09 recreacao e cultura (9110000)       [actual]
  inclui  10 educacao (9120000)                  [actual]
  inclui  11 restaurantes e hoteis (1111000)     [so familias]
  inclui  06 saude (9080000)                     [actual]
  inclui  12 servicos diversos (9140000)         [actual]

  NAO inclui: 01 alimentos, 02 alcool/tabaco, 03 vestuario, 04 moradia/
  utilidades (9060000), 05 mobiliario, 07.1 veiculos (1107100), 13 compras
  liquidas no exterior. Moradia/utilities ficam de fora porque o modelo ja as
  trata a parte; os demais sao bens, nao servicos.

Limitacao declarada (nao inventada): o ICP 2021 publico so expoe saude,
educacao, recreacao e servicos diversos como rubricas "actual" (familias +
governo). A parte SO das familias dessas quatro nao esta no release publico;
por isso o arquivo traz DUAS leituras:

  share_total                   7 rubricas / AIC  (inclui provisao publica)
  share_total_household_hfce    so as 3 rubricas familiares / HFCE  (piso)

O proxy do R6b e uma fracao do consumo DISCRICIONARIO (sem comida e sem
moradia); o arquivo tambem traz `share_discretionary_*` nesse denominador.
Nenhuma nacao sem dado e preenchida: vai para `coverage.no_data`.

Uso:

    python tools/data_pipeline/build_service_consumption.py            # escreve
    python tools/data_pipeline/build_service_consumption.py --check    # so relata
    python tools/data_pipeline/build_service_consumption.py --cache G:/opengs_tmp/r6/sevcons

Temporarios em G:\\opengs_tmp\\r6 (OPENGS_TMP sobrescreve). Sem rede, coloque
o export e a lista de paises no cache (ver README, passo manual).
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from html.parser import HTMLParser
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import common  # noqa: E402
import nation_codes  # noqa: E402

ROOT = nation_codes.ROOT
OUT_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "service_consumption_shares.json"
)
ECO_SOURCES = os.path.join(ROOT, "data", "definitions", "economy", "_sources.json")
LABOR_JSON = os.path.join(
    ROOT, "data", "definitions", "economy", "labor_market_2026.json"
)

RETRIEVED = "2026-12-04"
YEAR = 2021
CACHE_SUBDIR = ("r6", "sevcons")

DATABANK_EMBED = (
    "https://databank.worldbank.org/embed/ICP-2021-Cycle/id/3a11040d?inf=n"
)
DATABANK_LANDING = "https://databank.worldbank.org/source/icp-2021"
DATABANK_EXPORT = (
    "https://databank.worldbank.org/AjaxServices/AjaxServiceTemplate.asmx/ExportFileTemplate"
)
DATABANK_DOWNLOAD = "https://databank.worldbank.org/AjaxDownload/FileDownloadHandler.ashx?"
WB_COUNTRIES_URL = "https://api.worldbank.org/v2/country?format=json&per_page=400"

PP_NAME = "ICP2021_expenditure_ppp_usd_bn_2021.xls"
WB_NAME = "wb_countries.json"

CLASSIFICATION = "PP.CD"
CLASSIFICATION_LABEL = "Expenditure, PPP-based (US$, billions)"

# Nomes do ICP que diferem da lista de paises da API do Banco Mundial.
# (Anguilla/Bonaire/Montserrat aparecem no ICP mas nao sao nacoes do jogo.)
NAME_ALIASES: Dict[str, str] = {
    "Somalia": "SOM",
    "Taiwan, China": "TWN",
}

# Cesta de servicos. `basis` = "household" (so familias) ou "actual"
# (familias + governo, unica forma publicada pelo ICP 2021 para a rubrica).
SERVICE_CATEGORIES: List[dict] = [
    {
        "key": "transport_services",
        "code": "1107300",
        "coicop": "07.3",
        "label": "Servicos de transporte",
        "basis": "household",
        "in_household_strict": True,
    },
    {
        "key": "communication",
        "code": "1108000",
        "coicop": "08",
        "label": "Comunicacao",
        "basis": "household",
        "in_household_strict": True,
    },
    {
        "key": "recreation_culture",
        "code": "9110000",
        "coicop": "09 (actual)",
        "label": "Recreacao e cultura",
        "basis": "actual",
        "in_household_strict": False,
    },
    {
        "key": "education",
        "code": "9120000",
        "coicop": "10 (actual)",
        "label": "Educacao",
        "basis": "actual",
        "in_household_strict": False,
    },
    {
        "key": "restaurants_hotels",
        "code": "1111000",
        "coicop": "11",
        "label": "Restaurantes e hoteis",
        "basis": "household",
        "in_household_strict": True,
    },
    {
        "key": "health",
        "code": "9080000",
        "coicop": "06 (actual)",
        "label": "Saude",
        "basis": "actual",
        "in_household_strict": False,
    },
    {
        "key": "misc_services",
        "code": "9140000",
        "coicop": "12 (actual)",
        "label": "Servicos diversos (bens e servicos)",
        "basis": "actual",
        "in_household_strict": False,
    },
]
HOUSEHOLD_SERVICE_KEYS = [
    c["key"] for c in SERVICE_CATEGORIES if c["in_household_strict"]
]

EXCLUDED_HEADINGS = [
    {"code": "1101000", "label": "Alimentos e bebidas nao alcoolicas", "reason": "bem"},
    {"code": "1102000", "label": "Bebidas alcoolicas, tabaco e narcoticos", "reason": "bem"},
    {"code": "1103000", "label": "Vestuario e calcados", "reason": "bem"},
    {"code": "9060000", "label": "Moradia, agua, eletricidade, gas e combustiveis", "reason": "moradia/utilities: ja modeladas a parte"},
    {"code": "1105000", "label": "Mobiliario e manutencao do lar", "reason": "bem"},
    {"code": "1107100", "label": "Aquisicao de veiculos", "reason": "bem duravel"},
    {"code": "1113000", "label": "Compras liquidas no exterior", "reason": "ajuste contabil"},
]

BASIS_NOTES = {
    "share_total": (
        "7 rubricas de servico (transporte servicos, comunicacao, recreacao, "
        "educacao, restaurantes/hoteis, saude, servicos diversos) divididas pelo "
        "Consumo Individual Efetivo (AIC = 9020000). Derivada das despesas PPP "
        "da MESMA tabela/ano (nao de uma tabela de share separada). Inclui "
        "provisao PUBLICA em saude/educacao/recreacao/servicos diversos, porque "
        "o ICP 2021 publica essas quatro rubricas so como 'actual' (familias + "
        "governo)."
    ),
    "share_total_household_hfce": (
        "Somente as 3 rubricas publicadas SO para as familias (servicos de "
        "transporte + comunicacao + restaurantes/hoteis) divididas pelo Consumo "
        "Final das Familias (HFCE = 9100000). E um PISO: o ICP 2021 nao publica "
        "saude/educacao/recreacao/servicos diversos so das familias."
    ),
    "share_discretionary_household_strict": (
        "Piso das 3 rubricas familiares sobre o consumo discricionario "
        "(9260000 consumo das familias sem moradia - 1101000 alimentos). E o "
        "denominador conceitual do proxy do R6b (degraus 2..4 do Maslow)."
    ),
    "share_discretionary_actual_upper": (
        "Teto: as 7 rubricas (inclui provisao publica) sobre o mesmo "
        "denominador discricionario. Pode passar de 1,0 quando a provisao "
        "publica e grande; por isso e rotulado como limite superior, nao como "
        "'share das familias'."
    ),
    "proxy_comparison": (
        "O proxy do R6b (0,30 LIC / 0,40 LMC / 0,50 UMC / 0,60 HIC) e uma "
        "fracao do consumo discricionario. A comparacao por grupo usa a mediana "
        "de `share_total` (AIC) como leitura real principal e os dois limites "
        "(piso familiar e teto actual) para mostrar a banda."
    ),
}


class _TableParser(HTMLParser):
    """Acumula tabelas -> linhas -> celulas de texto (sem lxml/bs4)."""

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.tables: List[List[List[str]]] = []
        self._rows: Optional[List[List[str]]] = None
        self._cells: Optional[List[str]] = None
        self._in_cell = False
        self._buf: List[str] = []

    def handle_starttag(self, tag: str, attrs: list) -> None:
        if tag == "table":
            self.tables.append([])
            self._rows = self.tables[-1]
        elif tag == "tr" and self._rows is not None:
            self._rows.append([])
            self._cells = self._rows[-1]
        elif tag in ("td", "th") and self._cells is not None:
            self._cells.append("")
            self._in_cell = True
            self._buf = []

    def handle_endtag(self, tag: str) -> None:
        if tag in ("td", "th") and self._in_cell:
            if self._cells:
                self._cells[-1] = " ".join("".join(self._buf).split())
            self._in_cell = False
        elif tag == "tr":
            self._cells = None

    def handle_data(self, data: str) -> None:
        if self._in_cell:
            self._buf.append(data)


def _load_pins(cache: str) -> Dict[str, dict]:
    path = os.path.join(cache, "pins.json")
    if not os.path.exists(path):
        return {}
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)


def _save_pins(cache: str, pins: Dict[str, dict]) -> None:
    path = os.path.join(cache, "pins.json")
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(pins, fh, ensure_ascii=False, indent=2, sort_keys=True)
        fh.write("\n")


def default_cache(override: Optional[str] = None) -> str:
    """Cache padrao: G:/opengs_tmp/r6/sevcons (fora do repositorio)."""
    if override:
        path = os.path.abspath(override)
    else:
        root = os.environ.get("OPENGS_TMP") or common.DEFAULT_TMP
        path = os.path.join(root, *CACHE_SUBDIR)
    os.makedirs(path, exist_ok=True)
    return path


def _databank_fetch(filename: str, cache: str) -> Tuple[str, str]:
    """Baixa o export oficial do DataBank (idempotente por SHA-256)."""
    path = os.path.join(cache, filename)
    pins = _load_pins(cache)
    expected = pins.get(filename, {}).get("sha256")
    if os.path.exists(path):
        digest = common.sha256_of(path)
        if expected and digest != expected:
            print(
                "ERRO: %s diverge do pin\n  esperado %s\n  obtido   %s"
                % (filename, expected, digest),
                file=sys.stderr,
            )
            raise SystemExit(3)
        return path, digest

    import requests  # import tardio: o modulo tambem roda em --check offline

    session = requests.Session()
    session.headers.update({"User-Agent": common.USER_AGENT})
    embed = session.get(DATABANK_EMBED, timeout=120).text

    def hidden(name: str) -> str:
        import re

        match = re.search(r'id="%s"[^>]*value="([^"]*)"' % name, embed)
        return match.group(1) if match else ""

    report_id = hidden("hdnReportID")
    selection = (
        "ddp-Classification~[Classification].[List].&[%s]"
        "^ddp-Time~[Time].[List].&[YR2021]" % CLASSIFICATION
    )
    payload = {
        "filetype": "excel",
        "ReportID": report_id,
        "ReportType": hidden("hdnReportType"),
        "IsInternal": hidden("hdnInternal"),
        "PageSelection": selection,
        "QueryParams": "Report_Name=ICP-2021-Cycle&Id=%s&inf=n" % report_id,
    }
    resp = session.post(
        DATABANK_EXPORT,
        data=json.dumps(payload),
        headers={"Content-Type": "application/json; charset=utf-8"},
        timeout=300,
    )
    try:
        download = json.loads(resp.text).get("d", "")
    except ValueError:
        download = ""
    if not download.startswith("filename"):
        raise SystemExit(
            "DataBank nao gerou o export (resposta: %s)" % resp.text[:200]
        )
    file_resp = session.get(DATABANK_DOWNLOAD + download, timeout=300)
    content = file_resp.content
    if b"<table" not in content.lower():
        raise SystemExit(
            "DataBank nao entregou a tabela (%d bytes).\n"
            "Passo manual: abra %s, Classification='%s', Time=2021, "
            "Download -> Excel, e salve como %s."
            % (len(content), DATABANK_EMBED, CLASSIFICATION_LABEL, path)
        )
    with open(path, "wb") as fh:
        fh.write(content)
    digest = common.sha256_of(path)
    pins[filename] = {
        "url": DATABANK_EMBED,
        "bytes": len(content),
        "sha256": digest,
        "classification": CLASSIFICATION,
        "year": YEAR,
        "retrieved": RETRIEVED,
    }
    _save_pins(cache, pins)
    print("  baixado %s (%d bytes, sha256 %s)" % (filename, len(content), digest[:12]))
    return path, digest


def _wb_countries_fetch(cache: str) -> Tuple[str, str]:
    """Lista de paises do Banco Mundial (nome -> ISO3), idempotente por SHA."""
    path = os.path.join(cache, WB_NAME)
    pins = _load_pins(cache)
    expected = pins.get(WB_NAME, {}).get("sha256")
    if os.path.exists(path):
        digest = common.sha256_of(path)
        if expected and digest != expected:
            raise SystemExit("ERRO: %s diverge do pin" % WB_NAME)
        return path, digest

    import requests

    resp = requests.get(
        WB_COUNTRIES_URL, headers={"User-Agent": common.USER_AGENT}, timeout=120
    )
    resp.raise_for_status()
    with open(path, "wb") as fh:
        fh.write(resp.content)
    digest = common.sha256_of(path)
    pins[WB_NAME] = {
        "url": WB_COUNTRIES_URL,
        "bytes": len(resp.content),
        "sha256": digest,
        "retrieved": RETRIEVED,
    }
    _save_pins(cache, pins)
    print("  baixado %s (%d bytes, sha256 %s)" % (WB_NAME, len(resp.content), digest[:12]))
    return path, digest


def parse_export(path: str) -> Tuple[List[str], Dict[str, Dict[str, float]]]:
    """Le a tabela HTML exportada -> (codigos das series, {pais: {codigo: valor}})."""
    parser = _TableParser()
    with open(path, encoding="utf-8") as fh:
        parser.feed(fh.read())
    tables = [table for table in parser.tables if table]
    if len(tables) < 2:
        raise SystemExit("export sem tabela de dados: %s" % path)

    header_table = tables[0]
    header_row = max(
        header_table, key=lambda row: sum(1 for cell in row if ":" in cell)
    )
    header = [cell for cell in header_row if cell]
    codes = [cell.split(":")[0] for cell in header]

    data_table = max(tables, key=len)
    rows: Dict[str, Dict[str, float]] = {}
    for row in data_table:
        if len(row) < 2:
            continue
        name = row[0].strip()
        if not name or len(name) > 80:
            continue
        values: Dict[str, float] = {}
        for index, code in enumerate(codes):
            if index + 1 >= len(row):
                break
            raw = row[index + 1].strip()
            if raw in ("", "..", "n/a", "N/A", "-"):
                continue
            try:
                values[code] = float(raw.replace(",", ""))
            except ValueError:
                continue
        if values:
            rows[name] = values
    return codes, rows


def _median(values: List[float]) -> Optional[float]:
    values = sorted(values)
    if not values:
        return None
    middle = len(values) // 2
    if len(values) % 2:
        return values[middle]
    return (values[middle - 1] + values[middle]) / 2.0


def _round(value: Optional[float], digits: int) -> Optional[float]:
    return None if value is None else round(value, digits)


def _source(source_id: str, name: str, publisher: str, url: str, path: str,
            sha: str, role: str) -> dict:
    entry = common.source_entry(source_id, name, publisher, url, RETRIEVED, path, sha)
    entry["role"] = role
    return entry


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="nao escreve; so relata")
    parser.add_argument("--cache", default=None, help="pasta dos exports (padrao OPENGS_TMP/r6/sevcons)")
    args = parser.parse_args()

    cache = default_cache(args.cache)
    pp_path, pp_sha = _databank_fetch(PP_NAME, cache)
    wb_path, wb_sha = _wb_countries_fetch(cache)

    _, pp_rows = parse_export(pp_path)

    with open(wb_path, encoding="utf-8") as fh:
        wb_payload = json.load(fh)
    name2iso = {c["name"]: c["id"] for c in wb_payload[1]}

    def iso_of(name: str) -> Optional[str]:
        return name2iso.get(name) or NAME_ALIASES.get(name)

    iso2pp: Dict[str, Dict[str, float]] = {}
    for name, values in pp_rows.items():
        iso = iso_of(name)
        if iso:
            iso2pp[iso] = values

    with open(LABOR_JSON, encoding="utf-8") as fh:
        labor = json.load(fh)
    income_group = labor.get("income_group_by_nation", {})

    nations: Dict[str, object] = {}
    no_data: List[dict] = []
    by_method: Dict[str, int] = {}
    inconsistent: List[str] = []

    for code in nation_codes.game_ids():
        spec = nation_codes.resolve(code)
        iso = spec["source_code"]
        pp = iso2pp.get(iso)
        if pp is None:
            no_data.append(
                {
                    "nation": code,
                    "source_code": iso,
                    "reason": "ausente no ICP 2021 (DataBank)",
                }
            )
            continue

        hfce = pp.get("9100000")
        aic_total = pp.get("9020000")
        household_no_housing = pp.get("9260000")
        food = pp.get("1101000")
        expenditure = {c["key"]: pp.get(c["code"]) for c in SERVICE_CATEGORIES}

        # Sanidade: se uma linha do export saiu desalinhada, a nacao vai para
        # no_data em vez de gerar um share errado.
        sane = (
            hfce is not None
            and aic_total is not None
            and household_no_housing is not None
            and food is not None
            and all(value is not None for value in expenditure.values())
            and 0.0 < hfce <= aic_total
            and 0.0 < food < hfce
            and 0.0 < household_no_housing <= aic_total
        )
        if not sane:
            inconsistent.append(code)
            no_data.append(
                {
                    "nation": code,
                    "source_code": iso,
                    "reason": "linha inconsistente no export do ICP 2021",
                }
            )
            continue

        total_expenditure = sum(expenditure.values())
        shares_aic = {
            category["key"]: expenditure[category["key"]] / aic_total
            for category in SERVICE_CATEGORIES
        }
        share_total = sum(shares_aic.values())
        strict_services = sum(expenditure[key] for key in HOUSEHOLD_SERVICE_KEYS)
        discretionary_base = household_no_housing - food

        entry: Dict[str, object] = {
            "year": YEAR,
            "source": "world_bank_icp_2021",
            "source_dataset": "ICP-2021-Cycle DataBank (PP.CD)",
            "income_group": income_group.get(code),
            "method": spec["method"],
            "confidence": spec["confidence"],
            "basis": "actual_individual_consumption",
            "share_total": round(share_total, 6),
            "share_total_household_hfce": round(strict_services / hfce, 6),
            "share_discretionary_household_strict": (
                round(strict_services / discretionary_base, 6)
                if discretionary_base > 0
                else None
            ),
            "share_discretionary_actual_upper": (
                round(total_expenditure / discretionary_base, 6)
                if discretionary_base > 0
                else None
            ),
            "shares_of_aic": {k: round(v, 6) for k, v in shares_aic.items()},
            "expenditure_ppp_usd_bn": {
                k: round(v, 4) for k, v in expenditure.items()
            },
            "hfce_ppp_usd_bn": round(hfce, 4),
            "aic_ppp_usd_bn": round(aic_total, 4),
            "household_without_housing_ppp_usd_bn": round(household_no_housing, 4),
            "food_ppp_usd_bn": round(food, 4),
        }
        if spec.get("note"):
            entry["note"] = spec["note"]
        if (
            entry.get("share_discretionary_actual_upper") is not None
            and entry["share_discretionary_actual_upper"] > 1.0
        ):
            entry["share_discretionary_actual_upper_is_upper_bound"] = True

        if not (0.0 < share_total < 1.0) or not (
            0.0 < entry["share_total_household_hfce"] < 1.0
        ):
            inconsistent.append(code)
            no_data.append(
                {
                    "nation": code,
                    "source_code": iso,
                    "reason": "share derivado fora de (0,1)",
                }
            )
            continue

        nations[code] = entry
        by_method[spec["method"]] = by_method.get(spec["method"], 0) + 1

    if inconsistent:
        print(
            "nota: %d nacao(oes) sem dado utilizavel no export: %s"
            % (len(inconsistent), ", ".join(sorted(inconsistent)))
        )

    for code, entry in nations.items():
        for key, value in entry["shares_of_aic"].items():
            if not (0.0 <= value < 1.0):
                print(
                    "ERRO: %s shares_of_aic[%s]=%s fora de [0,1)"
                    % (code, key, value),
                    file=sys.stderr,
                )
                return 1

    share_values = [e["share_total"] for e in nations.values()]
    proxy = {"LIC": 0.30, "LMC": 0.40, "UMC": 0.50, "HIC": 0.60}
    proxy_comparison: Dict[str, dict] = {}
    for group in ("LIC", "LMC", "UMC", "HIC", "INX"):
        members = [e for e in nations.values() if e.get("income_group") == group]

        def group_median(key: str) -> Optional[float]:
            values = [e[key] for e in members if e.get(key) is not None]
            return _round(_median([float(v) for v in values]), 6) if values else None

        median_total = group_median("share_total")
        proxy_comparison[group] = {
            "proxy": proxy.get(group),
            "n": len(members),
            "median_share_total": median_total,
            "median_share_total_household_hfce": group_median(
                "share_total_household_hfce"
            ),
            "median_share_discretionary_household_strict": group_median(
                "share_discretionary_household_strict"
            ),
            "median_share_discretionary_actual_upper": group_median(
                "share_discretionary_actual_upper"
            ),
            "delta_share_total_minus_proxy": (
                round(median_total - proxy[group], 6)
                if median_total is not None and group in proxy
                else None
            ),
        }

    diagnostics = {
        "share_total_stats": {
            "n": len(share_values),
            "min": round(min(share_values), 6) if share_values else None,
            "median": round(_median(share_values), 6) if share_values else None,
            "max": round(max(share_values), 6) if share_values else None,
        },
        "proxy_values": dict(proxy),
        "proxy_source": "gdextension/src/sim/sim_constants.h kServicesShare{Lic,Lmc,Umc,Hic}",
        "proxy_comparison": proxy_comparison,
        "outliers_discretionary_upper_gt_1": sum(
            1
            for e in nations.values()
            if e.get("share_discretionary_actual_upper") is not None
            and e["share_discretionary_actual_upper"] > 1.0
        ),
        "limitations": (
            "O ICP 2021 publico nao separa a parte SO das familias de saude, "
            "educacao, recreacao/cultura e servicos diversos; essas rubricas sao "
            "publicadas como 'actual' (familias + governo). share_total usa essa "
            "leitura; share_total_household_hfce e o piso so-familias das 3 "
            "rubricas publicadas. A parte privada das 4 rubricas 'actual' nao foi "
            "inventada: exigiria uma fonte que o pipeline nao possui."
        ),
    }

    sources = [
        _source(
            "wb_icp2021_ppp_expenditure",
            PP_NAME,
            "World Bank - International Comparison Program (ICP) 2021, DataBank "
            "(Expenditure, PPP-based, US$ billions)",
            DATABANK_EMBED,
            pp_path,
            pp_sha,
            "despesa PPP por rubrica, 2021",
        ),
        _source(
            "wb_countries",
            WB_NAME,
            "World Bank API v2 - country list",
            WB_COUNTRIES_URL,
            wb_path,
            wb_sha,
            "nome do pais -> ISO3 / regiao (mapeamento)",
        ),
    ]

    payload = {
        "version": 1,
        "dataset": "service_consumption_shares",
        "source": (
            "World Bank International Comparison Program (ICP) 2021, DataBank "
            "(referencia 2021; despesa PPP por rubrica)"
        ),
        "url": DATABANK_LANDING,
        "retrieved": RETRIEVED,
        "year": YEAR,
        "license": (
            "World Bank Open Data (CC BY 4.0); resultados do ICP 2021 sao "
            "estimativas estatisticas, nao estatisticas nacionais oficiais"
        ),
        "units": {
            "share_total": "fracao do AIC (0..1)",
            "share_total_household_hfce": "fracao do HFCE (0..1)",
            "shares_of_aic": "fracao do AIC por rubrica (0..1)",
            "share_discretionary_*": "fracao do consumo das familias sem moradia e sem alimentos",
            "expenditure_ppp_usd_bn": "bilhoes de US$ PPP de 2021",
            "hfce_ppp_usd_bn": "consumo final das familias em US$ PPP bilhoes",
            "aic_ppp_usd_bn": "consumo individual efetivo em US$ PPP bilhoes",
        },
        "categories": SERVICE_CATEGORIES,
        "excluded_headings": EXCLUDED_HEADINGS,
        "basis_notes": BASIS_NOTES,
        "sources": sources,
        "coverage": common.coverage_block(
            len(nation_codes.game_ids()), len(nations), by_method, no_data
        ),
        "code_resolution": nation_codes.code_resolution_block(),
        "diagnostics": diagnostics,
        "nations": nations,
    }

    print(
        "cobertura: %d/%d nacoes com dado (no_data: %d)"
        % (len(nations), len(nation_codes.game_ids()), len(no_data))
    )
    print("proxy vs mediana real por grupo de renda:")
    print("  grupo  n  proxy   mediana_share_total  delta")
    for group, row in proxy_comparison.items():
        if row["n"] == 0:
            continue
        print(
            "  %-4s  %3d  %-5s  %-18s  %s"
            % (
                group,
                row["n"],
                "%.2f" % row["proxy"] if row["proxy"] is not None else "-",
                "%.4f" % row["median_share_total"]
                if row["median_share_total"] is not None
                else "-",
                "%+.4f" % row["delta_share_total_minus_proxy"]
                if row["delta_share_total_minus_proxy"] is not None
                else "-",
            )
        )

    if args.check:
        return 0

    digest = common.write_json(OUT_JSON, payload)
    common.upsert_sources_index(
        ECO_SOURCES,
        "service_consumption_shares",
        {
            "file": os.path.basename(OUT_JSON),
            "builder": "tools/data_pipeline/build_service_consumption.py",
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
