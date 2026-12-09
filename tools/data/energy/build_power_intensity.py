"""Gera a intensidade eletrica por produto/receita do desenho da energia por predio.

Fonte da verdade: `G:/opengs_tmp/r6/power_bybuilding_design.md` §2.3 (TAREFA 1,
"dado + medicao"). O arquivo de saida e' carregado pelo `PowerService` e usado
pelo nucleo SO' com `rework.power_bybuilding` ON; sem a flag nada muda no tick.

Regra de honestidade:
  * `published` = faixa publicada citada no §11 do desenho (IEA/IAI/EIA/SEMI);
  * `inherited` = herdado do grupo, sem fonte especifica do produto (lacuna
    declarada em `inherited_from`);
  * `derived` = conversao explicita (wafer 300 mm -> MWh/t);
  * `absent` = produto industrial sem grupo/fonte plausivel na tabela; o
    runtime trata como 0 MWh/t (nunca um numero inventado).
  * `process_range_declared` cobre as linhas que o desenho marca "S" mas cujo
    §11 nao lista publicacao; a lacuna fica declarada no proprio registro.

Uso:
    python tools/data/energy/build_power_intensity.py
Saida:
    data/definitions/energy/power_intensity_2026.json
    data/definitions/energy/_sources.json (bloco de fontes da intensidade)
"""

from __future__ import annotations

import json
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import build_energy_common as ec  # noqa: E402

DEFS = os.path.join(ROOT, "data", "definitions")
OUT = os.path.join(DEFS, "energy", "power_intensity_2026.json")
SOURCES_OUT = os.path.join(DEFS, "energy", "_sources.json")
RECIPES = os.path.join(DEFS, "economy", "recipes.json")
POWER_PARAMS = os.path.join(DEFS, "energy", "power_params.json")
VERIFIED_ON = "2026-12-08"
POWER_SOURCE_IDS = [
    "iea_industry_tracking",
    "iai_aluminium",
    "eia_refinery",
    "semi_wafer_energy",
    "process_range_declared",
]

# P0 declarado da energia (§19.2): a taxa de combustivel nuclear estava em
# 2e-5 t/MWh; a faixa real e' 2,4-2,6e-5 t/MWh (Ember 2024, 70,3 kt/ano /
# 2.812,2 TWh; docs/economy/rework/ESCALA_desenho.md §19.2, linha "nuclear
# 2,5 x 10^-5"). O valor abaixo e' o centro da faixa e vai para
# power_params.json (o espelho de `sim/power.h` acompanha o mesmo numero).
# Nenhum outro heat rate muda: carvao/oleo/biomassa seguem na v1 legada.
POWER_HEAT_RATE_SOURCE = "ESCALA_desenho.md §19.2 (Ember 2024; nuclear 2,4-2,6e-5 t/MWh)"
POWER_HEAT_RATE_UPDATES = {
    # O espelho legado e' declarado em t/kWh (ESCALA §19.3): 2,5e-5 t/MWh
    # (centro da faixa 2,4-2,6e-5) = 2,5e-8 t/kWh.
    "fuel_t_per_mwh_nuclear": 0.000000025,
}

