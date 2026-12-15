# Extracao nomeada + mix estatal - leva 1 (quick win)

Status: IMPLEMENTADO (apresentacao + dado; nenhuma regra economica mudou).
Branch `feature/named-extraction`, base `466601fc` (main), 2026-12-14.
Spec: `docs/economy/extraction_companies.md`.

## 1. O que entrou

- **Mapa de setor corrigido** em `core/economy/group_namer.gd`:
  `SECTOR_TO_BUSINESS` manda `mining -> mining` e `wood -> forestry` (antes os
  dois viravam `construction` / "Construtora"); `oil_gas`, `forestry`,
  `fishing` e `livestock` tambem tem setor proprio. `business_sector_for()`
  resolve pelo setor do bem e, quando o grupo expoe `dominant_good` (ou mapa
  opcional `dominant_good_by_group`), pela regra da spec: `energy` + `oil`/`gas`
  -> `oil_gas`, `energy` + `coal`/`uranium` -> `mining`, `food` + `meat` ->
  `livestock`. Sem bem dominante, `energy` continua `energy` e `food` continua
  `food_service` (nao inventa setor). `name_groups()` aceita o mapa opcional;
  o fallback por id de grupo continua deterministico.
- **5 setores de nome novos** (`mining`, `oil_gas`, `forestry`, `fishing`,
  `livestock`) nas 32 linguas: fonte curada em
  `tools/business_names_data/_extraction_sectors.py` (1 `sector_word` + 10
  `types` por lingua/setor; nao latinas com "Romanizado|Nativo"); injecao
  explicita no `tools/build_business_names.py`; 32 JSONs de lingua
  regenerados pelo builder (26 setores = 20 + energy + 5 de extracao).
- **Catalogo de empresas nomeadas de extracao** por nacao e setor modelado:
  `data/definitions/economy/extraction_companies.json`, gerado por
  `tools/gen_extraction_company_names.gd` (mesmo desenho das 1.074 eletricas):
  179 nacoes x 4 setores modelados x 6 slots = **4.296 empresas ficticias**,
  semente `absi(hash("<ISO3>:<sector>:<slot>")) % 100000`, `name_status =
  "present"` em todas, `owner_kind` nacional = `state` quando o mix declarado
  tem `state_share > 0` e `national` caso contrario. Nenhum nome real.
- **Mix de propriedade como dado**: `data/definitions/economy/extraction_ownership.json`
  (contrato da spec secao 3: 5 setores, `default_state_share = 0.0`, bandas
  fechadas, 61 nacoes com entrada, 93 entradas setor-nacao, 13 `by_good`,
  fontes publicas por entrada; `fishing` com `modeled: false`, `goods: []`,
  sem fracoes). **O mix NAO e' aplicado nesta leva:** `owner` do seed continua
  exatamente o de hoje (`extraction_2025.json` intocado; os indicadores e os
  tres hashes da sonda sao identicos ao pin). A leitura pelo
  `tools/build_extraction_seed.py` no lugar de `STATE_OIL_GAS` fica para a
  aplicacao do mix (leva 2), que muda fluxo de dinheiro e exige plano proprio.
- **Pesca**: declarada `modeled: false` nos dois dados; fora do catalogo e sem
  fracao/entrada de nacao. Os validadores recusam fracao de pesca.
- **Validadores/testes**: `tools/validate_extraction_names.py` (+
  `tools/extraction_brand_denylist.txt`), `tools/validate_extraction_ownership.py`,
  `tools/extraction_naming_test.gd`; `validate_business_names.py` e
  `validate_energy_names.py` atualizados para 26 setores; `business_name_test`
  atualizado (26 setores).

### Ajustes declarados de banda (contrato x ancoras da spec)

A espec usa bandas fechadas `minority 0.10-0.35`, `mixed 0.40-0.60`,
`majority 0.65-0.90`, `monopoly 1.0`. Nos pontos em que a tabela da spec
descreve outro intervalo (ex.: CHL "mixed 0.25-0.35", BRA 0.60, ARG 0.51,
IND ~0.60), o `state_share` foi mantido no valor declarado/ancora e a `band`
foi escolhida como a banda fechada que contem o ponto:
CHL 0.30/minority; BRA 0.60/mixed; ARG 0.51/mixed; IND oil_gas 0.65/majority.
`validate_extraction_ownership.py` exige `state_share` dentro da banda em toda
entrada e `sources` nao vazio quando `basis != "declared"`.

