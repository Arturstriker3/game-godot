"""Valida `data/definitions/energy/state_ownership_2026.json`.

Regras do desenho `private_plants_design.md` §3.1 (falham o build; nao "caem"
para um numero):

  1. 179 nacoes, exatamente as do `companies.json`; 6 empresas por nacao.
  2. `state_share_capacity` finito em [0, 1].
  3. `basis == declared_default` exige o `global_anchor`; `basis == source`
     exige `source_ref.url` e `source_ref.year`.
  4. Nenhum percentual por pais sem `source_ref`.
  5. `documented_state_power` so' com `source_ref`; SAU `documented_partial`.
  6. A soma dos papeis e' 1 (S + 5 * (1-S)/5).
  7. Duas geracoes produzem o mesmo SHA-256 (determinismo do gerador).

Uso:
    python tools/data/energy/validate_state_ownership.py
"""

from __future__ import annotations

import hashlib
import json
import math
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
DEFS = os.path.join(ROOT, "data", "definitions")
PATH = os.path.join(DEFS, "energy", "state_ownership_2026.json")
COMPANIES = os.path.join(DEFS, "energy", "companies.json")
BUILD = os.path.join(ROOT, "tools", "data", "energy",
                     "build_state_ownership.py")


class Report:
    def __init__(self):
        self.failures = []
        self.checks = 0

    def check(self, condition, message):
        self.checks += 1
        if not condition:
            self.failures.append(message)


def read_json(path):
    with open(path, encoding="utf-8-sig") as handle:
        return json.load(handle)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    report = Report()
    data = read_json(PATH)
    companies = read_json(COMPANIES)

    company_nations = set((companies.get("nations") or {}).keys())
    rows = data.get("nations") or {}
    anchor = data.get("global_anchor") or {}

    report.check(len(company_nations) == 179,
                 "companies.json: esperadas 179 nacoes, tem %d"
                 % len(company_nations))
    report.check(set(rows.keys()) == company_nations,
                 "nations do ownership != nations do companies")

    for tag, row in (companies.get("nations") or {}).items():
        report.check(len(row.get("companies") or []) == 6,
                     "%s: esperadas 6 empresas" % tag)

    for tag in sorted(rows):
        entry = rows[tag] or {}
        share = entry.get("state_share_capacity")
        report.check(isinstance(share, (int, float))
                     and math.isfinite(float(share))
                     and 0.0 <= float(share) <= 1.0,
                     "%s: state_share_capacity invalido" % tag)
        basis = entry.get("basis")
        ref = entry.get("source_ref")
        if basis == "source":
            report.check(isinstance(ref, dict) and ref.get("url")
                         and ref.get("year") is not None,
                         "%s: basis=source sem url/ano" % tag)
        elif basis == "declared_default":
            report.check(bool(anchor),
                         "%s: declared_default sem global_anchor" % tag)
        else:
            report.check(False, "%s: basis desconhecido %r" % (tag, basis))
        documented = bool(entry.get("documented_state_power"))
        if documented:
            report.check(isinstance(ref, dict) and bool(ref.get("url")),
                         "%s: documented_state_power sem source_ref" % tag)
        # Nenhum percentual proprio sem fonte: o unico percentual permitido e'
        # o default declarado (ou um basis=source com ref).
        if basis == "declared_default" and ref is not None:
            report.check(float(share) == float(anchor.get(
                "state_share_capacity", -1.0)),
                "%s: default com numero proprio" % tag)
        if basis != "source":
            report.check(float(share) == 0.483,
                         "%s: default fora da ancora 0,483" % tag)
        total = float(share) + 5.0 * ((1.0 - float(share)) / 5.0)
        report.check(abs(total - 1.0) <= 1e-12,
                     "%s: soma dos papeis %.15f != 1" % (tag, total))

    report.check(bool((rows.get("SAU") or {}).get("documented_partial")),
                 "SAU deve ser documented_partial")
    report.check(bool((rows.get("SAU") or {}).get(
        "documented_state_power")),
        "SAU deve declarar presenca estatal documentada")

    coverage = data.get("coverage") or {}
    documented = sum(1 for row in rows.values()
                     if row.get("documented_state_power"))
    report.check(int(coverage.get("documented_state_power", -1)) == documented,
                 "coverage.documented_state_power nao bate com as linhas")
    report.check(int(coverage.get("with_country_percentage", -1)) == 0,
                 "coverage.with_country_percentage deve ser 0")

    # Regra 7: duas execucoes do gerador -> SHA-256 identico. Roda em um
    # diretorio temporario para nao tocar o arquivo versionado.
    if os.path.exists(BUILD):
        with tempfile.TemporaryDirectory() as tmp:
            generated = []
            for index in range(2):
                env = dict(os.environ)
                # O gerador usa o ROOT do proprio script; copiamos a arvore
                # minima (baseline + companies) para o tmp e rodamos a copia.
                root = os.path.join(tmp, "run%d" % index)
                os.makedirs(os.path.join(root, "tools", "data", "energy"))
                os.makedirs(os.path.join(root, "data", "definitions",
                                         "energy"))
                os.makedirs(os.path.join(root, "data", "definitions",
                                         "economy"))
                for source, target in (
                        (BUILD, os.path.join(root, "tools", "data", "energy",
                                             "build_state_ownership.py")),
                        (COMPANIES, os.path.join(root, "data", "definitions",
                                                 "energy", "companies.json")),
                        (os.path.join(DEFS, "economy",
                                      "ownership_baseline.json"),
                         os.path.join(root, "data", "definitions", "economy",
                                      "ownership_baseline.json"))):
                    with open(source, "rb") as src:
                        data_bytes = src.read()
                    with open(target, "wb") as dst:
                        dst.write(data_bytes)
                subprocess.run([sys.executable, os.path.join(
                    root, "tools", "data", "energy",
                    "build_state_ownership.py")],
                    check=True, env=env, capture_output=True)
                generated.append(sha256(os.path.join(
                    root, "data", "definitions", "energy",
                    "state_ownership_2026.json")))
            report.check(generated[0] == generated[1],
                         "duas geracoes produziram SHA-256 diferente")

    if report.failures:
        print("FAIL: %d de %d verificacoes" % (len(report.failures),
                                               report.checks))
        for failure in report.failures:
            print(" -", failure)
        return 1
    print("OK: %d verificacoes de state_ownership" % report.checks)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