# (id, mwh_per_t, group, data_status, source_id, inherited_from, note)
# Valores copiados da tabela §2.3 do desenho. Nenhum valor novo e' inventado.
ROWS = [
    ("aluminum_ingot", 15.0, "nonferrous_electrolysis", "published",
     "iea_industry_tracking", None,
     "IEA Aluminium Tracking / IAI: 13-16 MWh/t; reciclagem 0,8."),
    ("copper_ingot", 1.0, "nonferrous_refining", "published",
     "process_range_declared", None,
     "S — refino piro/eletrolitico (0,4-1,2 MWh/t); §11 nao lista publicacao especifica."),
    ("lead_ingot", 0.5, "nonferrous_refining", "inherited", None,
     "nonferrous_refining", "I — grupo nao-ferrosos."),
    ("tungsten_ingot", 1.0, "nonferrous_refining", "inherited", None,
     "nonferrous_refining", "I — grupo nao-ferrosos."),
    ("processed_rare_earths", 1.0, "nonferrous_refining", "inherited", None,
     "nonferrous_refining",
     "I — lacuna declarada: separacao por solvente e' muito maior; sem fonte no repo."),
    ("gold_bar", 0.3, "nonferrous_refining", "inherited", None,
     "nonferrous_refining", "I — grupo nao-ferrosos."),
    ("steel", 0.5, "iron_steel", "published", "iea_industry_tracking", None,
     "IEA Iron and Steel Roadmap 2020: BF-BOF 0,3-0,5; EAF 0,5-0,7."),
    ("steel_sheet", 0.6, "iron_steel", "published", "iea_industry_tracking", None,
     "IEA Iron and Steel Roadmap 2020 (laminacao)."),
    ("iron_ingot", 0.5, "iron_steel", "inherited", None, "iron_steel",
     "I — grupo ferro/aco."),
    ("cast_parts", 0.6, "iron_steel", "inherited", None, "iron_steel",
     "I — grupo ferro/aco."),
    ("mechanical_parts", 0.5, "iron_steel", "inherited", None, "iron_steel",
     "I — grupo ferro/aco."),
    ("construction_material", 0.1, "cement_construction", "published",
     "iea_industry_tracking", None,
     "IEA Cement Roadmap 2018: 80-120 kWh/t."),
    ("containers", 0.5, "cement_construction", "inherited", None,
     "cement_construction", "I — grupo cimento/construcao."),
    ("chemicals", 1.0, "chemicals", "published", "iea_industry_tracking", None,
     "IEA Chemicals: amonia 0,6; cloro-alcali 2,5 MWh/t."),
    ("plastic", 1.0, "chemicals", "published", "iea_industry_tracking", None,
     "S — craqueamento (IEA Chemicals)."),
    ("plastic_parts", 1.0, "chemicals", "inherited", None, "chemicals",
     "I — grupo quimicos."),
    ("refined_sulfur", 0.5, "chemicals", "inherited", None, "chemicals",
     "I — grupo quimicos."),
    ("rubber", 0.8, "chemicals", "inherited", None, "chemicals",
     "I — grupo quimicos."),
    ("batteries", 2.0, "chemicals", "inherited", None, "chemicals",
     "I — gigafabrica; sem fonte no repo."),
    ("gasoline", 0.15, "refining", "published", "eia_refinery", None,
     "EIA: 0,1-0,2 MWh/t de cru."),
    ("diesel", 0.15, "refining", "published", "eia_refinery", None,
     "EIA: 0,1-0,2 MWh/t de cru."),
    ("jet_fuel", 0.15, "refining", "published", "eia_refinery", None,
     "EIA: 0,1-0,2 MWh/t de cru."),
    ("paper", 0.7, "pulp_paper", "published", "iea_industry_tracking", None,
     "IEA Pulp & Paper: 0,5-1,0 MWh/t. Sem planta no seed atual."),
    ("planks", 0.2, "pulp_paper", "published", "iea_industry_tracking", None,
     "S — madeira/papel (IEA Pulp & Paper)."),
    ("furniture", 0.4, "pulp_paper", "inherited", None, "pulp_paper",
     "I — grupo papel/madeira."),
    ("luxury_furniture", 0.4, "pulp_paper", "inherited", None, "pulp_paper",
     "I — grupo papel/madeira."),
    ("fabric", 1.0, "textiles", "published", "iea_industry_tracking", None,
     "IEA Textiles: 0,8-1,2 MWh/t."),
    ("synthetic_fabric", 1.0, "textiles", "published", "iea_industry_tracking",
     None, "IEA Textiles: 0,8-1,2 MWh/t."),
    ("clothes", 0.6, "textiles", "inherited", None, "textiles",
     "I — grupo textil."),
    ("shoes", 0.3, "textiles", "inherited", None, "textiles",
     "I — grupo textil."),
    ("flour", 0.1, "food_processing", "published", "process_range_declared",
     None, "S — moagem; §11 nao lista publicacao especifica."),
    ("bread", 0.1, "food_processing", "published", "process_range_declared",
     None, "S — forno; §11 nao lista publicacao especifica."),
    ("alcohol", 1.0, "food_processing", "inherited", None, "food_processing",
     "I — grupo alimentos."),
    ("premium_spirits", 0.2, "food_processing", "inherited", None,
     "food_processing", "I — grupo alimentos."),
    ("canned_food", 0.4, "food_processing", "inherited", None,
     "food_processing", "I — sem planta no seed atual."),
    ("medicine", 2.0, "pharma", "published", "process_range_declared", None,
     "S — sala limpa 1-3 MWh/t; §11 nao lista publicacao especifica."),
    ("antibiotics", 2.0, "pharma", "published", "process_range_declared", None,
     "S — sala limpa 1-3 MWh/t; §11 nao lista publicacao especifica."),
    ("vaccines", 2.0, "pharma", "published", "process_range_declared", None,
     "S — sala limpa 1-3 MWh/t; §11 nao lista publicacao especifica."),
    ("engine", 0.5, "machinery_transport", "published",
     "process_range_declared", None,
     "S — montagem 0,6-1,0 MWh/t; §11 nao lista publicacao especifica."),
    ("chassis", 0.5, "machinery_transport", "published",
     "process_range_declared", None,
     "S — montagem 0,6-1,0 MWh/t; §11 nao lista publicacao especifica."),
    ("truck", 0.8, "machinery_transport", "published",
     "process_range_declared", None,
     "S — montagem 0,6-1,0 MWh/t; §11 nao lista publicacao especifica."),
    ("car", 0.8, "machinery_transport", "published",
     "process_range_declared", None,
     "S — montagem 0,6-1,0 MWh/t; §11 nao lista publicacao especifica."),
    ("tires", 0.5, "machinery_transport", "inherited", None,
     "machinery_transport", "I — grupo maquinas."),
    ("micromotor", 0.8, "machinery_transport", "inherited", None,
     "machinery_transport", "I — grupo maquinas."),
    ("appliances", 0.6, "machinery_transport", "inherited", None,
     "machinery_transport", "I — grupo maquinas."),
    ("industrial_tools", 0.6, "machinery_transport", "inherited", None,
     "machinery_transport", "I — grupo maquinas."),
    ("precision_tools", 0.6, "machinery_transport", "inherited", None,
     "machinery_transport", "I — grupo maquinas."),
    ("chips", 7830.0, "electronics_wafer", "derived", "semi_wafer_energy",
     None, "1.000 kWh/wafer 300 mm / 0,128 kg/wafer = 7.812,5 kWh/kg; usado 7.830 MWh/t."),
    ("microchips", 7830.0, "electronics_wafer", "derived", "semi_wafer_energy",
     None, "Mesma conversao declarada de `chips`."),
    ("circuit_board", 8.0, "electronics_pcb", "published",
     "process_range_declared", None,
     "S — PCI 5-10 MWh/t; §11 nao lista publicacao especifica."),
    ("electronic_components", 2.0, "electronics_pcb", "inherited", None,
     "electronics_pcb", "I — grupo eletronica."),
    ("sensors", 2.0, "electronics_pcb", "inherited", None, "electronics_pcb",
     "I — grupo eletronica."),
    ("phone", 3.0, "electronics_pcb", "inherited", None, "electronics_pcb",
     "I — grupo eletronica."),
    ("computer", 3.0, "electronics_pcb", "inherited", None, "electronics_pcb",
     "I — grupo eletronica."),
    ("drone", 0.5, "electronics_military", "inherited", None,
     "electronics_military", "I — 0,04 t/dia hoje."),
    ("drone_jammer", 0.5, "electronics_military", "inherited", None,
     "electronics_military", "I — 0,04 t/dia hoje."),
    ("casing", 0.5, "military", "inherited", None, "military",
     "I — militar; sem planta hoje."),
    ("projectile", 0.5, "military", "inherited", None, "military",
     "I — militar; sem planta hoje."),
    ("ammunition", 0.5, "military", "inherited", None, "military",
     "I — militar; sem planta hoje."),
    ("jewelry", 0.5, "jewelry", "inherited", None, "jewelry",
     "I — joalheria."),
]

