#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Gera a semente inicial de extração do jogo a partir de produção REAL 2024.

Entradas (versionadas; nenhuma rede):
  tools/data/extraction_production_2024.json  producao por pais + fontes
  data/definitions/natural/deposits.json      reservas/posicao/dono das jazidas
  data/definitions/scenario/cities.json       roster de cidades (x/y/landmass)
  gdextension/src/sim/ai/ai_templates.cpp     jobs/wage/opex/capital por tonelada

Saidas:
  data/definitions/natural/extraction_2025.json   auditoria por pais/recurso
  data/definitions/scenario/extraction_initial.json  construcoes semeadas

Regra de conversao (documentada, sem numero magico):
  producao_jogo(pais, recurso) = participacao_real(pais) x ALVO_MUNDIAL(recurso)
  ALVO_MUNDIAL = producao/dia medido no baseline 090dbd1 em
  tools/diag_extraction_market.gd (dia 365, IA+urbano) -- e o quanto o modelo
  consome; a producao real define a PARTICIPACAO de cada pais, nao a escala
  absoluta (o jogo modela um recorte da economia energetica/industrial real).

Re-baseline P2 (ESCALA §17.15): gas e fosfato NAO usam o baseline antigo. O
  ALVO_MUNDIAL deles e a producao REAL 2024/dia do proprio arquivo de producao
  (world_total_kt_year x 1000 / 365): gas = Energy Institute Statistical
  Review 2025 (dados 2024); fosfato = USGS MCS 2025 (2024e). Sem numero
  duplicado no codigo: a fonte fica em extraction_production_2024.json.

Alocacao: a producao do pais vai para as cidades donas das jazidas reais,
proporcional a reserva recuperavel por cidade (mesma regra A1 de
GeographyService.assign_deposits: cidade da mesma nacao mais proxima do ponto,
na mesma massa de terra). O total do pais NUNCA muda; so a divisao interna.

Uso:
  python tools/build_extraction_seed.py [--check]
