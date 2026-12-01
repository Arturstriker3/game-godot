"""Mapeamento único ISO3 -> nações do jogo (179 ids de `nations.json`).

Fonte: `data/definitions/scenario/nations.json`. Todo builder do `data_pipeline`
usa este módulo — não há segunda tabela de códigos em outro script.

Três métodos, os mesmos já usados por `tools/build_age_structure.py`:

  direct        o código do jogo é o código ISO3/WB da fonte
  iso_alias     o código do jogo é uma variante do código usado pela fonte
  proxy_parent  a nação não é entidade na ONU/Banco Mundial; usa a nação-mãe e
                a fatia de população do `nations.json` (nunca um número inventado)

Quem consome deve respeitar o método: `proxy_parent` significa "dado da
nação-mãe", com `confidence` reduzida e `note` explicando o porquê.
"""

from __future__ import annotations

import json
import os
from typing import Dict, List, Tuple

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NATIONS_JSON = os.path.join(ROOT, "data", "definitions", "scenario", "nations.json")

# codigo_do_jogo -> (codigo_da_fonte, metodo, confianca)
ALIASES: Dict[str, Tuple[str, str, str]] = {
    "NED": ("NLD", "iso_alias", "high"),    # Paises Baixos
    "PSX": ("PSE", "iso_alias", "high"),    # Palestina
    "SAH": ("ESH", "iso_alias", "medium"),  # Saara Ocidental (inclui campos de Tindouf)
}

# codigo_do_jogo -> (codigo_da_nao_mae, metodo, confianca, nota)
PROXIES: Dict[str, Tuple[str, str, str, str]] = {
    "SOL": (
        "SOM",
        "proxy_parent",
        "low",
        "Somalilandia nao e entidade ONU/Banco Mundial; dado da Somalia",
    ),
}


def game_nations() -> List[dict]:
    """Lista das nações do jogo na ordem do arquivo (id, population, ...)."""
    with open(NATIONS_JSON, encoding="utf-8") as fh:
        return json.load(fh)


def game_ids() -> List[str]:
    return [n["id"] for n in game_nations()]


def game_population() -> Dict[str, int]:
    return {n["id"]: int(n.get("population") or 0) for n in game_nations()}


def resolve(code: str) -> Dict[str, object]:
    """Codigo do jogo -> codigo da fonte + metodo + confianca + nota."""
    if code in ALIASES:
        src, method, confidence = ALIASES[code]
        note = None
        if code == "SAH":
            note = "fonte ESH inclui campos de refugiados de Tindouf; territorio e menor"
        return {
            "source_code": src,
            "method": method,
            "confidence": confidence,
            "note": note,
            "parent_share": None,
        }
    if code in PROXIES:
        src, method, confidence, note = PROXIES[code]
        pops = game_population()
        share = None
        if code in pops and src in pops and pops[code] + pops[src] > 0:
            share = round(pops[code] / (pops[code] + pops[src]), 6)
        return {
            "source_code": src,
            "method": method,
            "confidence": confidence,
            "note": note,
            "parent_share": share,
        }
    return {
        "source_code": code,
        "method": "direct",
        "confidence": "high",
        "note": None,
        "parent_share": None,
    }


def code_resolution_block() -> Dict[str, dict]:
    """Bloco `code_resolution` do JSON (só o que não é `direct`)."""
    out: Dict[str, dict] = {}
    for code in list(ALIASES) + list(PROXIES):
        spec = resolve(code)
        out[code] = {
            "source_code": spec["source_code"],
            "method": spec["method"],
            "confidence": spec["confidence"],
        }
        if spec.get("parent_share") is not None:
            out[code]["parent_share"] = spec["parent_share"]
    return out
