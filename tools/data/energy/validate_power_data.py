"""Valida `data/definitions/energy/power_intensity_2026.json` (TAREFA 1).

Cobra, sem rodar o jogo:
  * 100% do `by_product` com `data_status` em
    {published, inherited, derived, absent};
  * linha nao-`absent`: `mwh_per_t` finito > 0 e `source_id` XOR
    `inherited_from` (as duas fontes de origem do desenho);
  * linha `absent`: `mwh_per_t` nulo e sem origem (demanda 0 declarada);
  * todo output de `recipes.json` coberto (com valor ou `absent`);
  * unidades e a conversao do wafer declarada;
  * valores-chave da tabela §2.3 do desenho batem (o teste falha se o
    gerador for editado a mao sem regenerar);
  * `source_id` usado existe em `_sources.json` com licenca comercial ou
    citacao, e `_sources.json` tem os 5 ids do bloco.

Uso:
    python tools/data/energy/validate_power_data.py
"""

from __future__ import annotations

import json
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
DEFS = os.path.join(ROOT, "data", "definitions")
PATH = os.path.join(DEFS, "energy", "power_intensity_2026.json")
SOURCES = os.path.join(DEFS, "energy", "_sources.json")
RECIPES = os.path.join(DEFS, "economy", "recipes.json")

ALLOWED = {"published", "inherited", "derived", "absent"}
KEY_VALUES = {
    "aluminum_ingot": 15.0,
    "copper_ingot": 1.0,
    "lead_ingot": 0.5,
    "steel": 0.5,
    "steel_sheet": 0.6,
    "construction_material": 0.1,
    "chemicals": 1.0,
    "plastic": 1.0,
    "gasoline": 0.15,
    "diesel": 0.15,
    "jet_fuel": 0.15,
    "paper": 0.7,
    "fabric": 1.0,
    "medicine": 2.0,
    "truck": 0.8,
    "chips": 7830.0,
    "microchips": 7830.0,
    "circuit_board": 8.0,
    "phone": 3.0,
    "computer": 3.0,
}
POWER_SOURCE_IDS = {
    "iea_industry_tracking",
    "iai_aluminium",
    "eia_refinery",
    "semi_wafer_energy",
    "process_range_declared",
}


def read_json(path):
    with open(path, encoding="utf-8-sig") as handle:
        return json.load(handle)


class Report:
    def __init__(self):
        self.failures = []
        self.checks = 0

    def check(self, condition, message):
        self.checks += 1
        if not condition:
            self.failures.append(message)


def main() -> int:
    report = Report()
    data = read_json(PATH)
    recipes = read_json(RECIPES)
    sources = read_json(SOURCES)

    meta = data.get("meta") or {}
    rows = data.get("by_product")
    report.check(isinstance(rows, list) and bool(rows),
                 "by_product vazio ou ausente")
    if not isinstance(rows, list):
        rows = []

    report.check(meta.get("unit") == "MWh per tonne of recipe output (t/day)",
                 "unit != MWh/t (t/dia)")
    report.check("last_utilization" in str(meta.get("formula", "")),
                 "formula nao referencia last_utilization")

    wafer = meta.get("wafer_conversion") or {}
    report.check(abs(float(wafer.get("kwh_per_kg", 0.0)) - 7812.5) <= 1e-9,
                 "wafer_conversion.kwh_per_kg != 7.812,5")
    report.check(abs(float(wafer.get("mwh_per_t_used", 0.0)) - 7830.0) <= 1e-9,
                 "wafer_conversion.mwh_per_t_used != 7.830")
    report.check(abs(float(wafer.get("kg_per_wafer", 0.0)) - 0.128) <= 1e-9,
                 "wafer_conversion.kg_per_wafer != 0,128")
    report.check(abs((1000.0 / float(wafer.get("kg_per_wafer", 1.0)))
                     - float(wafer.get("kwh_per_kg", 0.0))) <= 1e-9,
                 "conversao 1.000 kWh/wafer / kg/wafer nao fecha")

    source_status = {}
    for entry in sources.get("sources", []):
        if isinstance(entry, dict):
            source_status[entry.get("id")] = entry.get("status")
    for source_id in POWER_SOURCE_IDS:
        report.check(source_id in source_status,
                     "_sources.json sem a fonte %s" % source_id)
        report.check(source_status.get(source_id) in ("used", "citation_only"),
                     "fonte %s fora de used/citation_only" % source_id)

    seen = {}
    covered = set()
    for row in rows:
        rid = row.get("id")
        status = row.get("data_status")
        report.check(bool(rid), "linha sem id")
        report.check(rid not in seen, "produto duplicado: %s" % rid)
        seen[rid] = row
        covered.add(rid)
        report.check(status in ALLOWED,
                     "%s: data_status invalido (%r)" % (rid, status))
        value = row.get("mwh_per_t")
        if status == "absent":
            report.check(value is None,
                         "%s: absent com mwh_per_t != null" % rid)
            report.check(not row.get("source_id")
                         and not row.get("inherited_from"),
                         "%s: absent com origem declarada" % rid)
            continue
        ok_value = isinstance(value, (int, float)) and math.isfinite(value) \
            and value > 0.0
        report.check(ok_value, "%s: mwh_per_t invalido (%r)" % (rid, value))
        has_source = bool(row.get("source_id"))
        has_inherited = bool(row.get("inherited_from"))
        report.check(has_source != has_inherited,
                     "%s: precisa de source_id XOR inherited_from" % rid)
        if has_source:
            report.check(row.get("source_id") in POWER_SOURCE_IDS,
                         "%s: source_id fora do registro" % rid)

    recipe_outputs = set()
    for recipe in recipes:
        if isinstance(recipe, dict) and isinstance(recipe.get("output"), str):
            recipe_outputs.add(recipe["output"])
    missing = sorted(recipe_outputs - covered)
    report.check(not missing,
                 "outputs de recipes.json sem linha: %s" % missing[:10])

    for product, expected in KEY_VALUES.items():
        row = seen.get(product)
        report.check(row is not None, "produto-chave ausente: %s" % product)
        if row is not None:
            report.check(abs(float(row.get("mwh_per_t", 0.0)) - expected)
                         <= 1e-9,
                         "%s: valor %.6f != %.6f" % (
                             product, float(row.get("mwh_per_t", 0.0)),
                             expected))

    chips = seen.get("chips") or {}
    derived = 1000.0 / float(wafer.get("kg_per_wafer", 1.0))
    report.check(abs(derived - 7812.5) <= 1e-9,
                 "derivacao do chip nao reproduz 7.812,5 kWh/kg")
    report.check(chips.get("data_status") == "derived",
                 "chips: data_status != derived")
    report.check(chips.get("source_id") == "semi_wafer_energy",
                 "chips: source_id != semi_wafer_energy")

    counts = meta.get("counts") or {}
    actual = {key: 0 for key in ALLOWED}
    for row in rows:
        if row.get("data_status") in actual:
            actual[row["data_status"]] += 1
    report.check(counts == actual, "meta.counts != contagem real: %s vs %s"
                 % (counts, actual))

    if report.failures:
        print("REPROVADO: %d falha(s) em %d checagens" % (
            len(report.failures), report.checks))
        for failure in report.failures:
            print("  - %s" % failure)
        return 1
    print("OK: %d produtos, %d checagens (published=%d, inherited=%d, "
          "derived=%d, absent=%d)" % (
              len(rows), report.checks, actual["published"], actual["inherited"],
              actual["derived"], actual["absent"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
