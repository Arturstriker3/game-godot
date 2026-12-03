"""Utilidades compartilhadas pelos builders de dado do R5.

Regras de projeto que este módulo implementa:

  * download e temporários vão para ``G:\\opengs_tmp\\r5dados`` (raiz
    sobrescrevível por ``OPENGS_TMP`` ou ``--cache``), nunca para o C:;
  * todo arquivo-fonte é pinado por SHA-256 (``<cache>/pins.json``) e o hash
    aparece no cabeçalho do JSON gerado;
  * nenhum número é inventado: quem chama põe a nação em ``no_data``.
"""

from __future__ import annotations

import hashlib
import json
import os
import sys
import tempfile
from typing import Dict, Optional, Tuple

DEFAULT_TMP = "G:/opengs_tmp"
CACHE_SUBDIR = "r5dados"
USER_AGENT = "OpenGS-Game-data-pipeline/1.0 (+https://github.com/opengs)"
CHUNK = 1 << 20


def cache_dir(override: Optional[str] = None) -> str:
    """Pasta de cache dos downloads (criada se não existir)."""
    if override:
        path = os.path.abspath(override)
    else:
        root = os.environ.get("OPENGS_TMP") or DEFAULT_TMP
        path = os.path.join(root, CACHE_SUBDIR)
    try:
        os.makedirs(path, exist_ok=True)
    except OSError:
        path = os.path.join(tempfile.gettempdir(), CACHE_SUBDIR)
        os.makedirs(path, exist_ok=True)
        print("aviso: cache inacessivel, usando %s" % path, file=sys.stderr)
    return path


def sha256_of(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(CHUNK), b""):
            h.update(chunk)
    return h.hexdigest()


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


def fetch(url: str, name: str, cache: str, forced_sha: Optional[str] = None) -> Tuple[str, str]:
    """Baixa ``url`` para ``cache/name`` (ou reaproveita) e devolve (caminho, sha256).

    Idempotente: se o arquivo já existe e o SHA casa com o pin (ou com
    ``forced_sha``), nada é baixado. Se o SHA divergir de um pin existente, o
    script falha em vez de usar dado trocado — mudar o pin é decisão explícita.
    """
    import requests  # import tardio: o módulo também é usado por validadores

    path = os.path.join(cache, name)
    pins = _load_pins(cache)
    expected = forced_sha or pins.get(name, {}).get("sha256")

    if os.path.exists(path):
        digest = sha256_of(path)
        if expected and digest != expected:
            print(
                "ERRO: %s diverge do pin\n  esperado %s\n  obtido   %s"
                % (name, expected, digest),
                file=sys.stderr,
            )
            raise SystemExit(3)
        return path, digest

    print("baixando %s" % url)
    tmp = path + ".part"
    with requests.get(url, headers={"User-Agent": USER_AGENT}, stream=True, timeout=600) as resp:
        resp.raise_for_status()
        with open(tmp, "wb") as fh:
            for chunk in resp.iter_content(CHUNK):
                fh.write(chunk)
    digest = sha256_of(tmp)
    if expected and digest != expected:
        os.remove(tmp)
        print(
            "ERRO: %s baixado diverge do pin\n  esperado %s\n  obtido   %s"
            % (name, expected, digest),
            file=sys.stderr,
        )
        raise SystemExit(3)
    os.replace(tmp, path)
    pins[name] = {
        "url": url,
        "bytes": os.path.getsize(path),
        "sha256": digest,
    }
    _save_pins(cache, pins)
    print("  ok %s (%d bytes, sha256 %s)" % (name, pins[name]["bytes"], digest[:12]))
    return path, digest


def source_entry(source_id: str, name: str, publisher: str, url: str, retrieved: str,
                 path: str, sha: str) -> dict:
    return {
        "id": source_id,
        "file": name,
        "publisher": publisher,
        "url": url,
        "retrieved": retrieved,
        "bytes": os.path.getsize(path),
        "sha256": sha,
    }


def write_json(path: str, payload: dict) -> str:
    """Escreve JSON estável (UTF-8, \\n, indent=2) e devolve o SHA-256 do arquivo."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(payload, fh, ensure_ascii=False, indent=2, sort_keys=False)
        fh.write("\n")
    return sha256_of(path)


def upsert_sources_index(path: str, dataset_key: str, payload: dict) -> None:
    """Mantém `data/definitions/<dir>/_sources.json` com um bloco por dataset.

    Idempotente: cada builder atualiza só o seu próprio bloco, então rodar em
    qualquer ordem não perde o que os outros gravaram.
    """
    index: Dict[str, object] = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as fh:
            index = json.load(fh)
    index["generated_by"] = "tools/data_pipeline/build_*.py"
    index[dataset_key] = payload
    index["datasets"] = sorted(k for k in index if k not in ("generated_by", "datasets"))
    write_json(path, index)


def coverage_block(total: int, with_data: int, by_method: Dict[str, int],
                   no_data: list) -> dict:
    return {
        "nations_total": total,
        "nations_with_data": with_data,
        "nations_no_data": total - with_data,
        "by_method": by_method,
        "no_data": no_data,
    }
