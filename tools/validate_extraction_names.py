# -*- coding: utf-8 -*-
"""Valida os 5 setores de nome de extracao e o catalogo por nacao.

Uso (depois de rodar `build_business_names.py` e
`tools/gen_extraction_company_names.gd`):
    python tools/validate_extraction_names.py \
        --names-dir data/definitions/culture/business_names \
        --catalog data/definitions/economy/extraction_companies.json \
        --denylist tools/extraction_brand_denylist.txt

Verifica, sem tocar no jogo:
  * 32 linguas e 26 setores por arquivo (20 antigos + energy + 5 de extracao);
  * em cada setor de extracao: 1 sector_word + exatamente 10 tipos unicos;
    grafia nativa com a mesma contagem e termos nao vazios nas nao latinas;
  * denylist: nenhuma marca real nos pools romanizado/nativo dos 5 setores;
  * catalogo (se passado): 179 nacoes x 4 setores modelados x 6 slots = 4.296
    empresas; `fishing` ausente (modeled=false); ids e nomes unicos;
    `name_basis` comecando em "ficticio:"; denylist limpa nos nomes.

Sai com codigo 1 e lista de erros quando algo falha. Nao inventa correcao.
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
EXTRACTION_SECTORS = ["mining", "oil_gas", "forestry", "fishing", "livestock"]
MODELED_SECTORS = ["mining", "oil_gas", "forestry", "livestock"]
SECTORS = SECTORS_20 + ["energy"] + EXTRACTION_SECTORS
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
            if norm and norm not in entries:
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


def validate_languages(names_dir: str, denylist: list[str],
                       errors: list[str]) -> dict:
    files = sorted(
        name for name in os.listdir(names_dir)
        if name.endswith(".json") and not name.startswith("_")
    )
    if len(files) != 32:
        errors.append(f"{names_dir}: {len(files)} arquivos (esperado 32)")
    samples: dict[str, str] = {}
    for name in files:
        code = os.path.splitext(name)[0]
        where = f"names.{code}"
        data = load_json(os.path.join(names_dir, name))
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
        script = data.get("script", "latin")
        native = data.get("native") or {}
        for sector in EXTRACTION_SECTORS:
            word = sector_words.get(sector)
            if not isinstance(word, str) or not word.strip():
                errors.append(f"{where}.{sector}.sector_word vazio")
            items = types.get(sector, [])
            if len(items) != 10:
                errors.append(
                    f"{where}.{sector}: {len(items)} tipos (esperado 10)"
                )
            lowered = [str(item).lower() for item in items]
            if len(set(lowered)) != len(lowered):
                errors.append(f"{where}.{sector}: tipo repetido")
            native_word = (native.get("sector_words") or {}).get(sector)
            native_items = (native.get("types") or {}).get(sector, [])
            if script in NON_LATIN:
                if not isinstance(native_word, str) or not native_word.strip():
                    errors.append(f"{where}.native.{sector}.sector_word vazio")
                if len(native_items) != 10:
                    errors.append(
                        f"{where}.native.{sector}: {len(native_items)} tipos "
                        "(esperado 10)"
                    )
                for item in native_items:
                    if not isinstance(item, str) or not item.strip():
                        errors.append(f"{where}.native.{sector}: termo vazio")
            for text in [word, *items, native_word, *native_items]:
                hit = find_brand(text, denylist)
                if hit:
                    errors.append(
                        f"{where}.{sector}: marca real ('{hit}') em {text!r}"
                    )
            if sector == "mining":
                samples[code] = str(items[0]) if items else ""
    return samples


def validate_catalog(path: str, denylist: list[str],
                     errors: list[str]) -> dict:
    data = load_json(path)
    nations = data.get("nations")
    if not isinstance(nations, dict):
        errors.append(f"{path}: 'nations' ausente")
        return {}
    if len(nations) != NATIONS_EXPECTED:
        errors.append(
            f"{path}: {len(nations)} nacoes (esperado {NATIONS_EXPECTED})"
        )
    sectors = data.get("sectors", [])
    if sorted(sectors) != sorted(MODELED_SECTORS):
        errors.append(
            f"{path}: sectors={sectors} (esperado {MODELED_SECTORS}; fishing fora)"
        )
    fishing = data.get("fishing", {})
    if fishing.get("modeled") is not False:
        errors.append(f"{path}: fishing deve declarar modeled=false")
    seen_ids: dict[str, str] = {}
    seen_names: dict[str, str] = {}
    counts = {"present": 0, "no_data": 0}
    role_counts = {role: 0 for role in ROLES}
    sector_counts = {sector: 0 for sector in MODELED_SECTORS}
    for iso3, entry in sorted(nations.items()):
        where = f"catalog.{iso3}"
        by_sector = entry.get("sectors", {})
        if sorted(by_sector) != sorted(MODELED_SECTORS):
            errors.append(
                f"{where}: setores {sorted(by_sector)} != {MODELED_SECTORS}"
            )
        if "fishing" in by_sector:
            errors.append(f"{where}: fishing nao pode ter empresas (modeled=false)")
        for sector in sorted(by_sector):
            sector_entry = by_sector[sector]
            companies = sector_entry.get("companies", [])
            if sector == "fishing":
                continue
            sector_counts[sector] = sector_counts.get(sector, 0) + len(companies)
            if len(companies) != SLOTS_EXPECTED:
                errors.append(
                    f"{where}.{sector}: {len(companies)} empresas "
                    f"(esperado {SLOTS_EXPECTED})"
                )
            state_share = sector_entry.get("state_share")
            if not isinstance(state_share, (int, float)):
                errors.append(f"{where}.{sector}: state_share ausente")
                state_share = 0.0
            local_roles = {role: 0 for role in ROLES}
            for company in companies:
                role = company.get("role")
                if role not in ROLES:
                    errors.append(f"{where}.{sector}: role invalido {role!r}")
                    continue
                local_roles[role] += 1
                role_counts[role] += 1
                owner = company.get("owner_kind")
                if owner not in {"state", "national", "foreign"}:
                    errors.append(
                        f"{where}.{sector}: owner_kind invalido {owner!r}"
                    )
                if owner == "state" and role != "national":
                    errors.append(
                        f"{where}.{sector}: owner_kind 'state' fora da nacional"
                    )
                if role == "national":
                    expected_owner = "state" if state_share > 0 else "national"
                    if owner != expected_owner:
                        errors.append(
                            f"{where}.{sector}: national owner_kind={owner!r}, "
                            f"esperado {expected_owner!r} (state_share={state_share})"
                        )
                cid = company.get("id")
                if not isinstance(cid, str) or not cid:
                    errors.append(f"{where}.{sector}: id vazio")
                elif cid in seen_ids:
                    errors.append(f"{where}.{sector}: id duplicado {cid!r}")
                else:
                    seen_ids[cid] = iso3
                status = company.get("name_status")
                if status not in counts:
                    errors.append(
                        f"{where}.{sector}: name_status invalido {status!r}"
                    )
                    continue
                counts[status] += 1
                name = company.get("name")
                if status == "present":
                    if not isinstance(name, str) or not name.strip():
                        errors.append(f"{where}.{sector}: present sem name")
                        continue
                    key = name.strip().lower()
                    if key in seen_names:
                        errors.append(
                            f"{where}.{sector}: nome duplicado {name!r}"
                        )
                    else:
                        seen_names[key] = iso3
                    basis = str(company.get("name_basis", ""))
                    if not (basis.startswith("ficticio:")
                            or basis.startswith("fict\u00edcio:")):
                        errors.append(
                            f"{where}.{sector}: name_basis sem 'ficticio:' "
                            f"em {name!r}"
                        )
                    hit = find_brand(name, denylist)
                    if hit:
                        errors.append(
                            f"{where}.{sector}: marca real ('{hit}') em {name!r}"
                        )
                else:
                    if name:
                        errors.append(f"{where}.{sector}: {status} com name")
                    if not company.get("note"):
                        errors.append(f"{where}.{sector}: {status} sem note")
            for role, expected in ROLES.items():
                if local_roles[role] != expected:
                    errors.append(
                        f"{where}.{sector}: {local_roles[role]} {role} "
                        f"(esperado {expected})"
                    )
    for role, expected in ROLES.items():
        total = expected * NATIONS_EXPECTED * len(MODELED_SECTORS)
        if role_counts[role] != total:
            errors.append(
                f"catalog: {role_counts[role]} {role} (esperado {total})"
            )
    for sector in MODELED_SECTORS:
        total = NATIONS_EXPECTED * SLOTS_EXPECTED
        if sector_counts.get(sector) != total:
            errors.append(
                f"catalog: {sector_counts.get(sector)} empresas em {sector} "
                f"(esperado {total})"
            )
    return {
        "nations": len(nations), "sectors": len(MODELED_SECTORS),
        "companies": sum(sector_counts.values()), **counts, **role_counts,
    }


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
    parser.add_argument(
        "--catalog",
        default=os.path.join(
            repo_root, "data", "definitions", "economy",
            "extraction_companies.json"
        ),
    )
    parser.add_argument(
        "--denylist",
        default=os.path.join(here, "extraction_brand_denylist.txt"),
    )
    parser.add_argument("--no-catalog", action="store_true")
    args = parser.parse_args()

    errors: list[str] = []
    denylist = load_denylist(args.denylist)
    if not denylist:
        errors.append(f"{args.denylist}: denylist vazia")

    samples = validate_languages(args.names_dir, denylist, errors)
    catalog_stats = {}
    if args.catalog and not args.no_catalog:
        catalog_stats = validate_catalog(args.catalog, denylist, errors)

    if errors:
        print(f"FALHOU - {len(errors)} problema(s):")
        for line in errors[:80]:
            print(" - " + line)
        if len(errors) > 80:
            print(f" ... e mais {len(errors) - 80}")
        return 1

    print("OK - 32 linguas x 26 setores; extracao com 1 palavra + 10 tipos "
          "(5 setores, denylist limpa).")
    for code in sorted(samples)[:8]:
        print(f"  amostra {code}: {samples[code]}")
    if catalog_stats:
        print(
            "  catalogo: {nations} nacoes, {sectors} setores modelados, "
            "{companies} empresas, {present} nomes, {no_data} no_data, "
            "national={national}/regional={regional}/private={private}".format(
                **catalog_stats
            )
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