## 2. Amostra de 10 empresas de 5 paises (catalogo)

```
BRA/mining/national: Operações de Mineração Brasília (owner=national)
BRA/mining/private: Mineração S.A. Rodrigues (owner=national)
CHL/mining/national: Compañía de Minería Europa (owner=state)
CHL/mining/private: Minería S.A. Fernández (owner=national)
MMR/forestry/national: Duangdee Pamai (owner=state)
MMR/forestry/private: Rattanaporn Bor. Pamai Borisat mahachon chamkat (owner=national)
NAM/livestock/national: Union Livestock Operations Windhoek (owner=state)
NAM/livestock/private: Ward Livestock Corporation (owner=national)
SAU/oil_gas/national: Shuraka' Al-naft wa al-ghaz Riyadh (owner=state)
SAU/oil_gas/private: Sharikat Al-naft wa al-ghaz Qadim (owner=national)
```

Cobertura do catalogo: 179 nacoes, 4 setores modelados, 4.296 empresas
(national=716, regional=2.148, private=1.432, `no_data=0`).

## 3. Verificacao

- `python tools/build_business_names.py` -> 32 linguas, 206 culturas.
- `python tools/validate_business_names.py` -> OK (26 setores x 10 tipos).
- `python tools/validate_energy_names.py` -> OK (26 setores; energy intacto).
- `python tools/validate_extraction_names.py` -> OK (32 linguas x 26 setores,
  extracao 1+10, denylist limpa; catalogo 179 nacoes, 4 setores, 4.296 nomes,
  0 no_data).
- `python tools/validate_extraction_ownership.py` -> OK (5 setores, 4 modelados
  + fishing modeled=false sem fracoes; 61 nacoes, 93 setor-nacao, 13 by_good;
  default 0.0).
- `tools/run_tests.ps1 -List extraction_naming_test,business_name_test`:
  2/2 verdes (exit 0).
- `sim_unit_tests` (build unit tests do HEAD em `G:/opengs_tmp/extract/build-unit-tests`,
  sem mudanca em `gdextension/src`): **690/690 casos, 44.449 assercoes, exit 0**.
- **Sonda Release 10 d** sob lock (`G:/opengs_tmp/extract/e10.json`, args
  `--days=10 --b2b=1 --power-fuel=1 --power-building=1 --gate --max-stall=3
  --profile-jsonl=...`, `OGS_THREADS=4`, DLL release `kind=release`):
  `gate_ok=true`, `final_day=10`, `invariant_violations=0`, `stalled_days=0`,
  `bankruptcies=0`, `service_bankruptcies=0`, `wall_s=33,512`.
  Tres hashes **identicos ao pin** (`G:/opengs_tmp/mt/fix10b/probe_4.json`,
  N=4):
  `trajectory=9ec96edd7f0f85ec398e28af3cba130801f24c9c316712c1b6e872ffcb176972`,
  `save=5ecf4f12936e4b5de5eca54bfd6508839b050a46316b016902339096f0c71181`,
  `status=f5f287b095054be116a88857c462e74b98aa47e613e18a46ccd1fe80f3ab2d4d`.
  `money_end` identico (6.584.008.468,56837); indicadores de extracao
  (`b2b.demand_t` e `b2b.blocked_cash_t` para coal, iron, copper, bauxite, oil,
  gas, wood, meat) com diferenca maxima **0,0** vs pin; `food_gate_v2` igual
  (1/179 abaixo, PNG; mediana 1,0000). Nenhum dinheiro novo fora das portas
  Money (zero mudanca de regra/save/status).

## 4. Fora desta leva / pendencias declaradas

- Campo so' leitura `dominant_good` no C++ (`get_groups`/`get_group_ranking`)
  nao foi mexido para manter a sonda byte-identica ao pin; o `GroupNamer` ja'
  le o campo se ele existir no dicionario do grupo (ou recebe mapa opcional).
- Aplicar o mix (trocar `owner`/`state_owned`/orcamento) e fazer
  `build_extraction_seed.py` ler o JSON ficam para a leva 2, com flag e gate
  proprios.
- Pesca segue fora (sem bem/ativo/deposito).