# Faixas declaradas por grupo (meta; nao entram no tick).
GROUPS = {
    "nonferrous_electrolysis": ["13-16 MWh/t (aluminio)", "iea_industry_tracking"],
    "nonferrous_refining": ["refino/afinacao 0,3-1,2 MWh/t", "process_range_declared"],
    "iron_steel": ["0,3-0,7 MWh/t", "iea_industry_tracking"],
    "cement_construction": ["0,08-0,12 MWh/t (cimento)", "iea_industry_tracking"],
    "chemicals": ["0,5-2,5 MWh/t", "iea_industry_tracking"],
    "refining": ["0,1-0,2 MWh/t de cru", "eia_refinery"],
    "pulp_paper": ["0,2-1,0 MWh/t", "iea_industry_tracking"],
    "textiles": ["0,8-1,2 MWh/t", "iea_industry_tracking"],
    "food_processing": ["0,1-1,0 MWh/t", "process_range_declared"],
    "pharma": ["1-3 MWh/t (sala limpa)", "process_range_declared"],
    "machinery_transport": ["0,5-1,0 MWh/t (montagem)", "process_range_declared"],
    "electronics_wafer": ["1.880-11.700 MWh/t (wafer; usado 7.830)", "semi_wafer_energy"],
    "electronics_pcb": ["2-10 MWh/t", "process_range_declared"],
    "electronics_military": ["0,5 MWh/t", "process_range_declared"],
    "military": ["0,5 MWh/t", "process_range_declared"],
    "jewelry": ["0,5 MWh/t", "process_range_declared"],
}

