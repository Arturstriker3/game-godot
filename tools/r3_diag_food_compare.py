#!/usr/bin/env python3
"""R3b (diagnóstico) — compara duas rodadas de 365 d do `c1_world_ai_365.gd`.

Só leitura de JSON: não abre o Godot, não toca no núcleo, não muda regra. Os
dois arquivos de entrada têm de vir de `--r3-diag` (a sonda publica a série
diária da comida, os fluxos do dia e o rateio do frete por origem).

    python tools/r3_diag_food_compare.py \
        --on  G:/opengs_tmp/r3/diag_food_on.json \
        --off G:/opengs_tmp/r3/diag_food_off.json \
        [--isolate-on G:/opengs_tmp/r3/final_on365.json] \
        [--json-out G:/opengs_tmp/r3/diag_food_compare.json] [--top 20]

Saídas (console, pt-BR):
  1. unidade do drift (fração do código × percentual do relatório) e os gates;
  2. portão de comida no fecho (média de 30 d por nação, GATE = 0,975);
  3. primeiro dia em que ON e OFF divergem e o pico da comida;
  4. as N nações que MAIS pioram no ON em dias com fome (ratio diário < gate);
  5. frete recebido (origem) e pago (destino) por nação — o ON move dinheiro
     entre regiões, o OFF credita o próprio comprador;
  6. o vaso `transport_cash`: estoque diário, rampa devolvida e o que o OFF
     acumula;
  7. embarques/dia (comida × não-comida × camada nacional) e saturação do teto
     compartilhado (kMaxShipmentsPerDayShared = 1024).

Tudo é MEDIÇÃO: nada aqui propõe balanceamento.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from typing import Any

# Mesmas constantes do harness/do núcleo (só para rotular, não para simular).
GATE = 0.975            # tools/c1_world_ai_365.gd (média de 30 d por nação)
WINDOW = 30
SHIPMENT_CAP = 1024     # sim_constants.h: kMaxShipmentsPerDayShared
SAMPLE_DAYS = (1, 30, 60, 90, 120, 150, 180, 210, 240, 270, 300, 330, 365)


def load(path: str) -> dict[str, Any]:
    with open(path, "r", encoding="utf-8") as handle:
        return json.load(handle)


def as_float(value: Any) -> float:
    try:
        return float(value)
    except (TypeError, ValueError):
        return 0.0


def series_rows(run: dict[str, Any]) -> list[dict[str, Any]]:
    block = run.get("food_series") or {}
    return list(block.get("series") or [])


def r3_rows(run: dict[str, Any]) -> list[dict[str, Any]]:
    return list(run.get("r3_diag") or [])


def r3_final(run: dict[str, Any]) -> dict[str, Any]:
    return run.get("r3_diag_final") or {}


def gate_map(run: dict[str, Any]) -> dict[str, float]:
    """Média de 30 d por nação no fecho (`food_gate.ratios`)."""
    out: dict[str, float] = {}
    for row in run.get("food_gate", {}).get("ratios", []) or []:
        nation = str(row.get("nation", ""))
        if nation:
            out[nation] = as_float(row.get("food_avg30", 0.0))
    return out


def hunger_days(rows: list[dict[str, Any]]) -> dict[str, int]:
    """Dias em que a razão DIÁRIA da nação ficou abaixo do gate.

    A lista `below` da sonda é exatamente "ratio do dia < 0,975"; é a única
    série por nação e por dia que o JSON publica.
    """
    counts: dict[str, int] = {}
    for row in rows:
        for nation in row.get("below", []) or []:
            key = str(nation)
            counts[key] = counts.get(key, 0) + 1
    return counts


def first_divergence(on_rows, off_rows) -> dict[str, Any]:
    out: dict[str, Any] = {"daily_set": None, "window": None, "median": None}
    limit = min(len(on_rows), len(off_rows))
    for index in range(limit):
        day = int(on_rows[index].get("day", index + 1))
        if out["daily_set"] is None and \
                sorted(on_rows[index].get("below", [])) != \
                sorted(off_rows[index].get("below", [])):
            out["daily_set"] = day
        if out["window"] is None and int(on_rows[index].get(
                "below_gate_window", 0)) != int(off_rows[index].get(
                "below_gate_window", 0)):
            out["window"] = day
        if out["median"] is None:
            delta = abs(as_float(on_rows[index].get("median_window", 0.0))
                        - as_float(off_rows[index].get("median_window", 0.0)))
            if delta > 1e-9:
                out["median"] = day
    return out


def peak_day(rows: list[dict[str, Any]], key: str = "below_gate") -> tuple[int, float]:
    best_day, best_value = 0, -1.0
    for row in rows:
        value = as_float(row.get(key, 0.0))
        if value > best_value:
            best_day, best_value = int(row.get("day", 0)), value
    return best_day, best_value


def rankdata(values: list[float]) -> list[float]:
    """Ranks 1..n com empates em média (para o Spearman)."""
    order = sorted(range(len(values)), key=lambda i: values[i])
    ranks = [0.0] * len(values)
    index = 0
    while index < len(order):
        end = index
        while end + 1 < len(order) and \
                values[order[end + 1]] == values[order[index]]:
            end += 1
        rank = (index + end) / 2.0 + 1.0
        for cursor in range(index, end + 1):
            ranks[order[cursor]] = rank
        index = end + 1
    return ranks


def spearman(pairs: list[tuple[float, float]]) -> float:
    if len(pairs) < 3:
        return float("nan")
    left = rankdata([pair[0] for pair in pairs])
    right = rankdata([pair[1] for pair in pairs])
    mean_l = sum(left) / len(left)
    mean_r = sum(right) / len(right)
    num = sum((l - mean_l) * (r - mean_r) for l, r in zip(left, right))
    den_l = math.sqrt(sum((l - mean_l) ** 2 for l in left))
    den_r = math.sqrt(sum((r - mean_r) ** 2 for r in right))
    if den_l == 0.0 or den_r == 0.0:
        return float("nan")
    return num / (den_l * den_r)


def freight_by_nation(final: dict[str, Any]) -> dict[str, dict[str, float]]:
    """Frete por nação: `received` (origem), `paid` (destino) e `net`.

    `cross_*` conta só as rotas ENTRE nações (origem ≠ destino): é a única
    redistribuição real de dinheiro entre países. Rota doméstica e taxa de
    acesso (origem > origem) somam nos dois lados e zeram no líquido.
    """
    out: dict[str, dict[str, float]] = {}

    def bucket(nation: str) -> dict[str, float]:
        return out.setdefault(nation, {
            "received": 0.0, "paid": 0.0, "net": 0.0,
            "cross_received": 0.0, "cross_paid": 0.0, "cross_net": 0.0,
        })

    for key, value in (final.get("freight_owner_city") or {}).items():
        nation = str(key).split("|")[0]
        bucket(nation)["received"] += as_float(value)
    for key, value in (final.get("freight_route") or {}).items():
        origin, _, dest = str(key).partition(">")
        value = as_float(value)
        bucket(origin)["received"] += value
        if dest:
            bucket(dest)["paid"] += value
        if dest and dest != origin:
            bucket(origin)["cross_received"] += value
            bucket(dest)["cross_paid"] += value
    for nation, row in out.items():
        row["net"] = row["received"] - row["paid"]
        row["cross_net"] = row["cross_received"] - row["cross_paid"]
    return out


def shipments_by_day(run: dict[str, Any]) -> list[dict[str, float]]:
    rows: list[dict[str, float]] = []
    for row in r3_rows(run):
        flows = row.get("flows") or {}
        rows.append({
            "day": as_float(row.get("day", 0)),
            "food": as_float(flows.get("shipments_food", 0.0)),
            "goods": as_float(flows.get("shipments_goods", 0.0)),
            "national": as_float(flows.get("shipments_national", 0.0)),
        })
    for row in rows:
        row["total"] = row["food"] + row["goods"] + row["national"]
    return rows


def transport_series(run: dict[str, Any]) -> list[dict[str, float]]:
    return [{
        "day": as_float(row.get("day", 0)),
        "transport_cash": as_float(row.get("transport_cash", 0.0)),
        "return_today": as_float(row.get("transport_return_today", 0.0)),
    } for row in r3_rows(run)]


def fmt(value: float, digits: int = 2) -> str:
    return f"{value:,.{digits}f}".replace(",", " ")


def millions(value: float) -> str:
    return f"{value / 1e6:,.1f} M".replace(",", " ")


def main() -> int:
    # Console do Windows em cp1252 não aceita pt-BR acentuado; o script força
    # UTF-8 na saída (arquivo de log e terminal moderno já vêm em UTF-8).
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--on", required=True)
    parser.add_argument("--off", required=True)
    parser.add_argument("--isolate-on", default="",
                        help="rodada ON só com `national_layer` (isola o frete)")
    parser.add_argument("--json-out", default="")
    parser.add_argument("--top", type=int, default=20)
    args = parser.parse_args()

    on = load(args.on)
    off = load(args.off)
    iso = load(args.isolate_on) if args.isolate_on else None
    report: dict[str, Any] = {"on": args.on, "off": args.off}

    print("=" * 78)
    print("R3b diagnóstico — comida ON (camada nacional + frete ao dono) × OFF")
    print("=" * 78)

    # 1. Unidade do drift -----------------------------------------------------
    print("\n[1] UNIDADE DO DRIFT")
    for label, run in (("ON", on), ("OFF", off)) + \
            ((("ON sem frete", iso),) if iso else ()):
        start = as_float(run.get("money_start", 0.0))
        end = as_float(run.get("money_end", 0.0))
        drift = as_float(run.get("drift", 0.0))
        report.setdefault("drift", {})[label] = {
            "raw": drift, "pct": drift * 100.0}
        print(f"  {label:13s} drift(JSON)={drift:.10f}  = {drift * 100.0:.4f}% "
              f"| max_daily={as_float(run.get('max_daily_drift', 0.0)):.6f}")
        print(f"                money_start={start:.2f} money_end={end:.2f} "
              f"Δ/start={(end - start) / start * 100.0:.4f}%")
    print("  gate histórico do harness: |drift| < 0,03 na MESMA fração do JSON")
    print("  (0,03 = 3%); '1,0528%' e '0,010528' são o MESMO número.")

    # 2. Portão de comida no fecho -------------------------------------------
    print("\n[2] PORTÃO DE COMIDA NO FECHO (média de 30 d por nação, gate 0,975)")
    for label, run in (("ON", on), ("OFF", off)) + \
            ((("ON sem frete", iso),) if iso else ()):
        gate = run.get("food_gate", {})
        print(f"  {label:13s} abaixo={int(gate.get('below_gate', 0))}/{int(gate.get('nations', 0))} "
              f"mediana={as_float(gate.get('median', 0.0)):.4f} "
              f"média={as_float(gate.get('mean', 0.0)):.4f} "
              f"(drift {as_float(run.get('drift', 0.0)) * 100.0:.4f}%)")
    if iso:
        print("  leitura: ON sem frete isola o R3a; a diferença para o ON mede o "
              "frete ao dono.")

    # 3. Divergência dia a dia ------------------------------------------------
    print("\n[3] DIVERGÊNCIA DIA A DIA")
    on_rows, off_rows = series_rows(on), series_rows(off)
    print(f"  linhas da série: ON={len(on_rows)} OFF={len(off_rows)}")
    div = first_divergence(on_rows, off_rows)
    report["divergence"] = div
    print(f"  1º dia com conjunto 'abaixo do gate' diferente: {div['daily_set']}")
    print(f"  1º dia com a JANELA de 30 d diferente .........: {div['window']}")
    print(f"  1º dia com a mediana da janela diferente ......: {div['median']}")
    for label, rows in (("ON", on_rows), ("OFF", off_rows)):
        d_gate, v_gate = peak_day(rows, "below_gate")
        d_win, v_win = peak_day(rows, "below_gate_window")
        print(f"  {label:3s} pico diário={int(v_gate):3d} (dia {d_gate:3d}) | "
              f"pico da janela 30 d={int(v_win):3d} (dia {d_win:3d})")
    if iso:
        iso_rows = series_rows(iso)
        if iso_rows:
            d_win, v_win = peak_day(iso_rows, "below_gate_window")
            print(f"  ON sem frete: pico da janela 30 d={int(v_win)} (dia {d_win})")

    # 4. Nações que mais pioram ----------------------------------------------
    print(f"\n[4] AS {args.top} NAÇÕES QUE MAIS PIORAM NO ON (dias com fome)")
    on_hunger, off_hunger = hunger_days(on_rows), hunger_days(off_rows)
    on_gate, off_gate = gate_map(on), gate_map(off)
    on_final, off_final = r3_final(on), r3_final(off)
    freight = freight_by_nation(on_final)
    nations = set(on_hunger) | set(off_hunger) | set(on_gate) | set(off_gate)
    rows: list[dict[str, Any]] = []
    for nation in nations:
        rows.append({
            "nation": nation,
            "hunger_on": on_hunger.get(nation, 0),
            "hunger_off": off_hunger.get(nation, 0),
            "delta": on_hunger.get(nation, 0) - off_hunger.get(nation, 0),
            "gate_on": on_gate.get(nation, 0.0),
            "gate_off": off_gate.get(nation, 0.0),
            "gate_delta": on_gate.get(nation, 0.0) - off_gate.get(nation, 0.0),
        })
    rows.sort(key=lambda row: (-row["delta"], row["gate_delta"]))
    report["nations"] = rows[:args.top]
    print(f"  {'nação':5s} {'dias ON':>7s} {'dias OFF':>8s} {'Δ dias':>7s} "
          f"{'30d ON':>7s} {'30d OFF':>8s} {'Δ 30d':>8s} "
          f"{'frete rec':>10s} {'x-borda pag':>12s} {'líq x-borda':>12s}")
    for row in rows[:args.top]:
        frt = freight.get(row["nation"], {})
        print(f"  {row['nation']:5s} {row['hunger_on']:7d} {row['hunger_off']:8d} "
              f"{row['delta']:+7d} {row['gate_on']:7.3f} {row['gate_off']:8.3f} "
              f"{row['gate_delta']:+8.3f} "
              f"{millions(frt.get('received', 0.0)):>10s} "
              f"{millions(frt.get('cross_paid', 0.0)):>12s} "
              f"{millions(frt.get('cross_net', 0.0)):>12s}")
    total_on = sum(on_hunger.values())
    total_off = sum(off_hunger.values())
    print(f"  soma de dias-nação com fome: ON={total_on} OFF={total_off} "
          f"Δ={total_on - total_off:+d}")

    # 5. Frete por origem/destino --------------------------------------------
    print("\n[5] FRETE AO DONO — QUEM RECEBE (origem) E QUEM PAGA (destino)")
    totals = on_final.get("totals") or {}
    report["freight"] = freight
    print(f"  ON  freight_owner total={millions(as_float(totals.get('freight_owner', 0.0)))} "
          f"(cross-border {millions(as_float(totals.get('freight_cross_border', 0.0)))}, "
          f"nacional {millions(as_float(totals.get('national_freight', 0.0)))})")
    print(f"  OFF freight_owner total={millions(as_float((off_final.get('totals') or {}).get('freight_owner', 0.0)))} "
          f"(sem a flag o frete é creditado ao próprio comprador)")
    top_recv = sorted(freight.items(), key=lambda item: -item[1]["received"])
    print(f"  {'nação':5s} {'recebido':>12s} {'pago':>12s} {'líquido':>12s} "
          f"{'x-borda rec':>13s} {'x-borda pag':>13s}")
    for nation, row in top_recv[:args.top]:
        print(f"  {nation:5s} {millions(row['received']):>12s} "
              f"{millions(row['paid']):>12s} {millions(row['net']):>12s} "
              f"{millions(row['cross_received']):>13s} "
              f"{millions(row['cross_paid']):>13s}")

    # 6. transport_cash -------------------------------------------------------
    print("\n[6] VASO `transport_cash` (estoque legado) E A RAMPA")
    for label, run in (("ON", on), ("OFF", off)):
        rows_t = transport_series(run)
        totals_t = r3_final(run).get("totals") or {}
        if not rows_t:
            print(f"  {label:3s} sem série (sonda desligada)")
            continue
        by_day = {int(row["day"]): row for row in rows_t}
        samples = " ".join(
            f"d{day}={millions(by_day[day]['transport_cash'])}"
            for day in SAMPLE_DAYS if int(day) in by_day)
        returned = as_float(totals_t.get("transport_cash_return", 0.0))
        fraction = as_float(r3_final(run).get(
            "transport_cash_return_daily_frac", 0.0))
        print(f"  {label:3s} {samples}")
        print(f"      rampa devolvida no ano={millions(returned)} "
              f"| restante no fecho={millions(rows_t[-1]['transport_cash'])} "
              f"| frac={fraction:.5f}")

    # 7. Embarques por dia ----------------------------------------------------
    print("\n[7] EMBARQUES/DIA (teto compartilhado 1024 com a camada nacional)")
    ship_stats: dict[str, Any] = {}
    on_ship = shipments_by_day(on)
    off_ship = shipments_by_day(off)
    for label, rows_s in (("ON", on_ship), ("OFF", off_ship)):
        if not rows_s:
            continue
        count = len(rows_s)
        food = sum(row["food"] for row in rows_s) / count
        goods = sum(row["goods"] for row in rows_s) / count
        national = sum(row["national"] for row in rows_s) / count
        peak = max(rows_s, key=lambda row: row["total"])
        saturated = [row for row in rows_s if row["total"] >= SHIPMENT_CAP]
        over = [row for row in rows_s if row["total"] > SHIPMENT_CAP]
        ship_stats[label] = {
            "food_mean": food, "goods_mean": goods, "national_mean": national,
            "total_mean": (food + goods + national),
            "peak_day": int(peak["day"]), "peak_total": peak["total"],
            "saturated_days": len(saturated), "over_cap_days": len(over),
            "food_mean_saturated": (
                sum(row["food"] for row in saturated) / len(saturated)
                if saturated else 0.0),
        }
        print(f"  {label:3s} comida={food:6.1f}/dia não-comida={goods:6.1f}/dia "
              f"nacional={national:6.1f}/dia total={food + goods + national:6.1f}/dia")
        print(f"      pico dia {int(peak['day'])}={peak['total']:.0f} | "
              f"dias >= {SHIPMENT_CAP}: {len(saturated)} | "
              f"dias > {SHIPMENT_CAP}: {len(over)}")
    report["shipments"] = ship_stats

    if on_ship and off_ship:
        by_day_off = {int(row["day"]): row for row in off_ship}
        worse = [row for row in on_ship
                 if int(row["day"]) in by_day_off
                 and row["food"] < by_day_off[int(row["day"])]["food"]]
        deltas = sorted(row["food"] - by_day_off[int(row["day"])]["food"]
                        for row in on_ship if int(row["day"]) in by_day_off)
        if deltas:
            median_delta = deltas[len(deltas) // 2]
            print(f"  comida/dia ON < OFF em {len(worse)}/{len(deltas)} dias "
                  f"(Δ mediano {median_delta:+.1f} embarques)")
        # Hipótese (c): o teto é compartilhado e a camada nacional (não-comida)
        # consome ANTES da comida. Separa os dias no teto dos dias livres.
        split: dict[str, Any] = {}
        for label, predicate in (("dias_no_teto", lambda row: row["total"] >= SHIPMENT_CAP),
                                 ("dias_livres", lambda row: row["total"] < SHIPMENT_CAP)):
            days = [row for row in on_ship if predicate(row)
                    and int(row["day"]) in by_day_off]
            if not days:
                continue
            food_on = sum(row["food"] for row in days) / len(days)
            food_off = sum(by_day_off[int(row["day"])]["food"] for row in days) / len(days)
            nat_on = sum(row["national"] for row in days) / len(days)
            split[label] = {"days": len(days), "food_on": food_on,
                            "food_off": food_off, "national_on": nat_on}
            print(f"  {label:12s} n={len(days):3d} comida ON={food_on:6.1f} "
                  f"OFF={food_off:6.1f} (Δ {food_on - food_off:+6.1f}) "
                  f"| nacional ON={nat_on:6.1f}")
        report["shipments"]["split"] = split

    # 8. Fome × frete ---------------------------------------------------------
    print("\n[8] FOME × FRETE (correlação por nação)")
    pairs_net = [(float(freight.get(row["nation"], {}).get("net", 0.0)),
                  float(row["delta"])) for row in rows
                 if row["nation"] in freight]
    pairs_recv = [(float(freight.get(row["nation"], {}).get("received", 0.0)),
                   float(row["delta"])) for row in rows
                  if row["nation"] in freight]
    pairs_paid = [(float(freight.get(row["nation"], {}).get("paid", 0.0)),
                   float(row["delta"])) for row in rows
                  if row["nation"] in freight]
    pairs_cross_paid = [(float(freight.get(row["nation"], {}).get("cross_paid", 0.0)),
                         float(row["delta"])) for row in rows
                        if row["nation"] in freight]
    top_n = {row["nation"] for row in rows[:args.top]}
    top_recv_n = {nation for nation, _ in top_recv[:args.top]}
    report["correlation"] = {
        "spearman_net": spearman(pairs_net),
        "spearman_received": spearman(pairs_recv),
        "spearman_paid": spearman(pairs_paid),
        "spearman_cross_paid": spearman(pairs_cross_paid),
        "top_worse_in_top_receivers": len(top_n & top_recv_n),
    }
    print(f"  Spearman(Δ dias com fome, frete líquido recebido) = {spearman(pairs_net):+.3f}")
    print(f"  Spearman(Δ dias com fome, frete recebido)         = {spearman(pairs_recv):+.3f}")
    print(f"  Spearman(Δ dias com fome, frete pago)             = {spearman(pairs_paid):+.3f}")
    print(f"  Spearman(Δ dias com fome, frete pago entre países)= {spearman(pairs_cross_paid):+.3f}")
    print(f"  das {args.top} nações que mais pioram, "
          f"{len(top_n & top_recv_n)} estão entre as {args.top} que mais recebem frete")
    payers = [row for row in rows[:args.top]
              if freight.get(row["nation"], {}).get("net", 0.0) < 0.0]
    print(f"  das {args.top} que mais pioram, {len(payers)} são pagadoras LÍQUIDAS "
          f"de frete (net < 0)")

    print("\nSem conclusão automática: os números acima é que sustentam ou "
          "derrubam cada hipótese.")

    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=2, ensure_ascii=False)
        print(f"\n[out] {args.json_out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
