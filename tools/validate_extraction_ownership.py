# -*- coding: utf-8 -*-
"""Valida data/definitions/economy/extraction_ownership.json (leva 1).

Contrato em docs/economy/extraction_companies.md secao 3. Verifica:
  * bands fechadas e coerentes (lo <= hi, dentro de 0..1);
  * state_share do setor (e de cada by_good) dentro da faixa da sua band;
  * basis em {state_control_documented, state_monopoly_documented,
    partial_state_documented, no_majority_state, declared, not_modeled};
  * sources nao vazias quando basis != "declared"; note obrigatoria em
    "declared";
  * sectors: mining/oil_gas/forestry/fishing/livestock; goods existem em
    goods.json; goods nao se repetem entre setores modelados;
  * fishing: modeled=false, goods=[], sem fracao/entrada de nacao; qualquer
    fracao de fishing e' erro;
  * nacoes existem em data/definitions/world/out/nations.csv;
  * by_good: chave precisa ser bem do setor e sua fracao/basis/sources
    seguem o mesmo contrato.

Uso: python tools/validate_extraction_ownership.py [--file ...] [--quiet]
Sai com 1 e lista de erros se algo falhar.
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_FILE = os.path.join(
    ROOT, "data", "definitions", "economy", "extraction_ownership.json"
)
GOODS = os.path.join(ROOT, "data", "definitions", "economy", "goods.json")
NATIONS = os.path.join(ROOT, "data", "definitions", "world", "out", "nations.csv")

SECTORS = ["mining", "oil_gas", "forestry", "fishing", "livestock"]
BASIS = {
    "state_control_documented",
    "state_monopoly_documented",
    "partial_state_documented",
    "no_majority_state",
    "declared",
    "not_modeled",
}


def load_json(path: str):
    with open(path, encoding="utf-8-sig") as fh:
        return json.load(fh)


def load_csv_ids(path: str) -> set[str]:
    ids: set[str] = set()
    with open(path, encoding="utf-8-sig", newline="") as fh:
        reader = csv.DictReader(fh)
        for row in reader:
            for key in ("id", "iso3", "tag", "nation"):
                value = (row.get(key) or "").strip()
                if value and key == "id":
                    ids.add(value)
                    break
    return ids


def validate_entry(where: str, entry, bands: dict, sector_goods: set[str],
                   errors: list[str], is_good: bool = False) -> None:
    if not isinstance(entry, dict):
        errors.append(f"{where}: entrada nao e' objeto")
        return
    band_name = entry.get("band")
    if band_name not in bands:
        errors.append(f"{where}: band invalida {band_name!r}")
        band = None
    else:
        band = bands[band_name]
        if (not isinstance(band, list) or len(band) != 2
                or not all(isinstance(v, (int, float)) for v in band)):
            errors.append(f"{where}: banda {band_name!r} invalida")
            band = None
    share = entry.get("state_share")
    if not isinstance(share, (int, float)) or isinstance(share, bool):
        errors.append(f"{where}: state_share ausente/invalido")
    else:
        if not 0.0 <= float(share) <= 1.0:
            errors.append(f"{where}: state_share fora de 0..1 ({share})")
        if band is not None:
            lo, hi = float(band[0]), float(band[1])
            if lo > hi:
                errors.append(f"{where}: banda {band_name!r} invertida")
            if not (lo - 1e-9 <= float(share) <= hi + 1e-9):
                errors.append(
                    f"{where}: state_share {share} fora da banda "
                    f"{band_name} [{lo}, {hi}]"
                )
    basis = entry.get("basis")
    if basis not in BASIS:
        errors.append(f"{where}: basis invalida {basis!r}")
    sources = entry.get("sources")
    if basis != "declared":
        if not isinstance(sources, list) or not sources:
            errors.append(f"{where}: sources vazias com basis {basis!r}")
        else:
            for index, source in enumerate(sources):
                if not isinstance(source, dict):
                    errors.append(f"{where}: source[{index}] nao e' objeto")
                    continue
                for field in ("title", "url"):
                    value = source.get(field)
                    if not isinstance(value, str) or not value.strip():
                        errors.append(f"{where}: source[{index}].{field} vazio")
                if not isinstance(source.get("year"), int):
                    errors.append(f"{where}: source[{index}].year ausente")
    else:
        note = entry.get("note")
        if not isinstance(note, str) or not note.strip():
            errors.append(f"{where}: basis 'declared' exige note")
    if is_good:
        return
    by_good = entry.get("by_good")
    if by_good is None:
        return
    if not isinstance(by_good, dict):
        errors.append(f"{where}: by_good precisa ser objeto")
        return
    for good, good_entry in by_good.items():
        if good not in sector_goods:
            errors.append(
                f"{where}.by_good.{good}: bem nao pertence ao setor "
                f"(bens: {sorted(sector_goods)})"
            )
        validate_entry(f"{where}.by_good.{good}", good_entry, bands,
                       sector_goods, errors, is_good=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--file", default=DEFAULT_FILE)
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()

    errors: list[str] = []
    data = load_json(args.file)
    goods_rows = load_json(GOODS)
    goods_ids = {str(row.get("id", "")) for row in goods_rows}
    nations_ids = load_csv_ids(NATIONS)

    if data.get("version") != 1:
        errors.append(f"version {data.get('version')!r} (esperado 1)")
    default_share = data.get("default_state_share")
    if default_share != 0.0:
        errors.append(f"default_state_share {default_share!r} (esperado 0.0)")

    bands = data.get("bands", {})
    if not isinstance(bands, dict) or not bands:
        errors.append("bands ausente")
        bands = {}
    for name, band in bands.items():
        if (not isinstance(band, list) or len(band) != 2
                or not all(isinstance(v, (int, float)) for v in band)):
            errors.append(f"bands.{name}: invalida")
            continue
        lo, hi = float(band[0]), float(band[1])
        if not (0.0 <= lo <= hi <= 1.0):
            errors.append(f"bands.{name}: faixa fora de 0..1 ou invertida")

    sectors = data.get("sectors", {})
    if set(sectors) != set(SECTORS):
        errors.append(
            f"sectors={sorted(sectors)} (esperado {SECTORS})"
        )
    sector_goods_map: dict[str, set[str]] = {}
    all_modeled_goods: dict[str, str] = {}
    for sector in SECTORS:
        block = sectors.get(sector)
        if not isinstance(block, dict):
            errors.append(f"sectors.{sector}: ausente")
            continue
        modeled = block.get("modeled")
        if not isinstance(modeled, bool):
            errors.append(f"sectors.{sector}.modeled precisa ser bool")
        goods = block.get("goods")
        if not isinstance(goods, list):
            errors.append(f"sectors.{sector}.goods precisa ser lista")
            goods = []
        if sector == "fishing":
            if modeled is not False:
                errors.append("sectors.fishing.modeled deve ser false")
            if goods:
                errors.append("sectors.fishing.goods deve ser vazio")
        elif modeled is not True:
            errors.append(f"sectors.{sector}.modeled deve ser true")
        for good in goods:
            if good not in goods_ids:
                errors.append(f"sectors.{sector}.goods: bem inexistente {good!r}")
            if good in all_modeled_goods and modeled:
                errors.append(
                    f"bem {good!r} repetido em "
                    f"{all_modeled_goods[good]} e {sector}"
                )
            if modeled:
                all_modeled_goods[good] = sector
        sector_goods_map[sector] = set(goods)

    nations = data.get("nations", {})
    if not isinstance(nations, dict):
        errors.append("nations ausente")
        nations = {}
    entry_count = 0
    by_good_count = 0
    declared_states: dict[str, dict[str, dict]] = {s: {} for s in SECTORS}
    for tag, sectors_block in sorted(nations.items()):
        if tag not in nations_ids:
            errors.append(f"nations.{tag}: nacao inexistente em nations.csv")
        if not isinstance(sectors_block, dict):
            errors.append(f"nations.{tag}: precisa ser objeto")
            continue
        for sector, entry in sorted(sectors_block.items()):
            where = f"nations.{tag}.{sector}"
            if sector not in SECTORS:
                errors.append(f"{where}: setor desconhecido")
                continue
            if sector == "fishing":
                errors.append(f"{where}: fishing e' modeled=false; sem fracoes")
                continue
            sector_block = sectors.get(sector, {})
            if not sector_block.get("modeled"):
                errors.append(f"{where}: setor nao modelado")
            validate_entry(where, entry, bands, sector_goods_map.get(sector, set()),
                           errors)
            entry_count += 1
            if isinstance(entry, dict):
                by_good_count += len(entry.get("by_good") or {})
                share = entry.get("state_share")
                if isinstance(share, (int, float)) and share > 0:
                    declared_states[sector][tag] = entry

    if errors:
        print(f"FALHOU - {len(errors)} problema(s) em {args.file}")
        for line in errors[:80]:
            print(" - " + line)
        if len(errors) > 80:
            print(f" ... e mais {len(errors) - 80}")
        return 1

    if not args.quiet:
        print(
            f"OK - {args.file}: {len(sectors)} setores "
            f"(4 modelados + fishing modeled=false sem fracoes), "
            f"{len(nations)} nacoes com entrada ({entry_count} setor-nacao, "
            f"{by_good_count} by_good), default_state_share={default_share}."
        )
        for sector in ["mining", "oil_gas", "forestry", "livestock"]:
            tags = sorted(declared_states[sector])
            print(f"  {sector}: {len(tags)} nacoes com fracao estatal declarada "
                  f"({', '.join(tags[:12])}{'...' if len(tags) > 12 else ''})")
        print("  fishing: modeled=false, goods=[], nenhuma fracao.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