SOURCES = [
    {
        "id": "iea_industry_tracking",
        "title": ("Industry tracking / energy efficiency indicators: aluminium, "
                  "iron & steel, cement, chemicals, pulp & paper, textiles"),
        "publisher": "International Energy Agency (IEA)",
        "url": "https://www.iea.org/energy-system/industry",
        "accessed_at_utc": None,
        "reference_period": ("Aluminium Tracking; Iron and Steel Technology Roadmap "
                             "(2020); Technology Roadmap: Cement (2018); Chemicals, "
                             "Pulp & Paper e Textiles (Tracking)"),
        "license": {
            "name": "citacao de faixas publicadas; base nao redistribuida",
            "url": "https://www.iea.org/terms",
            "commercial_ok": True,
            "verified_on": VERIFIED_ON,
            "evidence": ("apenas as faixas MWh/t publicadas nos relatorios sao "
                         "citadas; nenhum arquivo da IEA e' redistribuido"),
        },
        "citation": ("IEA. Aluminium Tracking; Iron and Steel Technology Roadmap; "
                     "Technology Roadmap: Cement; Chemicals/Pulp & Paper/Textiles "
                     "Tracking. Citacao de faixas, 2026."),
        "used_in": ["data/definitions/energy/power_intensity_2026.json"],
        "transform": ("faixa publicada do grupo -> valor do produto declarado na "
                      "tabela §2.3 do desenho; nenhuma calibracao"),
        "status": "citation_only",
    },
    {
        "id": "iai_aluminium",
        "title": "Primary Aluminium Smelting Energy Intensity",
        "publisher": "International Aluminium Institute (IAI)",
        "url": ("https://international-aluminium.org/statistics/"
                "primary-aluminium-smelting-energy-intensity/"),
        "accessed_at_utc": None,
        "reference_period": "estatistica publica de intensidade energetica",
        "license": {
            "name": "citacao de um numero factual; base nao redistribuida",
            "url": "https://international-aluminium.org/terms-of-use/",
            "commercial_ok": True,
            "verified_on": VERIFIED_ON,
            "evidence": "apenas a faixa 13-16 MWh/t e' citada, com atribuicao",
        },
        "citation": ("International Aluminium Institute. Primary Aluminium "
                     "Smelting Energy Intensity (statistics)."),
        "used_in": ["data/definitions/energy/power_intensity_2026.json"],
        "transform": "cross-check do aluminio com a IEA (13-16 MWh/t)",
        "status": "citation_only",
    },
    {
        "id": "eia_refinery",
        "title": "Refinery energy consumption (EIA-820/923 scale)",
        "publisher": "U.S. Energy Information Administration (EIA)",
        "url": "https://www.eia.gov/refinery/",
        "accessed_at_utc": None,
        "reference_period": "escala EIA-820/923",
        "license": {
            "name": "dominio publico (governo dos EUA)",
            "url": "https://www.eia.gov/about/copyrights_reuse.php",
            "commercial_ok": True,
            "verified_on": VERIFIED_ON,
            "evidence": "dados do governo dos EUA sao de dominio publico",
        },
        "citation": ("U.S. Energy Information Administration. Refinery energy "
                     "consumption, EIA-820/923 scale."),
        "used_in": ["data/definitions/energy/power_intensity_2026.json"],
        "transform": "faixa 0,1-0,2 MWh/t de cru aplicada a gasolina/diesel/jet_fuel",
        "status": "citation_only",
    },
    {
        "id": "semi_wafer_energy",
        "title": ("Semiconductor wafer energy use: 800-1.500 kWh por wafer 300 mm; "
                  "0,34 kWh/cm2"),
        "publisher": "SEMI / Silicon Analysts / Stanford (2025)",
        "url": "https://www.semi.org/",
        "accessed_at_utc": None,
        "reference_period": "2023-2025 (faixas publicadas)",
        "license": {
            "name": "citacao de faixas publicadas; conversao declarada",
            "url": "https://www.semi.org/en/standards",
            "commercial_ok": True,
            "verified_on": VERIFIED_ON,
            "evidence": ("apenas as faixas kWh/wafer e kWh/cm2 sao citadas; a "
                         "conversao para MWh/t e' declarada no arquivo"),
        },
        "citation": ("SEMI / Silicon Analysts / Stanford (2025). Wafer energy use "
                     "(800-1.500 kWh/wafer 300 mm; 0,34 kWh/cm2)."),
        "used_in": ["data/definitions/energy/power_intensity_2026.json"],
        "transform": ("1.000 kWh/wafer / 0,128 kg/wafer = 7.812,5 kWh/kg; valor "
                      "usado 7.830 MWh/t (unico `derived` da tabela)"),
        "status": "citation_only",
    },
    {
        "id": "process_range_declared",
        "title": ("Faixas de processo declaradas no desenho da energia por predio "
                  "(cobre, alimentos, farma, montagem, PCI, militar)"),
        "publisher": "OpenGS Game — power_bybuilding_design.md §2.3",
        "url": None,
        "accessed_at_utc": None,
        "reference_period": "desenho de 2026-12-08",
        "license": {
            "name": "declaracao interna; nenhuma base publicada redistribuida",
            "commercial_ok": True,
            "verified_on": VERIFIED_ON,
            "evidence": ("o desenho marca 'S' mas o §11 nao lista publicacao "
                         "especifica para estes grupos; a lacuna fica declarada"),
        },
        "citation": ("OpenGS Game. Energia por predio — faixas de processo "
                     "declaradas (power_bybuilding_design.md §2.3)."),
        "used_in": ["data/definitions/energy/power_intensity_2026.json"],
        "transform": "faixa de processo do desenho -> valor do produto; sem fonte publica",
        "status": "citation_only",
        "reason": ("lacuna declarada: o desenho marca S mas nao cita publicacao; "
                   "nao se inventa fonte nem se redistribui base"),
    },
]


