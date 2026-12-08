"""Gera `data/definitions/energy/state_ownership_2026.json`.

Desenho: `private_plants_design.md` §3.1/§3.2. Nao existe serie publica
verificavel de participacao estatal no setor eletrico por pais no acervo do
repositorio (`ownership_baseline.json`: `soe_share` nulo para as 179 nacoes).
O mix do dia 0 e' um DEFAULT DECLARADO uniforme, ancorado no unico numero
global defensavel: IEA (2016), Fig. 6.1, capacidade mundial de 2012.

    (0,42 * 3.702 + 0,60 * 1.980) / (3.702 + 1.980) = 48,27%

Nenhum percentual por pais e' estimado. Nacoes com presenca estatal documentada
no setor eletrico (`state_sectors` do baseline) recebem `documented_state_power`
e o `source_ref` do arquivo; SAU e' `documented_partial` porque a referencia
disponivel e' da Aramco, nao da Saudi Electricity.

Uso:
    python tools/data/energy/build_state_ownership.py
"""

from __future__ import annotations

import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
DEFS = os.path.join(ROOT, "data", "definitions")
COMPANIES = os.path.join(DEFS, "energy", "companies.json")
BASELINE = os.path.join(DEFS, "economy", "ownership_baseline.json")
OUT = os.path.join(DEFS, "energy", "state_ownership_2026.json")

SCHEMA = 1
STATE_SHARE = 0.483
ANCHOR = {
    "state_share_capacity": STATE_SHARE,
    "title": ("IEA (2016), Energy, Climate Change and Environment: 2016 "
              "Insights, Fig. 6.1"),
    "reference_period": "2012 (capacidade mundial)",
    "derivation": ("0.42*3702 + 0.60*1980 = 2742.84 GW estatais; "
                   "/ (3702+1980) = 0.4827"),
    "per_country": False,
    "license": "citation_only (IEA; nenhuma base redistribuida)",
}
# Palavras que declaram presenca estatal no setor eletrico no baseline.
POWER_KEYWORDS = ("power", "utility", "utilities", "electric")
# SAU: o baseline cita a Saudi Electricity como estatal/PIF, mas a unica
# referencia versionada e' da Aramco -> presenca documentada PARCIAL.
PARTIAL_NATIONS = {"SAU"}


def read_json(path):
    with open(path, encoding="utf-8-sig") as handle:
        return json.load(handle)


def documented_power(row):
    sectors = row.get("state_sectors") or []
    text = " ".join(str(item).lower() for item in sectors)
    return any(keyword in text for keyword in POWER_KEYWORDS)


def main() -> int:
    companies = read_json(COMPANIES)
    baseline = read_json(BASELINE)
    nation_tags = sorted((companies.get("nations") or {}).keys())
    base_nations = baseline.get("nations") or {}

    if len(nation_tags) != 179:
        raise SystemExit(
            "companies.json: esperadas 179 nacoes, encontradas %d"
            % len(nation_tags))

    nations = {}
    documented = 0
    documented_with_ref = 0
    with_country_percentage = 0
    for tag in nation_tags:
        row = base_nations.get(tag) or {}
        has_power = documented_power(row)
        ref = row.get("state_sectors_ref") if has_power else None
        if has_power and not ref:
            raise SystemExit(
                "%s: presenca estatal no setor sem source_ref" % tag)
        if has_power:
            documented += 1
            if ref:
                documented_with_ref += 1
        nations[tag] = {
            "state_share_capacity": STATE_SHARE,
            "basis": "declared_default",
            "documented_state_power": bool(has_power),
            "documented_partial": tag in PARTIAL_NATIONS,
            "source_ref": ref if has_power else None,
        }
        # Hoje nenhuma nacao tem percentual proprio com fonte publicada.
        if tag in (baseline.get("nations") or {}):
            with_country_percentage += 0

    doc = {
        "schema": SCHEMA,
        "created_by": "tools/data/energy/build_state_ownership.py",
        "note": ("Percentual estatal por pais NAO existe em fonte publica "
                 "verificavel; o valor e' default declarado ancorado na IEA "
                 "2016 (global). Nenhum numero por pais foi estimado."),
        "global_anchor": ANCHOR,
        "defaults": {
            "state_share_capacity": STATE_SHARE,
            "basis": "declared_default",
            "private_slot_share": "derivado: (1 - state_share_capacity) / 5",
        },
        "nations": nations,
        "coverage": {
            "nations": len(nations),
            "nations_with_plants": len(nations),
            "documented_state_power": documented,
            "documented_with_power_ref": documented_with_ref,
            "with_country_percentage": with_country_percentage,
        },
    }
    with open(OUT, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(doc, handle, ensure_ascii=False, indent=2, sort_keys=True)
        handle.write("\n")
    print("state_ownership: nacoes=%d documentadas=%d com_ref=%d -> %s"
          % (len(nations), documented, documented_with_ref,
             os.path.relpath(OUT, ROOT)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