"""
import argparse
import json
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'data', 'definitions', 'natural', 'extraction_production_2024.json')
DEPOSITS = os.path.join(ROOT, 'data', 'definitions', 'natural', 'deposits.json')
CITIES = os.path.join(ROOT, 'data', 'definitions', 'scenario', 'cities.json')
TEMPLATES = os.path.join(ROOT, 'gdextension', 'src', 'sim', 'ai', 'ai_templates.cpp')
OUT_AUDIT = os.path.join(ROOT, 'data', 'definitions', 'natural', 'extraction_2025.json')
OUT_BUILDINGS = os.path.join(ROOT, 'data', 'definitions', 'scenario',
                             'extraction_initial.json')

# Alvo mundial medido no baseline 090dbd1 (dia 365, sold/dia do mercado):
# tools/diag_extraction_market.gd -> corpus de mercado. Fonte do numero, nao
# estimativa: e a demanda que o modelo atende hoje. Vale para as commodities
# ainda NAO re-ancoradas; gas e fosfato saem de REAL_TARGET_COMMODITIES.
WORLD_TARGET_T_DAY = {
    'oil': 2616.5,
    'coal': 258.5,
    'iron': 18278.9,
    'copper': 3726.3,
    'bauxite': 6506.7,
}
# P2 (§17.15): o alvo destas commodities e a producao REAL 2024/dia, derivada
# do `world_total_kt_year` do arquivo de producao (fonte citada em
# `_meta.sources`). Nao ha numero duplicado aqui.
REAL_TARGET_COMMODITIES = ('gas', 'phosphate')
BASIS = ('gas/fosfato: producao real 2024/dia (world_total_kt_year x 1000 / '
         '365), fonte em extraction_production_2024.json; demais: sold/dia do '
         'mercado no dia 365 do baseline 090dbd1 '
         '(tools/diag_extraction_market.gd, IA+urbano); a producao real de '
         '2024 entra como PARTICIPACAO por pais')

# Paises cuja producao de petroleo/gas e majoritariamente de empresa estatal
# (dono "state"). Para os demais bens o padrao e "private" (grupos semeados a
# partir do ativo). Justificativa por pais em extraction_2025.json.
STATE_OIL_GAS = {
    'ARE', 'SAU', 'QAT', 'KWT', 'LBY', 'IRQ', 'IRN', 'DZA', 'NGA', 'VEN',
    'NOR', 'RUS', 'KAZ', 'AZE', 'OMN', 'BHR', 'TKM', 'UZB', 'IDN', 'MYS',
    'VNM', 'COG', 'AGO', 'ECU', 'BOL', 'COL', 'BRA', 'MEX',
}
STATE_BY_COMMODITY = {
    'coal': {'CHN', 'IND'},
}

COMMODITY_MIN_T_DAY = 0.5  # abaixo disso nao vale uma construcao (piso de dado)


def load_json(path):
    with open(path, encoding='utf-8') as handle:
        return json.load(handle)


def parse_templates():
    """Le kPrimaries de ai_templates.cpp: jobs/t, salario, opex/t, capital."""
    text = open(TEMPLATES, encoding='utf-8').read()
    block = text.split('kPrimaries[] = {', 1)[1].split('};', 1)[0]
    out = {}
    for match in re.finditer(r'\{"([a-z_]+)",\s*([0-9.]+),\s*([0-9.]+),\s*'
                             r'([0-9.]+),\s*([0-9.]+)\}', block):
        name = match.group(1)
        out[name] = {
            'jobs_per_ton': float(match.group(2)),
            'wage': float(match.group(3)),
            'opex_per_ton': float(match.group(4)),
        }
    # capital_per_capacity das receitas nao vale para primarios; o nucleo usa
    # kCapitalPerCapacity (2000) para minas/pocos.
    for name in out:
        out[name]['capital_per_capacity'] = 2000.0
    return out


def nearest_city(cities, tag, point):
    """Espelha GeographyService._nearest_city_of_nation (mesma massa de terra)."""
    px, py = point
    overall = None
    best = None
    for city in cities:
        d = (city['x'] - px) ** 2 + (city['y'] - py) ** 2
        if best is None or d < best:
            best = d
            overall = city
    landmass = overall.get('landmass', '') if overall else ''
    best = None
    chosen = None
    fallback = None
    fallback_best = None
    for city in cities:
        if city.get('nation') != tag:
            continue
        d = (city['x'] - px) ** 2 + (city['y'] - py) ** 2
        if fallback_best is None or d < fallback_best:
            fallback_best = d
            fallback = city
        if landmass and city.get('landmass') != landmass:
            continue
        if best is None or d < best:
            best = d
            chosen = city
    city = chosen or fallback
    return city['id'] if city else ''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true',
                        help='confere as saidas contra o disco, sem gravar')
    args = parser.parse_args()

    source = load_json(SRC)
    deposits = load_json(DEPOSITS)['deposits']
    cities = load_json(CITIES)
    templates = parse_templates()

    # Alvo efetivo: baseline para o que nao foi re-ancorado; producao real
    # 2024/dia para gas e fosfato (P2, ESCALA §17.15). O total real do mundo
    # divide as participacoes; o que nao esta no arquivo de producao continua
    # fora do seed (coverage_of_world declara o recorte, nao inventa pais).
    world_targets = dict(WORLD_TARGET_T_DAY)
    for commodity in REAL_TARGET_COMMODITIES:
        block = source['commodities'].get(commodity)
        if block:
            world_targets[commodity] = (
                float(block['world_total_kt_year']) * 1000.0 / 365.0)

    # 1. Deposito -> cidade (regra A1) e reserva recuperavel por cidade/recurso.
    reserve_by_city = {}
    for deposit in deposits:
        if deposit.get('facility'):
            continue
        tag = deposit.get('owner', '')
        resource = deposit.get('resource', '')
        if not tag or resource not in world_targets:
            continue
        city_id = nearest_city(cities, tag, (float(deposit.get('px', 0.0)),
                                             float(deposit.get('py', 0.0))))
        if not city_id:
            continue
        key = (city_id, resource)
        reserve = float(deposit.get('recoverable_kt',
                                    deposit.get('quantity_kt', 0.0)))
        entry = reserve_by_city.setdefault(key, {'reserve': 0.0, 'deposits': 0})
        entry['reserve'] += reserve
        entry['deposits'] += 1

    audit = {
        '_meta': {
            'version': 1,
            'generated_by': 'tools/build_extraction_seed.py',
            'inputs': {
                'production': 'data/definitions/natural/extraction_production_2024.json',
                'deposits': 'data/definitions/natural/deposits.json',
                'cities': 'data/definitions/scenario/cities.json',
                'templates': 'gdextension/src/sim/ai/ai_templates.cpp kPrimaries',
            },
            'method': ('producao do pais = participacao real 2024 x alvo mundial '
                       'do jogo; alvo = producao real 2024/dia para gas/fosfato '
                       'e sold/dia do baseline 090dbd1 para as demais; alocacao '
                       'interna pela reserva recuperavel das cidades donas das '
                       'jazidas (regra A1 de GeographyService.assign_deposits)'),
            'scale_basis': BASIS,
            'world_targets_t_day': {key: round(value, 4)
                                    for key, value in sorted(world_targets.items())},
            'export_ceiling_factor': 1.2,
            'export_ceiling_note': ('a cidade exporta a producao com a mesma '
                                    'folga de 1,2 que a IA usa (kExportCapacityFactor); '
                                    'o preco local fica ~1,1-1,3x o preco-base e '
                                    'nao vai ao teto de 3x'),
            'confidence': ('producao: published_aggregate (EI 2025/USGS MCS 2025); '
                           'alvo do jogo: producao real 2024/dia em gas/fosfato '
                           'e medido no baseline nas demais; alocacao interna: '
                           'proxy por reserva (nao e producao por campo)'),
        },
        'commodities': {},
        'unallocated': [],
    }
    buildings = []
    for commodity, target in world_targets.items():
        block = source['commodities'].get(commodity)
        if not block:
            continue
        countries = block['countries']
        world_real = float(block['world_total_kt_year'])
        total_real_listed = sum(float(v) for v in countries.values())
        produced_total = 0.0
        rows = {}
        for tag in sorted(countries):
            real = float(countries[tag])
            if real <= 0.0:
                continue
            share = real / world_real
            game_t_day = share * target
            city_reserves = {city: info for (city, res), info in
                             reserve_by_city.items() if res == commodity
                             and _city_nation(cities, city) == tag}
            if not city_reserves:
                audit['unallocated'].append({
                    'nation': tag, 'commodity': commodity,
                    'production_kt_year': round(real, 3),
                    'game_t_day': round(game_t_day, 6),
                    'reason': 'sem deposito/cidade dona no cenario',
                })
                continue
            reserve_total = sum(info['reserve'] for info in city_reserves.values())
            if reserve_total <= 0.0:
                audit['unallocated'].append({
                    'nation': tag, 'commodity': commodity,
                    'production_kt_year': round(real, 3),
                    'reason': 'reserva recuperavel zero',
                })
                continue
            owner = 'private'
            if commodity in ('oil', 'gas') and tag in STATE_OIL_GAS:
                owner = 'state'
            if tag in STATE_BY_COMMODITY.get(commodity, set()):
                owner = 'state'
            template = templates[commodity]
            allocations = []
            ordered = sorted(city_reserves.items(), key=lambda kv: -kv[1]['reserve'])
            capacities = [(city_id, game_t_day * info['reserve'] / reserve_total)
                          for city_id, info in ordered]
            # O residuo do rateio (arredondamento/participacoes) volta para a
            # maior cidade: a soma do pais e EXATA.
            residual = game_t_day - sum(value for _, value in capacities)
            kept = [(city, value) for city, value in capacities
                    if value >= COMMODITY_MIN_T_DAY]
            dropped = sum(value for _, value in capacities if value < COMMODITY_MIN_T_DAY)
            if kept:
                kept[0] = (kept[0][0], kept[0][1] + residual + dropped)
            for city_id, capacity in kept:
                info = city_reserves[city_id]
                entry = {
                    'id': 'SEED-%s-%s-%s' % (commodity.upper(), tag, city_id),
                    'building_id': 'seed_%s_%s_%s' % (commodity, tag.lower(),
                                                      city_id.lower()),
                    'city_id': city_id,
                    'name': '%s - %s (semente 2024)' % (city_id, commodity),
                    'resource': commodity,
                    'output_tons_per_day': round(capacity, 4),
                    'export_ceiling_t_per_day': round(capacity * 1.2, 4),
                    'owner': owner,
                    'jobs_per_ton': template['jobs_per_ton'],
                    'wage': template['wage'],
                    'opex_per_ton': template['opex_per_ton'],
                    'capital_per_capacity': template['capital_per_capacity'],
                }
                buildings.append(entry)
                allocations.append({
                    'city_id': city_id,
                    'capacity_t_day': round(capacity, 4),
                    'reserve_share': round(info['reserve'] / reserve_total, 4),
                })
                produced_total += capacity
            rows[tag] = {
                'production_kt_year': round(real, 3),
                'share_world': round(share, 6),
                'game_t_day': round(game_t_day, 4),
                'owner': owner,
                'cities': allocations,
            }
        audit['commodities'][commodity] = {
            'world_real_kt_year': round(world_real, 3),
            'world_listed_kt_year': round(total_real_listed, 3),
            'coverage_of_world': round(total_real_listed / world_real, 4)
            if world_real > 0 else 0.0,
            'world_game_t_day': target,
            'conversion': 'kt_real/ano / world_real x world_game_t_day',
            'countries': rows,
        }

    def write(path, payload):
        text = json.dumps(payload, ensure_ascii=False, indent=1, sort_keys=True) + '\n'
        if args.check:
            current = open(path, encoding='utf-8').read() if os.path.exists(path) else ''
            if current != text:
                print('DIFERENTE: ' + path)
                return False
            return True
        with open(path, 'w', encoding='utf-8', newline='\n') as handle:
            handle.write(text)
        return True

    ok = write(OUT_AUDIT, audit)
    ok = write(OUT_BUILDINGS, buildings) and ok
    total = sum(b['output_tons_per_day'] for b in buildings)
    print('extração: %d construções, %.1f t/d somadas' % (len(buildings), total))
    for commodity, target in world_targets.items():
        value = sum(b['output_tons_per_day'] for b in buildings
                    if b['resource'] == commodity)
        print('  %-8s %9.1f t/d (alvo %.1f)' % (commodity, value, target))
    print('nao alocados: %d' % len(audit['unallocated']))
    return 0 if ok else 1


def _city_nation(cities, city_id):
    for city in cities:
        if city['id'] == city_id:
            return city.get('nation', '')
    return ''


if __name__ == '__main__':
    sys.exit(main())