def read_json(path):
    if not os.path.exists(path):
        return None
    with open(path, encoding="utf-8-sig") as handle:
        return json.load(handle)


def recipe_outputs():
    recipes = read_json(RECIPES) or []
    outputs = set()
    for recipe in recipes:
        if isinstance(recipe, dict):
            output = recipe.get("output")
            if isinstance(output, str) and output:
                outputs.add(output)
    return sorted(outputs)


def build_payload():
    rows = []
    seen = set()
    counts = {"published": 0, "inherited": 0, "derived": 0, "absent": 0}
    for (product, mwh, group, status, source_id, inherited_from, note) in ROWS:
        if product in seen:
            raise SystemExit("produto duplicado na tabela: %s" % product)
        seen.add(product)
        counts[status] += 1
        rows.append({
            "id": product,
            "mwh_per_t": mwh,
            "group": group,
            "data_status": status,
            "source_id": source_id,
            "inherited_from": inherited_from,
            "note": note,
        })
    uncovered = []
    for product in recipe_outputs():
        if product in seen:
            continue
        uncovered.append(product)
        counts["absent"] += 1
        rows.append({
            "id": product,
            "mwh_per_t": None,
            "group": None,
            "data_status": "absent",
            "source_id": None,
            "inherited_from": None,
            "note": ("sem grupo/fonte plausivel na tabela declarada §2.3; "
                     "demanda 0 publicada como 0"),
        })
    groups = {}
    for name, (range_text, source_id) in GROUPS.items():
        groups[name] = {
            "range_mwh_per_t": range_text,
            "source_id": source_id,
        }
    payload = {
        "meta": {
            "generated_by": "tools/data/energy/build_power_intensity.py",
            "plan": "power_bybuilding_design.md §2.3 (TAREFA 1 — dado + medicao)",
            "verified_on": VERIFIED_ON,
            "unit": "MWh per tonne of recipe output (t/day)",
            "formula": ("physical_plan_mwh(b) = mwh_per_t(product(b)) * "
                        "capacity(b) * output_scale(b) * clamp(last_utilization(b), 0, 1)"),
            "rule": ("so' predio industrial (recipe >= 0 ou input_product >= 0); "
                     "cidade sem has_data nao cria demanda e entra em "
                     "physical_unmodeled_mwh; produto `absent` = 0 MWh/t"),
            "wafer_conversion": {
                "wafer_mm": 300,
                "wafer_area_cm2": 706.9,
                "wafer_thickness_mm": 0.775,
                "silicon_density_g_cm3": 2.33,
                "kg_per_wafer": 0.128,
                "kwh_per_wafer_used": 1000.0,
                "kwh_per_kg": 7812.5,
                "mwh_per_t_used": 7830.0,
                "low_range_kwh_per_wafer": 240.0,
                "low_range_mwh_per_t": 1880.0,
                "high_range_kwh_per_wafer": 1500.0,
                "high_range_mwh_per_t": 11700.0,
                "note": ("1.000 kWh/wafer / 0,128 kg/wafer = 7.812,5 kWh/kg; "
                         "o valor usado arredonda para 7.830 MWh/t e NAO e' "
                         "ajustado para bater com alvo"),
            },
            "groups": groups,
            "counts": counts,
            "uncovered_products_absent": uncovered,
            "sources": POWER_SOURCE_IDS,
        },
        "by_product": rows,
    }
    return payload


