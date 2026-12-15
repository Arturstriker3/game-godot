# -*- coding: utf-8 -*-
"""Valida o setor `energy` dos nomes de empresa e o catálogo por nação.

Uso (depois de rodar `build_business_names.py`):
    python validate_energy_names.py --names-dir <dir dos <code>.json> \
        [--catalog <generated_names.json>] [--denylist <txt>]

Verifica, sem tocar no jogo:
  * 32 línguas e 26 setores por arquivo (20 antigos + `energy` + 5 de extração);
  * `energy`: 1 `sector_word` não vazio e exatamente 10 tipos, sem repetição;
  * grafia não latina: `native.energy` com a mesma contagem e termos não vazios;
  * denylist: nenhuma marca real nos pools romanizado/nativo de `energy`;
  * catálogo (se passado): 179 nações, 6 empresas por nação
    (1 national + 3 regional + 2 private), ids únicos, nomes únicos,
    `name_basis` começando em "fictício:" e denylist limpa nos nomes.

Sai com código 1 e lista de erros quando algo falha. Não inventa correção.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import unicodedata

SECTORS_20 = [
    "retail", "wholesale", "food_service", "hospitality_tourism",
    "freight_logistics", "passenger_transport", "finance",
    "insurance_pension", "health", "education", "telecom", "it",
    "media_advertising", "professional_services", "real_estate",
    "construction", "maintenance_repair", "personal_services",
    "leisure_culture", "cleaning_security_waste",
]
SECTORS = SECTORS_20 + [
    "energy", "mining", "oil_gas", "forestry", "fishing", "livestock",
]
ROLES = {"national": 1, "regional": 3, "private": 2}
NATIONS_EXPECTED = 179
SLOTS_EXPECTED = sum(ROLES.values())
NON_LATIN = {
    "cyrillic", "greek", "arabic", "hebrew", "devanagari", "bengali",
    "han", "japanese", "hangul", "thai", "ethiopic",
}


def normalize(text: str) -> str:
    text = unicodedata.normalize("NFKD", text)
    text = "".join(ch for ch in text if not unicodedata.combining(ch))
    text = text.lower()
    text = re.sub(r"[\W_]+", " ", text)
    return re.sub(r"\s+", " ", text).strip()


_PATTERNS: dict[str, re.Pattern[str]] = {}


def pattern(entry: str) -> re.Pattern[str]:
    pat = _PATTERNS.get(entry)
    if pat is None:
        pat = re.compile(r"(?<!\w)" + re.escape(entry) + r"(?!\w)")
        _PATTERNS[entry] = pat
    return pat


def load_denylist(path: str) -> list[str]:
    entries: list[str] = []
    with open(path, encoding="utf-8-sig") as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith("#") or line.startswith("["):
                continue
            norm = normalize(line)
            if norm:
                entries.append(norm)
    return entries


def find_brand(text: str, entries: list[str]) -> str:
    if not isinstance(text, str) or not text.strip():
        return ""
    norm = normalize(text)
    for entry in entries:
        if pattern(entry).search(norm):
            return entry
    return ""


def load_json(path: str):
    with open(path, encoding="utf-8-sig") as fh:
        return json.load(fh)


def validate_languages(names_dir: str, denylist: list[str], errors: list[str]) -> dict:
    files = sorted(
        name for name in os.listdir(names_dir)
        if name.endswith(".json") and not name.startswith("_")
    )
    if not files:
        errors.append(f"{names_dir}: nenhum <code>.json")
        return {}
    samples: dict[str, str] = {}
    for name in files:
        code = os.path.splitext(name)[0]
        where = f"names.{code}"
        data = load_json(os.path.join(names_dir, name))
        if data.get("code") != code:
            errors.append(f"{where}: campo code {data.get('code')!r} != arquivo")
        sector_words = data.get("sector_words", {})
        types = data.get("types", {})
        if set(sector_words) != set(SECTORS):
            errors.append(
                f"{where}: sector_words fora do contrato "
                f"(faltam {sorted(set(SECTORS) - set(sector_words))}, "
                f"sobram {sorted(set(sector_words) - set(SECTORS))})"
            )
        if set(types) != set(SECTORS):
            errors.append(
                f"{where}: types fora do contrato "
                f"(faltam {sorted(set(SECTORS) - set(types))}, "
                f"sobram {sorted(set(types) - set(SECTORS))})"
            )
        word = sector_words.get("energy")
        if not isinstance(word, str) or not word.strip():
            errors.append(f"{where}.energy.sector_word vazio")
        items = types.get("energy", [])
        if len(items) != 10:
            errors.append(f"{where}.energy: {len(items)} tipos (esperado 10)")
        lowered = [str(item).lower() for item in items]
        if len(set(lowered)) != len(lowered):
            errors.append(f"{where}.energy: tipo repetido")
        script = data.get("script", "latin")
        native = (data.get("native") or {})
        native_word = (native.get("sector_words") or {}).get("energy")
        native_items = (native.get("types") or {}).get("energy", [])
        if script in NON_LATIN:
            if not isinstance(native_word, str) or not native_word.strip():
                errors.append(f"{where}.native.energy.sector_word vazio")
            if len(native_items) != 10:
                errors.append(
                    f"{where}.native.energy: {len(native_items)} tipos (esperado 10)"
                )
            for item in native_items:
                if not isinstance(item, str) or not item.strip():
                    errors.append(f"{where}.native.energy: termo vazio")
        # denylist nos pools romanizado e nativo
        for text in [word, *items, native_word, *native_items]:
            hit = find_brand(text, denylist)
            if hit:
                errors.append(f"{where}.energy: marca real ('{hit}') em {text!r}")
        samples[code] = str(items[0]) if items else ""
    return samples


def validate_catalog(path: str, denylist: list[str], errors: list[str]) -> dict:
    data = load_json(path)
    nations = data.get("nations")
    if not isinstance(nations, dict):
        errors.append(f"{path}: 'nations' ausente")
        return {}
    if len(nations) != NATIONS_EXPECTED:
        errors.append(
            f"{path}: {len(nations)} nações (esperado {NATIONS_EXPECTED})"
        )
    seen_ids: dict[str, str] = {}
    seen_names: dict[str, str] = {}
    counts = {"present": 0, "no_data": 0}
    role_counts = {role: 0 for role in ROLES}
    for iso3, entry in sorted(nations.items()):
        where = f"catalog.{iso3}"
        companies = entry.get("companies", [])
        if len(companies) != SLOTS_EXPECTED:
            errors.append(
                f"{where}: {len(companies)} empresas (esperado {SLOTS_EXPECTED})"
            )
        local_roles = {role: 0 for role in ROLES}
        for company in companies:
            role = company.get("role")
            if role not in ROLES:
                errors.append(f"{where}: role inválido {role!r}")
                continue
            local_roles[role] += 1
            role_counts[role] += 1
            owner = company.get("owner_kind")
            if owner not in {"state", "national", "foreign"}:
                errors.append(f"{where}: owner_kind inválido {owner!r}")
            if owner == "state" and role != "national":
                errors.append(f"{where}: owner_kind 'state' fora da campeã nacional")
            cid = company.get("id")
            if not isinstance(cid, str) or not cid:
                errors.append(f"{where}: id vazio")
            elif cid in seen_ids:
                errors.append(f"{where}: id duplicado {cid!r}")
            else:
                seen_ids[cid] = iso3
            status = company.get("name_status")
            if status not in counts:
                errors.append(f"{where}: name_status inválido {status!r}")
                continue
            counts[status] += 1
            name = company.get("name")
            if status == "present":
                if not isinstance(name, str) or not name.strip():
                    errors.append(f"{where}: present sem name")
                    continue
                key = name.strip().lower()
                if key in seen_names:
                    errors.append(f"{where}: nome duplicado {name!r}")
                else:
                    seen_names[key] = iso3
                basis = str(company.get("name_basis", ""))
                if not basis.startswith("fictício:"):
                    errors.append(f"{where}: name_basis sem 'fictício:' em {name!r}")
                hit = find_brand(name, denylist)
                if hit:
                    errors.append(f"{where}: marca real ('{hit}') em {name!r}")
            else:
                if name:
                    errors.append(f"{where}: {status} com name")
                if not company.get("note"):
                    errors.append(f"{where}: {status} sem note")
        for role, expected in ROLES.items():
            if local_roles[role] != expected:
                errors.append(
                    f"{where}: {local_roles[role]} {role} (esperado {expected})"
                )
    for role, expected in ROLES.items():
        total = expected * NATIONS_EXPECTED
        if role_counts[role] != total:
            errors.append(
                f"catalog: {role_counts[role]} {role} (esperado {total})"
            )
    return {"nations": len(nations), **counts, **role_counts}


def main() -> int:
    here = os.path.dirname(os.path.abspath(__file__))
    repo_root = os.path.dirname(here)
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--names-dir",
        default=os.path.join(
            repo_root, "data", "definitions", "culture", "business_names"
        ),
    )
    parser.add_argument("--catalog", default="")
    parser.add_argument(
        "--denylist",
        default=os.path.join(here, "energy_brand_denylist.txt"),
    )
    args = parser.parse_args()

    errors: list[str] = []
    denylist = load_denylist(args.denylist)
    if not denylist:
        errors.append(f"{args.denylist}: denylist vazia")

    samples = validate_languages(args.names_dir, denylist, errors)
    catalog_stats = {}
    if args.catalog:
        catalog_stats = validate_catalog(args.catalog, denylist, errors)

    if errors:
        print(f"FALHOU — {len(errors)} problema(s):")
        for line in errors[:80]:
            print(" - " + line)
        if len(errors) > 80:
            print(f" ... e mais {len(errors) - 80}")
        return 1

    print(f"OK — 32 línguas × 26 setores; energia com 1 palavra + 10 tipos.")
    for code in sorted(samples)[:6]:
        print(f"  amostra {code}: {samples[code]}")
    if catalog_stats:
        print(
            "  catálogo: {nations} nações, {present} nomes, {no_data} no_data, "
            "national={national}/regional={regional}/private={private}".format(
                **catalog_stats
            )
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