def upsert_sources():
    data = read_json(SOURCES_OUT)
    if not isinstance(data, dict):
        raise SystemExit("_sources.json invalido ou ausente")
    sources = [entry for entry in data.get("sources", [])
               if isinstance(entry, dict)
               and entry.get("id") not in POWER_SOURCE_IDS]
    sources.extend(SOURCES)
    meta = data.setdefault("meta", {})
    meta["power_intensity_note"] = (
        "Bloco gerado por tools/data/energy/build_power_intensity.py: as cinco "
        "fontes da intensidade eletrica por produto sao citacao (sem base "
        "redistribuida). IEA/IAI/EIA/SEMI entram na divida de creditos se a tela "
        "citar a intensidade.")
    counts = {
        "used": sum(1 for s in sources if s.get("status") == "used"),
        "used_restricted": sum(1 for s in sources
                               if s.get("status") == "used_restricted"),
        "citation_only": sum(1 for s in sources
                             if s.get("status") == "citation_only"),
        "rejected": sum(1 for s in sources if s.get("status") == "rejected"),
    }
    meta["counts"] = counts
    data["sources"] = sources
    ec.write_json(SOURCES_OUT, data)
    return counts


def _upsert_meta_note(text, note):
    """Grava a nota declarada no fim do bloco meta sem reescrever o arquivo."""
    note_literal = json.dumps(note, ensure_ascii=False)
    existing = re.search(
        r'^([ \t]*)"fuel_heat_rate_note":\s*"(?:[^"\\]|\\.)*"', text, re.M)
    if existing:
        head = (text[:existing.start()] + existing.group(1)
                + '"fuel_heat_rate_note": ' + note_literal)
        return head + text[existing.end():]
    match = re.search(r'"meta"\s*:\s*', text)
    if not match:
        raise SystemExit("power_params.json sem bloco meta")
    start = match.end()
    if text[start:start + 1] != "{":
        raise SystemExit("power_params.json com bloco meta inesperado")
    _, end = json.JSONDecoder().raw_decode(text, start)
    close = end - 1
    if text[close] != "}":
        raise SystemExit("power_params.json com bloco meta inesperado")
    inner = text[start + 1:close]
    first = re.search(r'^([ \t]*)"', inner, re.M)
    indent = first.group(1) if first else "  "
    content = inner.rstrip()
    trailing = inner[len(content):]
    if not content.endswith(","):
        content += ","
    new_inner = (content + "\n" + indent + '"fuel_heat_rate_note": '
                 + note_literal + trailing)
    return text[:start + 1] + new_inner + text[close:]


def sync_power_heat_rates():
    """P0 da energia: aplica o heat rate declarado ao espelho power_params.

    Edicao cirurgica no TEXTO: o power_params.json foi escrito a mao, com
    listas inline e decimais em formato proprio (`0.50`). Um round-trip por
    json.dumps reformataria o arquivo inteiro e o diff perderia o foco; assim
    o diff fica so' no heat rate do nuclear + na nota declarada.
    """
    with open(POWER_PARAMS, encoding="utf-8") as handle:
        text = handle.read()
    changed = {}
    for key, value in POWER_HEAT_RATE_UPDATES.items():
        pattern = re.compile(
            r'^([ \t]*)"%s":\s*([^,\n]+)(,?)$' % re.escape(key), re.M)
        match = pattern.search(text)
        if not match:
            raise SystemExit("power_params.json sem '%s'" % key)
        literal = repr(float(value))
        if match.group(2).strip() != literal:
            text = text[:match.start(2)] + literal + text[match.end(2):]
            changed[key] = value
    note = (
        "P0 declarado (build_power_intensity.py): fuel_t_per_mwh_nuclear = "
        "2,5e-8 t/kWh no espelho legado = 2,5e-5 t/MWh (faixa real "
        "2,4-2,6e-5). Fonte: %s. Os demais heat rates seguem a v1 legada "
        "(carvao/oleo/biomassa)." % POWER_HEAT_RATE_SOURCE)
    text = _upsert_meta_note(text, note)
    with open(POWER_PARAMS, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    return dict(POWER_HEAT_RATE_UPDATES)


def main() -> int:
    payload = build_payload()
    for row in payload["by_product"]:
        if row["data_status"] == "absent":
            if row["mwh_per_t"] is not None:
                raise SystemExit("absent com valor: %s" % row["id"])
            continue
        value = row["mwh_per_t"]
        if not isinstance(value, (int, float)) or not math.isfinite(value) \
                or value <= 0.0:
            raise SystemExit("valor invalido em %s: %r" % (row["id"], value))
        if not row["source_id"] and not row["inherited_from"]:
            raise SystemExit("%s sem source_id/inherited_from" % row["id"])
    ec.write_json(OUT, payload)
    counts = upsert_sources()
    heat = sync_power_heat_rates()
    print("intensidade eletrica: %d produtos (%d published, %d inherited, "
          "%d derived, %d absent)" % (
              len(payload["by_product"]),
              payload["meta"]["counts"]["published"],
              payload["meta"]["counts"]["inherited"],
              payload["meta"]["counts"]["derived"],
              payload["meta"]["counts"]["absent"]))
    print("fontes: %s" % counts)
    print("heat rates P0: %s" % heat)
    print("saida: %s" % OUT)
    print("saida: %s" % SOURCES_OUT)
    return 0


if __name__ == "__main__":
    sys.exit(main())
