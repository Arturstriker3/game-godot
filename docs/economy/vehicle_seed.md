# Semente dia-0 das fábricas de veículos (R8.6 — desenho)

**Estado:** IMPLEMENTADO na branch `feature/vehicle-seed` (D-158), atrás de
`rework.vehicle_seed` (default **OFF**; ON só nos gates). Decisões do dono,
dimensionamento e contrato de implementação nas seções 8–10.
**Data:** 17/12/2026. **Worktree:** `G:/projetos/opengs-wt-r8`.
**Branch / HEAD:** `feature/vehicle-seed` @ `89494e92` (base do R8.5).
**Escopo:** semente dia-0 de `truck` (caminhões), `cargo_ship` (navios) e
`cargo_plane` (aviões) nos produtores reais, para destravar a renovação de frota
da R8.5 (hoje `4,4235 / 1.067,6989 = 0,4143%` em 90 d).
**Regra de honestidade (10.1-E):** o que é medição está marcado como
*verificado/medido* com arquivo/linha ou sonda; o que é proposta deste desenho
está marcado como *proposta declarada* (`declared:balancing`), sem fingir fonte
que não existe no repositório.

---

## 0. Base verificada (código, dado e sonda)

| Fato | Onde foi verificado |
|---|---|
| Hoje **não existe semente dia-0 de veículo**. `bootstrap_industry.json` tem 24 bens (`chips`…`shoes`), nenhum é `truck`/`cargo_ship`/`cargo_plane`. | `data/definitions/economy/bootstrap_industry.json`; `gdextension/src/sim/bootstrap.cpp`; `gdextension/src/edge/definitions_loader.cpp:630-690`. |
| O seed por valor (`day0_goods`, default ON) cobre **16 categorias** (`clothes`, `shoes`, `phone`, `computer`, `gasoline`, `medicine`, `antibiotics`, `vaccines`, `furniture`, `luxury_furniture`, `appliances`, `alcohol`, `premium_spirits`, `jewelry`, `car`, `drone`); veículos **não** estão entre elas. | `data/definitions/economy/goods_production_2026.json` (`goods`); `gdextension/src/sim/goods_seed.cpp:332-569`. |
| A **semente das elétricas** é um dado de **capacidade absoluta por país/cidade**: `power_plants_2026_scaled.json` com `meta`, `by_nation` (`nation`, `total_mw`, `plants`, `by_fuel`), `by_city` e `plants[]`; aplicado por `core/economy/power_service.gd` (`apply_to_sim`, `set_power_definitions`). | `data/definitions/energy/power_plants_2026_scaled.json`; `core/economy/power_service.gd:35-84,193+`. |
| Os veículos **não têm âncora per-capita** em `needs.json`: `truck`/`cargo_ship`/`cargo_plane` aparecem só na lista institucional `vehicle_fleet` (`needs.json:228-235`), não em `levels.*.categories`. Logo `potential_demand_world`/`seed_industry` não têm âncora para eles (o caminho `producers × âncora × seed_fraction` daria `no_anchor`). | `data/definitions/economy/needs.json`; `gdextension/src/sim/potential_demand.cpp:321-377`; `bootstrap.cpp:196-204`. |
| `cargo_ship`/`cargo_plane` não são consumidos por nenhuma receita das 16 categorias e **não** têm planta dia-0; `chassis`, `engine`, `tires` e `batteries` **estão** no fecho transitivo das 16 (via `car`), mas `naval_hull`, `steel_structure`, `hardware`, `fuselage`, `special_alloy`, `carbon_fiber` e `electrical_material` **não**. | Fecho transitivo calculado sobre `data/definitions/economy/recipes.json` + `goods.json` (`kind=="raw"`) — método de `gdextension/src/sim/goods_seed.cpp:137-191`. |
| Receitas finais: `truck` = `chassis`+`engine`+`tires`+`batteries` (1:1); `cargo_ship` = `naval_hull`+`engine`+`electronic_components`+`electrical_material`+`sensors` (1:1); `cargo_plane` = `fuselage`+`engine`+`electronic_components`+`electrical_material`+`sensors` (1:1). Todas: `building: factory`, `sector: transport`, `yield 1.0`, `capital_per_capacity 9000.0`, `jobs_per_ton 3.5`, `wage 2.0`, `opex_per_ton 14.0`. 1 t = 1 veículo. | `data/definitions/economy/recipes.json` (`truck`, `naval_hull`, `cargo_ship`, `fuselage`, `cargo_plane`); `docs/economy/fleet_r8.md` (1 t = 1 veículo). |
| **Correção factual sobre MDG/RWA/KHM:** a capacidade dia-1 de `truck`/`cargo_ship`/`cargo_plane` na sonda de 90 d é **0,0**. As 3 fábricas de `truck` em MDG/RWA/KHM surgem **depois**, por investimento da IA (`investment_endogenous_industry=1`): primeiro dia com capacidade > 0 é **d35** (`truck`), **d42** (`cargo_ship`), **d36** (`cargo_plane` em GUY/MEX/TLS). Não é `seed_industry`; é a IA genérica instalando onde o retorno é maior. | `G:/opengs_tmp/r8/r85c_on90.json` (`goods_diag.*.daily[0].capacity_units = 0`; `capacity_avg30_by_nation`; `trajectory`); `r85c_on90.out.log:5553-5555`; `docs/economy/fleet_r8.md:925,945-946`. |
| Medido no d90 (gate R8.5 iteração 3): `truck` capacidade avg30 **11,8810 t/d** (KHM 2,03 / MDG 4,68 / RWA 5,17), d90 **15,4577 t/d**, output avg30 **0,01840 t/d**, output d90 0,05319; `cargo_ship` capacidade avg30 1,99 t/d (TLS), output 0; `cargo_plane` capacidade avg30 2,44 t/d (GUY/MEX/TLS), output 0. | `G:/opengs_tmp/r8/r85c_on90.json` (`goods_diag`); `docs/economy/fleet_r8.md:945-946`. |
| Medido no d90: B2B `tires` demanda **50,4628 t/d**, postado **45,5382**, casado **1,6610 nacional + 0,0281 mundial = 1,6892 t/d** (3,7% do postado); `chassis` 50,46/14,30/6,32; `engine` 55,04/18,19/10,03; `batteries` 74,66/17,16/9,75; `sensors` 5,13/2,01/1,22; `electrical_material` 4,58/postado ausente; `naval_hull` 1,99/postado 1,99/casado 0; `fuselage` 2,59/postado 2,59/casado 0. | `G:/opengs_tmp/r8/r85c_on90.json` (`b2b`). |
| Frota dia 0: `trucks 168.753`, `ships 8.604`, `planes 948` (total 178.305); atrito `kFleetAttritionMonth = 0.002` (por mês); compra `kFleetAcquisitionMaxVehiclesPerDay = 4.0`/pool/dia; `kFleetBudgetShare = 0.10`. | `gdextension/src/sim/sim_constants.h:824-850`; `r85c_on90.json` (`fleet_acquisition_diag.fleet_start`). |
| Baixas medidas em 90 d: **1.067,6989**. Comprados: **4,4235** (dom 0,0065 + intl 4,4170). Renovação: **0,4143%**. | `docs/economy/fleet_r8.md:942-945`; `r85c_on90.out.log:5546`. |
| O `seed_industry()` roda o bootstrap (G2) e depois `seed_goods_day0()`, restaura `bootstrap_construction_`, e só então promove prédios `private` a grupos (`promote_private_buildings_to_groups`) e reatribui donos de frota. | `gdextension/src/edge/definitions_loader.cpp:397-717` (ordem: 630-690 → 691-697 → 698 → 706 → 712). |

**Consequência de desenho:** a semente de veículos deve ser uma **tabela de
capacidade absoluta por país** (padrão da semente das elétricas), não o caminho
`producers × âncora × seed_fraction` do `bootstrap.cpp`, porque os 3 bens não
têm âncora per-capita. Isso está alinhado com a frase já registrada em
`fleet_r8.md:947`: "a semente dia-0 de produtores reais é a próxima leva".

---

## 1. Tabela de países e capacidades (proposta)

### 1.1 Formato — mesmo padrão da semente das elétricas

O dado proposto segue o **layout de `power_plants_2026_scaled.json`**:

```
meta       { version, source, params_source, generated_by, rule, ... }
by_good    { truck|ship|aircraft: { total_capacity_t_day, plants, ... } }
by_nation  { <ISO3>: { nation, good, plants, capacity_t_day, share } }
plants     [ { id, nation, good, recipe, capacity_t_day, city_rule } ]
```

A execução no núcleo segue o mesmo contrato de `seed_industry()` para as
plantas de referência (`build(...)` com receita, `strategic = true`,
`owner = private` — igual ao D4a do bootstrap — e `funding: "none"`, isto é,
ativo herdado do dia 0, sem débito de obra/orçamento; ver `bootstrap.cpp:394-401`
e `definitions_loader.cpp:665-676`). **Não** se usa `producers × anchor`: a
capacidade é o número da tabela.

Mapeamento de nomes: `truck` → bem `truck`; `ship` → bem `cargo_ship`;
`aircraft` → bem `cargo_plane`.

> **Números desta seção são PROPOSTA DECLARADA** (`params_source:
> "declared:balancing"`). A proporção segue a ordem de grandeza pública de
> produção (China maior em caminhões e navios; EUA/Europa maiores em aviões),
> mas **não há dataset de produção de veículos no repositório** (diferente de
> elétricas/GPPD, carvão/IEA, chips/SEMI). O dono decide se aprova os números
> como estão ou pede leva de dados (ex.: OICA/UNCTAD/relatórios setoriais)
> antes de implementar.

### 1.2 Caminhões — bem `truck` (total proposto: 20,0 t/dia; 9 plantas)

| País | Plantas | Capacidade (t/dia) | Share | Justificativa curta |
|---|---:|---:|---:|---|
| CHN | 2 | 9,0 (5,0 + 4,0) | 45% | maior produtor mundial de caminhões (leves a pesados), escala de exportação |
| USA | 1 | 3,0 | 15% | grande mercado doméstico, caminhões rodoviários pesados |
| JPN | 1 | 2,0 | 10% | produtor asiático de leves/médios e base de exportação |
| IND | 1 | 2,0 | 10% | grande mercado interno e produção de médios/leves |
| DEU | 1 | 1,0 | 5% | polo europeu de caminhões pesados |
| MEX | 1 | 1,0 | 5% | montagem integrada à América do Norte |
| KOR | 1 | 1,0 | 5% | produtor regional de leves/médios |
| BRA | 1 | 1,0 | 5% | maior polo produtor da América do Sul |
| **Total** | **9** | **20,0** | **100%** | |

### 1.3 Navios — bem `cargo_ship` (total proposto: 4,0 t/dia; 4 plantas)

| País | Plantas | Capacidade (t/dia) | Share | Justificativa curta |
|---|---:|---:|---:|---|
| CHN | 2 | 2,5 (1,5 + 1,0) | 62,5% | líder mundial em tonelagem de navios mercantes |
| KOR | 1 | 1,0 | 25% | segundo maior construtor naval (navios de maior valor) |
| JPN | 1 | 0,5 | 12,5% | terceiro polo, navios especializados |
| **Total** | **4** | **4,0** | **100%** | |

### 1.4 Aviões — bem `cargo_plane` (total proposto: 1,0 t/dia; 5 plantas)

| País | Plantas | Capacidade (t/dia) | Share | Justificativa curta |
|---|---:|---:|---:|---|
| USA | 1 | 0,4 | 40% | maior produtor de aviação comercial/pesada |
| DEU | 1 | 0,2 | 20% | parte europeia do duopólio Airbus |
| FRA | 1 | 0,2 | 20% | parte europeia do duopólio Airbus |
| BRA | 1 | 0,1 | 10% | produtor regional de aviões/jatos regionais |
| CAN | 1 | 0,1 | 10% | produtor regional de jatos regionais |
| **Total** | **5** | **1,0** | **100%** | |

### 1.5 Por que estes totais (âncora na frota, não na demanda per-capita)

Reposição necessária derivada de `kFleetAttritionMonth = 0.002` por mês sobre
a frota do dia 0 (cálculo declarado, não é a baixa medida mês a mês):

| Bem | Frota d0 | Baixas/mês (derivado) | Baixas/dia (derivado) | 80% em 90 d (alvo da R8.5) | Capacidade semeada | Cobertura vs 80% diário |
|---|---:|---:|---:|---:|---:|---:|
| `truck` | 168.753 | 337,51 | 11,25 | 810,0 veíc. (9,0/dia) | 20,0 t/dia | 2,22× |
| `cargo_ship` | 8.604 | 17,21 | 0,574 | 41,3 veíc. (0,46/dia) | 4,0 t/dia | 8,7× |
| `cargo_plane` | 948 | 1,90 | 0,063 | 4,55 veíc. (0,051/dia) | 1,0 t/dia | ~20× |

Observações:
- A capacidade **não** é o gargalo depois da semente: o pedido diário de
  reposição é de **9,0 / 0,46 / 0,05 t/dia** e a semente entrega
  20 / 4 / 1 t/dia. O gargalo passa a ser insumo, caixa/reserva e casamento
  B2B (ver §2 e §5).
- `kFleetAttritionMonth` é um percentual fixo mensal, não a baixa real
  observada; por isso a tabela usa "derivado" e compara com as baixas medidas
  (1.067,6989 em 90 d, compatível com ~356,6/mês).
- A semente é **estoque pré-existente do cenário** (não obra nova): nasce
  completa (`bootstrap_construction_`), `strategic = true`, sem debit de
  orçamento/obra e sem folha nova — mesmo princípio da R1/Q-014 do bootstrap e
  das usinas.

### 1.6 Fragmento de dado proposto (resumido)

```json
{
  "meta": {
    "id": "R8.6-vehicle-seed",
    "params_source": "declared:balancing",
    "rule": "capacidade absoluta por pais (padrao power_plants_2026_scaled: by_good/by_nation/plants); nao usa ancora per-capita porque needs.json nao tem veiculo em levels.*.categories; cidade anfitria pela regra do bootstrap.cpp (1a cidade >=5M; senao a maior >=1M; score de insumos+escolaridade)",
    "funding": "none",
    "owner": "private",
    "strategic": true
  },
  "by_good": {
    "truck":      { "total_capacity_t_day": 20.0, "plants": 9 },
    "cargo_ship": { "total_capacity_t_day": 4.0,  "plants": 4 },
    "cargo_plane":{ "total_capacity_t_day": 1.0,  "plants": 5 }
  },
  "by_nation": {
    "CHN": { "truck": { "plants": 2, "capacity_t_day": 9.0, "share": 0.45 } },
    "USA": { "truck": { "plants": 1, "capacity_t_day": 3.0, "share": 0.15 },
             "cargo_plane": { "plants": 1, "capacity_t_day": 0.4, "share": 0.40 } },
    "JPN": { "truck": { "plants": 1, "capacity_t_day": 2.0, "share": 0.10 },
             "cargo_ship": { "plants": 1, "capacity_t_day": 0.5, "share": 0.125 } },
    "IND": { "truck": { "plants": 1, "capacity_t_day": 2.0, "share": 0.10 } },
    "DEU": { "truck": { "plants": 1, "capacity_t_day": 1.0, "share": 0.05 },
             "cargo_plane": { "plants": 1, "capacity_t_day": 0.2, "share": 0.20 } },
    "MEX": { "truck": { "plants": 1, "capacity_t_day": 1.0, "share": 0.05 } },
    "KOR": { "truck": { "plants": 1, "capacity_t_day": 1.0, "share": 0.05 },
             "cargo_ship": { "plants": 1, "capacity_t_day": 1.0, "share": 0.25 } },
    "BRA": { "truck": { "plants": 1, "capacity_t_day": 1.0, "share": 0.05 },
             "cargo_plane": { "plants": 1, "capacity_t_day": 0.1, "share": 0.10 } },
    "FRA": { "cargo_plane": { "plants": 1, "capacity_t_day": 0.2, "share": 0.20 } },
    "CAN": { "cargo_plane": { "plants": 1, "capacity_t_day": 0.1, "share": 0.10 } }
  }
}
```

(`by_nation` real deve declarar também `cargo_ship` CHN 2/2,5/0,625 e os
campos por planta em `plants[]`; o fragmento acima é só ilustração de formato.)

**Regra de cidade (reaproveitar, não inventar):** 1ª cidade da nação com
`simulation_population >= 5.000.000`; sem ela, a maior `>= 1.000.000`; ordenada
por `city_score` (insumos de `score_inputs` locais + escolaridade + log do
orçamento) e `id` — exatamente `bootstrap.cpp:263-324`. Para `cargo_ship`,
avaliar se deve preferir cidade com porto (porta de `RefiningService._port_cities`)
— ver pergunta aberta §6.

---

## 2. Cadeia de insumos: acesso doméstico × B2B e riscos

### 2.1 O que cada planta consome

| Bem final | Insumos diretos (receita `recipes.json`) | Cadeia de 2º nível (primeira receita) | Existe planta dia-0 hoje? | Países semeados com planta doméstica de 1º nível? |
|---|---|---|---|---|
| `truck` | `chassis`, `engine`, `tires`, `batteries` (1:1) | `chassis`←`steel_sheet`+`mechanical_parts`; `engine_a`←`steel`+`mechanical_parts`+`wires`+`cast_parts`; `tires`←`rubber`+`synthetic_fabric`; `batteries`←`lead_ingot`+`chemicals` | **Sim, pelo fecho de `car`** (`seed_goods_day0`): `chassis`/`engine`/`tires`/`batteries` e elo a montante nas cidades onde `car` é semeado. `car` top produtores: CHN 35,3%, DEU 12,2%, JPN 8,9%, USA 7,3%, KOR 5,8%, MEX 4,1%, IND 2,9%, BRA 1,9% (todos os 8 países de `truck`). | CHN, USA, JPN, IND, DEU, MEX, KOR, BRA — todos no top 8 de `car` (sobreposição alta), sujeito ao teto ILO/solo do seed |
| `cargo_ship` | `naval_hull`, `engine`, `electronic_components`, `electrical_material`, `sensors` (1:1) | `naval_hull`←`steel_structure`+`steel`; `steel_structure`←`steel`+`hardware`; `hardware`←`iron_ingot`; `engine` idem; `sensors`←`microchips`+`processed_rare_earths`; `electronic_components`←`copper_ingot`+`plastic`+`gold_bar`; `electrical_material`←`wires`+`plastic`+`electronic_components` | `engine`, `sensors`, `electronic_components` **sim** (fecho e/ou bootstrap); `naval_hull`, `steel_structure`, `hardware`, `electrical_material` **NÃO** existem no dia 0 | CHN/KOR/JPN: `steel` sim em CHN/KOR/JPN (bootstrap: CHN 0,54; JPN 0,05; KOR 0,03); `iron_ingot` sim CHN/JPN/KOR; `electronic_components` bootstrap JPN 0,35/CHN 0,25/KOR 0,10; `sensors` bootstrap JPN 0,20/CHN 0,10/KOR 0,06; `naval_hull`/`electrical_material` **0 doméstico** |
| `cargo_plane` | `fuselage`, `engine`, `electronic_components`, `electrical_material`, `sensors` (1:1) | `fuselage`←`aluminum_ingot`+`special_alloy`+`carbon_fiber`; `aluminum_ingot`←`bauxita`; `special_alloy`←`steel`+`tungsten_ingot`; `carbon_fiber`←`plastic`+`chemicals`+`coal` | `engine`, `sensors`, `electronic_components`, `tungsten_ingot` **sim**; `fuselage`, `special_alloy`, `carbon_fiber`, `electrical_material` **NÃO** existem no dia 0 | USA/DEU/FRA/BRA/CAN: `steel` bootstrap só USA (0,04); `tungsten_ingot` bootstrap CHN 0,82/VNM 0,05/RUS 0,03/BOL 0,02/RWA 0,02 (nenhum nos 5 países); `aluminum_ingot` está no fecho de `car` (EUA/DEU/BRA entre top de carro; FRA/CAN fora do top 12); `electrical_material`/`fuselage` **0 doméstico** |

> **Fonte dos shares**: `data/definitions/economy/goods_production_2026.json`
> (`car`); `bootstrap_industry.json` (`steel`, `iron_ingot`, `coal`,
> `electronic_components`, `sensors`, `tungsten_ingot`, `plastic`,
> `chemicals`, `lead_ingot`, `copper_ingot`, `gold_bar`, etc.). O fecho
> transitivo foi conferido por script sobre `recipes.json` + `goods.json`.

### 2.2 Acesso via B2B (o que já acontece hoje)

O canal B2B composto existe (`rework.external.b2b_v1` + `national_layer` +
`world_trade` — flags usadas no gate `r85c_on90`) e permite importação
nacional/mundial pagando CIF com frete. Porém, os números medidos no d90
mostram que **o acesso via B2B não resolve sozinho**:

| Insumo | Demanda (t/d) | Postado (t/d) | Casado nacional + mundial (t/d) | Leitura |
|---|---:|---:|---:|---|
| `tires` | 50,46 | 45,54 | 1,66 + 0,028 = **1,69** (3,7%) | gargalo direto do `truck` (1 t/t) |
| `chassis` | 50,46 | 14,30 | 3,34 + 2,98 = **6,32** | insuficiente para a nova demanda de truck |
| `engine` | 55,04 | 18,19 | 5,88 + 4,14 = **10,03** | idem |
| `batteries` | 74,66 | 17,16 | 7,08 + 2,66 = **9,75** | idem |
| `sensors` | 5,13 | 2,01 | 0,017 + 1,21 = **1,22** | navio+avião pedem +5,0 t/d (se 4+1) |
| `electrical_material` | 4,58 | ausente | **0** | não existe planta dia-0; navio/avião não rodam |
| `naval_hull` | 1,99 | 1,99 | **0** | sem receita-plant no dia 0 |
| `fuselage` | 2,59 | 2,59 | **0** | sem receita-plant no dia 0 |
| `special_alloy` | 0,73 | 0,73 | **0** | não existe planta dia-0 |
| `carbon_fiber` | 0,73 | 0,73 | **0** | não existe planta dia-0 |

Origem: `G:/opengs_tmp/r8/r85c_on90.json` → `b2b` (`demand_t`, `posted_t`,
`matched_national_t`, `matched_world_t`; chaves ausentes = 0). "Postado" aqui é
o volume efetivamente postado do lado comprador (piso do fluxo pela cobertura,
`world_state.h:2350-2360`), e "casado" é o que transacionou; a diferença
mede o que não fechou.

### 2.3 Riscos de gargalo (em ordem de impacto)

1. **`tires` (bloqueante nº 1 do `truck`)**: a semente de 20 t/d de caminhões
   adiciona até +20 t/d de demanda de pneus à demanda atual de 50,46 t/d, mas
   o casado mundial é 1,69 t/d. Sem expandir borracha (`rubber`←`oil`+
   `refined_sulfur`) e tecido sintético (`synthetic_fabric`←`plastic`+
   `chemicals`), a planta de caminhão fica ociosa. Efeito medido no d90 sem
   semente: output/capacidade de `truck` = 0,34%.
2. **Cadeia inexistente de navio e avião**: `naval_hull`, `steel_structure`,
   `hardware`, `fuselage`, `special_alloy`, `carbon_fiber` e
   `electrical_material` não têm planta dia-0; sem semente companheira (ou
   investimento da IA com rampa), `cargo_ship`/`cargo_plane` produzem **zero**
   no dia 1, mesmo com capacidade final semeada.
3. **Concentração de insumos de alta tecnologia**: `electronic_components`
   (JPN 0,35 / CHN 0,25 / TWN 0,15 / KOR 0,10 / USA 0,07 / DEU 0,05),
   `sensors` (DEU 0,20 / JPN 0,20 / USA 0,18 / CHN 0,10 / FRA 0,09 / TWN 0,08
   / KOR 0,06), `processed_rare_earths` (CHN 0,90) e `microchips`
   (TWN 0,68 / KOR 0,12 / CHN 0,08). Os países semeados de avião (BRA/CAN) e
   de navio (CHN/KOR/JPN) dependem de importação para parte disso; o B2B já
   mostra `sensors` com 2,01 postado para 5,13 de demanda.
4. **`steel`/`iron_ingot`/`coal` fora dos produtores**: `bootstrap_industry`
   semeia `steel` em CHN/IND/JPN/USA/RUS/KOR; DEU, MEX, BRA, FRA e CAN não
   têm planta doméstica de aço no dia 0 (dependem de B2B, que casou 28,88
   nacional + 7,10 mundial no d90). A semente de caminhão em DEU/MEX/BRA e de
   avião em DEU/FRA/CAN expõe esse elo.
5. **Tungstênio e liga especial**: `tungsten_ingot` é CHN 0,82 / VNM 0,05 /
   RUS 0,03 / BOL 0,02 / RWA 0,02; `special_alloy` não existe no dia 0.
   `fuselage` depende dele (1:1). Importar `special_alloy` não é possível
   enquanto ninguém o produz.
6. **Bauxita/alumínio**: `aluminum_ingot` só existe no fecho de `car` (onde
   bauxita é raiz com aptidão ≥0,30); FRA/CAN não estão no top 12 de `car`.
   Sem `aluminum_ingot`, não há `fuselage`.
7. **Risco de dupla contagem/ordem**: `bootstrap_industry.json` já semeia
   `steel`, `iron_ingot`, `plastic`, `chemicals`, `batteries`,
   `electronic_components`, `sensors`, `tungsten_ingot`, `lead_ingot`,
   `copper_ingot`, `gold_bar` em produtores; o `seed_goods_day0` também cria
   elos (inclusive alguns desses) nas cidades das 16 categorias. A semente de
   veículos precisa rodar depois de ambas e **não** duplicar plantas no mesmo
   par (cidade, produto) sem critério; `seed_industry()` pode reutilizar
   `existing_capacity`/`find_building` ou o mesmo id determinístico
   `SEED-<good>-<city>`.
8. **Orçamento/caixa**: `funding: "none"` evita debitar obra/orçamento, mas
   o funcionamento diário continua pagando folha/opex/insumos (caixa de
   firmas ou grupo, conforme D4a/D4b); planta nova sem comprador/caixa pode
   nascer ociosa ou falir. O gate precisa medir falências.

### 2.4 Recomendação de escopo (para decisão do dono)

Para que a semente realmente mova a renovação, há dois caminhos:

- **Semente mínima (só finais)**: implementar a tabela do §1 e aceitar que
  `truck` fica limitado por `tires` (~1,69 t/d casado hoje) e que
  `cargo_ship`/`cargo_plane` ficam em 0 até a IA/B2B construir
  `naval_hull`/`fuselage`/`electrical_material` etc. Serve para medir o
  efeito da localização, mas não destrava navio/avião.
- **Semente com cadeia companheira (recomendada tecnicamente)**: semear, nos
  mesmos países/cidades das finais (ou em produtores reais declarados), os
  intermediários ausentes, com `capacity_from` do elo consumidor:
  - `truck`: nenhum elo obrigatório novo (já há `chassis`/`engine`/`tires`/
    `batteries` pelo fecho de `car`), mas **conferir** se a capacidade de
    `tires` e a raiz `rubber`/`synthetic_fabric` acompanham; se não, incluir
    o elo faltante como `capacity_from: truck`.
  - `cargo_ship`: `naval_hull` (4 t/d), `steel_structure` (4), `hardware`
    (4), `electrical_material` (5, dividido com avião) — via `capacity_from`
    de `cargo_ship`/`cargo_plane`.
  - `cargo_plane`: `fuselage` (1 t/d), `special_alloy` (1), `carbon_fiber`
    (1), `electrical_material` (5) — via `capacity_from`.
  Os elos `steel`/`iron_ingot`/`tungsten_ingot`/`plastic`/`chemicals`/
  `electronic_components`/`sensors` já existem em produtores (bootstrap), mas
  FRA/CAN/DEU/MEX/BRA podem precisar de importação; o gate dirá se o B2B
  aguenta.

---

## 3. Decisão crítica: flag `rework.vehicle_seed` (A) × semente incondicional + re-pin (B)

**O que está em jogo:** qualquer semente dia-0 muda a trajetória do mundo
inteiro (cidades, preços, IA, comida, dinheiro, frota). Hoje os pins oficiais
pos-fix do flour são `trajectory_sha256 5e1dde01…` e `status_sha256 8b74135f…`
(`docs/economy/baseline_pos_flour_fix.md:65-74`; no HEAD atual o save OFF é
`965c0798…` v55, `fleet_r8.md:940`). Uma semente incondicional invalida esses
pins; uma flag OFF os preserva.

### Opção A — atrás de flag nova `rework.vehicle_seed` (default **false**; ON só nos gates)

**Prós:**
- **Preserva os pins** e todo o histórico de medições do R8/R8.5; OFF é
  byte-idêntico (mesma convenção de todas as flags de frota:
  `fleet_diag/entities/freight/acquisition/replacement_signal`, `rework.json`).
- **A/B limpo**: o gate 90 d ON vs OFF do mesmo HEAD isola o efeito da
  semente sem misturar com o re-pin; permite repetir a sonda 10 d OFF contra
  o pin `5e1dde01…`/`8b74135f…`.
- **Rollback trivial**: default false = jogo atual; o dono decide o flip
  depois de ver a medição.
- **Implementação pequena e reversível**: um bloco no loader
  (`definitions_loader.cpp`), um campo em `world_state.h` e o seed em si;
  desligado não cria chave de status/save (padrão das flags de rework).
- Não atrapalha os trabalhos em andamento nos outros worktrees que comparam
  contra os pins atuais.

**Contras:**
- O **jogo default** continua com a renovação quebrada (0,41%) até o flip;
  a correção só existe nos gates/ON.
- Mais uma flag e mais um caminho de configuração para testar/manter (OFF ×
  ON); o `vehicle_seed` ON precisa de validação própria.
- O flip posterior (default ON) **vai exigir re-pin de qualquer forma**;
  a Opção A só adia o custo, não o elimina.
- Risco de a semente ficar esquecida atrás de flag (precedente: L2
  estacionado); exige registro explícito da próxima etapa.

**Critérios de aceite da Opção A:** 10 d OFF com `trajectory/status/save`
atuais idênticos (save v55 `965c0798…`); ON 90 d medido e documentado;
`rework.vehicle_seed` ausente/false não cria chaves novas em status/save;
`config_error` visível se ON sem `day0_goods`/mundo novo (definir regra).

### Opção B — semente incondicional + RE-PIN oficial (como o fix do flour)

**Prós:**
- **Corrige o mundo inicial para todos** (jogador e gates) de uma vez; a
  renovação de frota deixa de depender de flag.
- **Código mais simples**: um único caminho, sem branch OFF; não há risco de
  divergência OFF×ON.
- **Precedente aceito no projeto**: o fix do flour (D-154) fez exatamente
  isso e gerou `docs/economy/baseline_pos_flour_fix.md` com a tabela
  velho→novo e a justificativa (1 linha por hash).
- Elimina o "mais uma flag" do R8 (já são 5 flags de frota).

**Contras:**
- **Muda todos os pins**: trajectory/status/save das sondas OFF 10 d, gates
  90 d, goldens A0/S0 e qualquer comparação em curso (ex.: `r85c_on90` e os
  relatórios R8.4/R8.5) passam a divergir; todo o histórico fica atrás de
  uma linha de base velha.
- **Re-pin não é neutro**: exige regenerar goldens (A0/S0), provar que a
  diferença é só da semente (como em D-087 — que precisou de A/B com o dado
  renomeado e re-rodou 365 d), e revalidar comida (10.1-E) e dinheiro.
- **Diagnóstico mais difícil**: no gate 90 d ON não haverá mais o "OFF
  idêntico ao pin" para separar efeitos de R8.5 e da semente; qualquer
  regressão de comida/porto pode ser confundida com a semente.
- **Custo/risco de rollback**: se a semente piorar a comida ou o equilíbrio
  no gate, reverter significa outro re-pin oficial.
- Semântica de save: mundo novo muda; saves antigos continuam com os
  prédios antigos (a semente só roda em mundo novo) — isso precisa ficar
  declarado para não parecer bug de load.

### Recomendação

**Recomendo a Opção A (`rework.vehicle_seed` default false, ON apenas nos
gates) para a leva de implementação**, com uma etapa seguinte explícita de
flip + re-pin oficial (Opção B) condicionada a: (i) gate 90 d ON verde e
alvo de renovação atingido; (ii) nota 10.1-E de comida com ON\OFF
explicados; (iii) decisão do dono. Justificativa curta: (1) o R8.5 está em
meio a medições e os pins `5e1dde01…`/`8b74135f…` são a régua de todas as
sondas OFF; (2) o projeto já usa "flag default false, OFF byte-idêntico" em
toda a série R8; (3) a Opção A dá o A/B que falta para provar que a semente
é a causa da melhora da renovação, sem misturar com re-pin; (4) o re-pin
continua sendo feito, mas **uma vez só**, com evidência do gate.

Se o dono preferir Opção B (por exemplo, por não querer mais uma flag),
os requisitos mínimos são: novo `baseline_pos_vehicle_seed.md` com os 3
hashes e a tabela velho→novo; regeneração de goldens A0/S0 com justificativa;
rodar 90 d ON e OFF no mesmo HEAD para a nota 10.1-E; e verificação de que o
save OFF antigo continua carregando (a semente não roda em load).

---

## 4. O que fazer com as plantas existentes em MDG/RWA/KHM

**Correção do diagnóstico (ver §0):** hoje **não há planta de veículo no
mundo inicial**. As três fábricas de `truck` em MDG/RWA/KHM (e as de
`cargo_ship` em TLS e `cargo_plane` em GUY/MEX/TLS) são criadas pela IA
durante a sonda, a partir de d35–d42; KHM tem output 0 e não exporta
(anomalia já registrada em `fleet_r8.md:925,945`). Portanto "manter/remover"
não é decisão sobre semente — é decisão sobre **não apagar ativos que a IA
construiu**.

**Recomendação: MANTER (não remover por código).**

- **Nenhuma remoção**: o núcleo não tem regra de remoção de `Building`; o
  save é a verdade (princípios do projeto). Apagar prédios de save/run
  quebraria conservação e o histórico das sondas.
- **Com a semente ON em mundo novo**: MDG/RWA/KHM não recebem planta de
  veículo no dia 0 (não estão na tabela). Se a IA continuar construindo
  nelas ao longo do tempo por baixo custo, isso é decisão da IA (regra de
  retorno), não da semente. Se o dono quiser impedir, é uma regra de IA
  separada (fora deste desenho), nunca uma deleção.
- **Com a semente OFF**: o comportamento atual fica intacto; as 3 plantas
  seguem aparecendo do mesmo jeito (como no `r85c_on90`).
- **KHM output 0**: registrar como anomalia aberta (§6); não remover a
  planta para "esconder" — o gate deve mostrar se a semente muda isso.
- **Saves existentes**: a semente só roda em mundo novo; save carregado
  mantém os prédios existentes (incluindo MDG/RWA/KHM) e não re-semeia.

---

## 5. Critérios de aceite da leva de implementação

### 5.1 Contrato e determinismo (OFF = opção escolhida)

- **Se Opção A**: sonda 10 d OFF no mesmo HEAD deve fechar
  `gate_ok=true`, 10/10 d, 0 violações, 0 travados, 0 falências; e
  `trajectory_sha256 = 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`
  e `status_sha256 = 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`
  idênticos ao pin pos-flour; save OFF v55 `965c0798…` (sem chave nova).
  `rework.vehicle_seed` ausente/false = nenhuma chave nova em save/status.
- **Se Opção B**: novo `docs/economy/baseline_pos_vehicle_seed.md` com os
  3 hashes novos e tabela velho→novo; goldens A0/S0 regenerados; 2 rodadas
  determinísticas; OFF 10 d documentado contra o pin novo.
- `sim_unit_tests` verde, com casos novos: loader da tabela (soma de shares
  = 1, `capacity_min`/valores finitos), seed idempotente (não duplica no
  segundo `seed_industry`), planta criada antes de
  `promote_private_buildings_to_groups` (dono grupo, não tesouro), save/load
  round-trip sem regressão, flag OFF inerte.
- `economy_integration_test`, `economy_ai_test`, `population_demo_test`
  verdes (mundo real, sem gate).
- Determismo 1 vs 8 threads (ou N=4/8 padrão) idêntico em save/status/traj.
- `money_paths_complete` verde; zero folha nova; conservação exata; 0
  violações de invariante; `balance.invariant.ok=true`;
  `bank_money_reconcile.ok=true`.

### 5.2 Gate 90 d ON (flags de frota + `vehicle_seed` ON)

Comando de referência do R8.5 (mais `--vehicle-seed=1` se a flag for
exposta no harness):

```
--days=90 --b2b=1 --power-fuel=1 --power-building=1 \
--gate --max-stall=3 \
--fleet-entities=1 --fleet-freight=1 --fleet-acquisition=1 \
--fleet-replacement-signal=1 --vehicle-seed=1
```

Critérios de sanidade (herdados dos gates R8):
- `gate_ok=true`, 90/90 d, `stalled_days=0`, `invariant_violations=0`,
  `invariant_daily_delta_ticks_max_abs=0`, `bankruptcies=0`,
  `service_bankruptcies=0`, `money_end` conservado, `drift` dentro do limite
  do gate (R8.5 mediu 0,0232329; não piorar sem explicação).
- `food_gate_v2` ON × OFF do mesmo HEAD com nota **10.1-E**: registrar
  ON\OFF e OFF\ON e explicar por realocação/preço; nenhuma regra de comida
  nova; não mascarar.
- Estoque de mercado de `truck` sai de ~0,053 t/d (d90 atual) e passa a ter
  oferta estável; produção em mais de um país.
- `seed_industry`/`seed_goods_day0` não quebram; `bootstrap` continua 288
  plantas (ou registra o delta das plantas novas separadamente, sem
  inventar).

### 5.3 Alvo de renovação em 90 d (estimativa realista)

Capacidade semeada: **20 t/d truck, 4 t/d ship, 1 t/d plane** (tabela §1).
Pedido diário de 80% da reposição derivada: **9,0 / 0,46 / 0,05 t/dia**;
logo a **capacidade não limita** — o limite é insumo/caixa/B2B.

- **Cenário só finais (sem cadeia companheira)**: o casado de `tires` no
  d90 (1,69 t/d) é o teto prático do `truck` (~1,69 t/dia ⇒ ~152 caminhões
  em 90 d = **~14,3%** das baixas, supondo todos os pneus para caminhões);
  `cargo_ship`/`cargo_plane` ficam ~0. **Alvo realista: ≥10% de renovação em
  90 d (≥107 veículos)** como piso, com decomposição por bem e declaração de
  que navio/avião não produziram por ausência de `naval_hull`/`fuselage`/
  `electrical_material`. O 80% só em horizonte maior.
- **Cenário com cadeia companheira**: se `tires` e os elos ausentes forem
  semeados/via `capacity_from` e o casamento B2B acompanhar, espera-se
  **25–50% em 90 d** (267–534 veículos) e **80% em 365 d**. O alvo de 80% em
  90 d (854 veículos) é possível pela capacidade, mas **não é realista** no
  primeiro gate por causa da rampa de insumo/caixa e do estado inicial de
  estoque; mover explicitamente o 80% para 365 d, como já previsto em
  `fleet_r8.md:873`.
- **Independente do cenário**: exigir renovações medidas com a mesma
  decomposição do R8.5 (`comprados / baixas`), compras domésticas x
  internacionais, exportadores, `fleet.capacity_tons` (tendência a ±1%/ano;
  R8.5 fechou -0,5983% em 90 d) e output/capacidade por bem.
- Se o gate falhar o alvo, **não** ajustar número/fonte mágica; registrar
  causa medida (ex.: `tires` casado x postado, `naval_hull` ausente) e
  devolver ao dono, como o R8.5 fez.

---

## 6. Perguntas abertas para o dono

1. **Aprovar os números declarados do §1** (20 t/d truck, 4 t/d ship, 1 t/d
   plane, shares 45/15/10/10/5/5/5/5 etc.) ou exigir uma **leva de dados**
   antes (OICA/UNCTAD/relatórios setoriais)? Os valores são
   `declared:balancing`, não medidos no repositório.
2. **Cadeia companheira**: a leva implementa só as plantas finais (aceitando
   truck limitado por pneus e ship/plane parados) ou inclui os elos ausentes
   (`naval_hull`, `steel_structure`, `hardware`, `fuselage`, `special_alloy`,
   `carbon_fiber`, `electrical_material`) com `capacity_from`? (Recomendo
   incluir; sem isso navio/avião ficam em 0.)
3. **Opção A ou B** (§3): `rework.vehicle_seed` default false (recomendado)
   ou semente incondicional + re-pin oficial agora?
4. **Plantas de MDG/RWA/KHM**: confirmar que devem ser mantidas (não
   removidas por código) e que a semente nova não tenta "limpar" o que a IA
   construiu. Quer uma regra de IA separada para não investir lá?
5. **Onde a semente roda**: dentro de `seed_industry()` (antes de
   `promote_private_buildings_to_groups`, para os prédios `private` já nascerem
   com grupo dono) ou num serviço novo no boot (ex.: `VehicleSeedService`,
   como `RefiningService`)? A primeira opção reaproveita D4b; a segunda segue
   o padrão de `power_service.gd`. (Recomendo dentro de `seed_industry` se
   ficar no núcleo, ou serviço chamado antes de `seed_industry` terminar.)
6. **Dono do ativo**: `private` + `funding: "none"` (padrão D4a/D4b do
   bootstrap, grupos já existentes) ou `state` como no mix de usinas? E a
   cidade-anfitriã: regra do `bootstrap.cpp` (maior cidade/score) ou exigir
   porto para `cargo_ship`?
7. **Alvo do gate 90 d**: aceitar piso de 10% (cenário mínimo) com 80% em
   365 d, ou condicionar o gate à cadeia companheira para mirar 25–50% já
   em 90 d?
8. **`cargo_ship`/`cargo_plane` sem demanda per-capita**: confirmar que a
   semente pode criar capacidade **ociosa no dia 0** (sem âncora em
   `needs.json`) até a IA/frota demandar; ou preferir capacidade menor
   (ex.: navio 2 t/d, avião 0,5 t/d) para reduzir risco de planta ociosa.
9. **Interação com `rework.day0_goods` e `bootstrap.enabled`**: a semente
   deve exigir ambos ON (como o `cotton_seed`/refino) e mundo novo? Se
   `day0_goods=false` (legado), `vehicle_seed` ON deve ser config_error ou
   no-op declarado?
10. **Anomalia KHM output 0**: fica registrada como dívida da IA/fábrica ou
    o dono quer diagnóstico dedicado na leva (por que KHM não produz mesmo
    com capacidade)?
11. **Fonte pública**: se quiser rastreabilidade, definir qual dataset vale
    como fonte oficial para caminhões/navios/aviões (o repo hoje não tem).

---

## 7. Evidências e arquivos de referência (para o implementador)

- Semente atual: `gdextension/src/edge/definitions_loader.cpp:397-717`
  (`seed_industry`), `gdextension/src/sim/bootstrap.cpp`,
  `data/definitions/economy/bootstrap_industry.json`.
- Seed por valor: `gdextension/src/sim/goods_seed.cpp`,
  `gdextension/src/sim/goods_seed_apply.cpp`,
  `data/definitions/economy/goods_production_2026.json`,
  `data/definitions/economy/goods.json`.
- Receitas: `data/definitions/economy/recipes.json` (`truck`, `naval_hull`,
  `cargo_ship`, `fuselage`, `cargo_plane`).
- Necessidades/âncora: `data/definitions/economy/needs.json` (institucional
  `vehicle_fleet`, 228-235) e `gdextension/src/sim/potential_demand.cpp`.
- Elétricas (formato de seed absoluto):
  `data/definitions/energy/power_plants_2026_scaled.json`,
  `core/economy/power_service.gd`.
- Frota/atrito: `gdextension/src/sim/sim_constants.h:824-850`,
  `gdextension/src/sim/blocks/logistics/fleets.cpp`,
  `gdextension/src/sim/blocks/logistics/arrival.cpp`.
- Flags e medições R8.5: `data/definitions/economy/rework.json`;
  `docs/economy/fleet_r8.md` (§R8.5, linhas 846-947);
  `docs/economy/baseline_pos_flour_fix.md`.
- Sonda 90 d citada (temporária por política, em `G:/opengs_tmp/r8/`):
  `r85c_on90.json` (164.193.486 B), `r85c_on90.out.log`,
  `r85c_on90_trace.jsonl`, `r85c_on90_check.json`; sonda 10 d OFF:
  `r85c_off10.json`.

**Testes rodados nesta entrega:** ver seção 10 (implementação).

---

## 8. Decisões do dono (17/12/2026) — D-158

Registro da leva `vehicle_seed` (D-158 no `GAME_STATE.md`, seção 14):

1. **Opção A**: flag nova `rework.vehicle_seed`, default **false** em
   `data/definitions/economy/rework.json` e no loader; ON só nos gates. OFF
   não cria chave nova em status/save e mantém o caminho atual byte a bit
   (pins `trajectory 5e1dde01…` / `status 8b74135f…`).
2. **Números da tabela do §1 aprovados como estão** (`declared:balancing`):
   `truck` 20,0 t/dia/9 plantas, `cargo_ship` 4,0/4, `cargo_plane` 1,0/5.
3. **Cidade-anfitriã determinista**: maior cidade do país
   (`simulation_population`); empate → capital (campo `capital` de
   `cities.json`, agora lido em `City::capital`); empate final → menor `id`.
   Todas as plantas do país (finais e companheiras) nascem nessa cidade.
4. **Dono**: ativo herdado do dia 0 (`funding: "none"`), nasce `owner =
   private` (D4a), `strategic = true`, sem débito de orçamento/obra; é criado
   antes de `promote_private_buildings_to_groups()` (D4b), então vira grupo
   privado dono antes de `reassign_fleet_entity_owners()` (R8.1).
5. **Plantas da IA em MDG/RWA/KHM**: mantidas; nenhuma remoção por código e a
   semente não semeia nesses países (não estão na tabela). O comportamento da
   IA segue sendo decisão da IA.
6. **Cadeia companheira**: semear TAMBÉM os 7 insumos que **não têm nenhuma
   planta dia-0 no mundo** — `naval_hull`, `fuselage`, `electrical_material`,
   `steel_structure`, `hardware`, `special_alloy`, `carbon_fiber` — nos mesmos
   países/cidades dos consumidores, com capacidade dimensionada pelos finais
   (`capacity_from`, 1:1 nas receitas atuais). Confirmado no código:
   `bootstrap_industry.json` tem 24 bens e nenhum desses 7; o fecho das 16
   categorias do `seed_goods_day0` também não os contém.
7. **Insumos que já têm produção mundial NÃO ganham semente**: `tires` e
   `steel` (e também `chassis`, `engine`, `batteries`,
   `electronic_components`, `sensors`, `aluminum_ingot`, etc. que já existem
   via bootstrap/fecho de `car`) ficam de fora; compra via B2B.
8. **Config inválida**: `vehicle_seed` ON exige `rework.day0_goods` ON (mundo
   novo). Sem isso a flag é recusada com `config_error` visível no log/status
   e tratada como desligada (mesmo padrão das flags de frota).
9. **Sem folha nova** em `money_paths.json`: `funding: "none"` não debita
   orçamento nem credita obra; nenhum dinheiro muda de destinatário.

---

## 9. Dimensionamento da cadeia companheira (capacidade_from)

Receitas atuais (1:1, `yield 1.0`): `cargo_ship ← naval_hull + engine +
electronic_components + electrical_material + sensors`; `cargo_plane ←
fuselage + engine + electronic_components + electrical_material + sensors`;
`naval_hull ← steel_structure + steel`; `steel_structure ← steel + hardware`;
`fuselage ← aluminum_ingot + special_alloy + carbon_fiber`.

Capacidade final por país (soma das plantas da tabela §1):

| País | `cargo_ship` | `cargo_plane` |
|---|---:|---:|
| CHN | 2,5 (1,5 + 1,0) | 0 |
| KOR | 1,0 | 0 |
| JPN | 0,5 | 0 |
| USA | 0 | 0,4 |
| DEU | 0 | 0,2 |
| FRA | 0 | 0,2 |
| BRA | 0 | 0,1 |
| CAN | 0 | 0,1 |

Conta dos 7 insumos ausentes (países com consumidor; 1 planta por país/bem):

| Insumo | Regra (`capacity_from`) | Países × capacidade (t/dia) | Total | Plantas |
|---|---|---|---:|---:|
| `naval_hull` | = `cargo_ship` (1:1) | CHN 2,5; KOR 1,0; JPN 0,5 | 4,0 | 3 |
| `steel_structure` | = `naval_hull` (1:1) | CHN 2,5; KOR 1,0; JPN 0,5 | 4,0 | 3 |
| `hardware` | = `steel_structure` (1:1) | CHN 2,5; KOR 1,0; JPN 0,5 | 4,0 | 3 |
| `fuselage` | = `cargo_plane` (1:1) | USA 0,4; DEU 0,2; FRA 0,2; BRA 0,1; CAN 0,1 | 1,0 | 5 |
| `special_alloy` | = `fuselage` (1:1) | USA 0,4; DEU 0,2; FRA 0,2; BRA 0,1; CAN 0,1 | 1,0 | 5 |
| `carbon_fiber` | = `fuselage` (1:1) | USA 0,4; DEU 0,2; FRA 0,2; BRA 0,1; CAN 0,1 | 1,0 | 5 |
| `electrical_material` | = `cargo_ship` + `cargo_plane` | CHN 2,5; KOR 1,0; JPN 0,5; USA 0,4; DEU 0,2; FRA 0,2; BRA 0,1; CAN 0,1 | 5,0 | 8 |

**Totais da semente**: 18 plantas finais + 32 companheiras = **50 plantas**
(20,0 + 4,0 + 1,0 = 25,0 t/dia finais; companheiras 20,0 t/dia no total,
sendo 5,0 de `electrical_material`). Os insumos `tires` e `steel` **não**
entram (já têm oferta mundial; B2B).

---

## 10. Implementação (D-158)

- **Núcleo C++**: `gdextension/src/sim/vehicle_seed.{h,cpp}` (tabela,
  validação de shares/capacity_min, plano determinista e resolução da flag) e
  `vehicle_seed_apply.cpp` (`SimCore::set_vehicle_seed`,
  `SimCore::seed_vehicle_day0`). `WorldState::vehicle_seed*` é configuração de
  mundo novo, não vai ao save; `City::capital` vem de `cities.json` (não
  serializado; a semente só roda em mundo novo).
- **Loader/seed**: `definitions_loader.cpp` lê `vehicle_seed` em
  `set_rework_params` (exige `day0_goods`), chama
  `sim_core_.seed_vehicle_day0()` em `seed_industry()` depois de
  `seed_goods_day0()` e antes de D4b; `get_rework_params` publica o bloco
  `vehicle_seed` só com ON/erro; `status_cache.cpp` publica
  `vehicle_seed_config_error` só quando há erro. Flag default `false` em
  `rework.json`.
- **Harness**: `tools/c1_world_ai_365.gd` aceita `--vehicle-seed=0/1` /
  `OGS_C1_VEHICLE_SEED` e repassa para `rework_params`.
- **Testes C++ novos** (`gdextension/tests/test_vehicle_seed.cpp`, 7 casos):
  tabela (totais 20/4/1, shares = 1, capacity_min, 7 insumos, sem
  tires/steel), plano/cidade-anfitriã (maior, capital no empate, id final,
  ids `SEED-<good>[-<n>]-<city>`), regra da flag/OFF inerte, ON cria 50
  plantas com capacidades por país, privado → grupo em D4b, idempotência e
  determinismo, e **save/load round-trip com a semente ON** (§5.1: mundo com
  50 plantas + 10 grupos donos D4b + frota inicializada → `save::to_value` →
  `save::from_value` → dump JSON idêntico bit a bit; segundo load idêntico;
  flag/contador da semente não vão ao save e o load não re-semeia nem duplica
  plantas). Suíte `sim_unit_tests`: **816/816 casos, 55.226/55.226 asserções,
  exit 0** (eram 815/54.803).
- **Sondas (17/12/2026, build release `ACCC3A04…42310`, `OGS_THREADS=2`, RAM
  6 GB)**:
  - **OFF 10 d** (`G:/opengs_tmp/r8/vseed_off10.json`): `gate_ok=true`,
    10/10 d, 0 violações/travados/falências; `trajectory_sha256
    5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52`,
    `status_sha256 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`
    e `save_sha256 965c0798…` **idênticos ao pin pos-flour** (flag OFF não vaza).
  - **GATE 90 d ON** (4 flags de frota + `--vehicle-seed=1`;
    `G:/opengs_tmp/r8/vseed_on90.json`, wall 564,8 s, pico 4,13 GB):
    `gate_ok=true`, 90/90 d, 0 violações
    (`invariant_daily_delta_ticks_max_abs=0`), 0 travados, 0 falências,
    `bank_money_reconcile.ok=true` (residual 0), `balance.invariant.ok=true`,
    `money_end 6.678.538.628,50`, `drift 0,0236224`,
    `trajectory_sha256 b4c4af8e…`; `bootstrap.plants` segue 288. Dia 1:
    capacidade de `truck/cargo_ship/cargo_plane` = **20,0 / 4,0 / 1,0 t/dia**.
  - **Renovação 90 d — duas leituras (com e sem o burst do m1)**: **319,4617
    comprados / 1.069,3481 baixas = 29,8744%** no total (domésticos 61,1128 +
    internacionais 258,3489; 99 grupos domésticos e 174 países importadores no
    acumulado). **A série mensal CAI após o burst**: m1 (d1–30) **236,4091**
    (dom 40,5656 + intl 195,8435), m2 (d31–60) **41,4858** (4,7502 + 36,7357),
    m3 (d61–90) **41,5667** (15,7970 + 25,7697). O m1 concentra **74,00%** das
    compras do trimestre (236,4091/319,4617). O burst é **consumo do estoque
    semeado no dia 0** (componentes `chassis`/`engine`/`tires`/`batteries` do
    fecho de `car`): output diário de `truck` = 19,18 (d1), 11,98 (d2), 19,80
    (d3), 19,80 (d4), 18,99 (d5), 19,79 (d6), 19,70 (d7), 16,38 (d8), 13,46
    (d9) t/d (~95–99% dos 20 t/d), caindo para ~0,4–2,4 t/d em d10–d22 e
    depois ~1–10 t/d; somas mensais de output: `truck` **248,06 / 22,08 /
    10,11**, `cargo_ship` 8,17 / 14,97 / 37,64, `cargo_plane` 3,49 / 0,41 /
    0,55. **Com o burst** = 29,8744% em 90 d (dentro da faixa 25–50% do §5.3,
    mas sustentado por um saque único de estoque); **sem o burst**, no regime
    de m2+m3 = 41,4858 + 41,5667 = **83,0525 comprados em 60 d** (**7,77%** das
    baixas), média **~41,5/mês = 3,88%/mês**, o que projeta **~11,6% em 90 d**
    (≈124,6 veículos equivalentes) — bem abaixo do alvo do §5.3. O total
    29,87% só fecha por causa do burst do m1; o regime permanente precisa de
    horizonte maior (365 d) ou de mais oferta de insumos para ser julgado. Não
    há ajuste de dados/mecânica nesta leva.
  - **Insumos/B2B no d90**: `tires` demanda 57,6237, postado 57,3646,
    casado 0,3749 nacional + 0,1405 mundial = **0,5155 t/dia** (baseline
    R8.5/OFF: 1,6892 = 1,6610 + 0,0281); `electrical_material`/
    `steel_structure`/`hardware` sem posted (plantas locais cobrem o consumo
    interno); `naval_hull` casado 0,4950 mundial; `fuselage` posted 3,3185 sem
    casado; `special_alloy` 0,00198, `carbon_fiber` 0,1973.
  - **Paradoxo de `tires` (casado caiu de 1,6892 para 0,5155 t/d com a semente
    ON) — explicação nos dados existentes (`vseed_on90.json` ×
    `r85c_on90.json`)**: a decisão 7 excluiu `tires` da semente, então não há
    capacidade nova de pneus; a demanda total subiu de 50,4628 para 57,6237
    (+7,1609 t/d, +14,2%, vinda das plantas de `truck` semeadas) e o postado
    subiu de 45,5382 para 57,3646 (+11,8264, +26,0%), mas o casamento do
    contrato é limitado pelo excedente vendável dos produtores
    (`stock - demanda_da_cidade`), não pelo pedido. Com a mesma capacidade
    instalada, o preço médio de `tires` subiu 25,6% (109,06 → 136,97), o proxy
    de atividade industrial (`power.by_building.products.tires`) caiu 4,9%
    (5,670 → 5,393) e o deficit doméstico (saldo do topo do dia,
    `r3_diag_final.national_balance`) se concentrou nos países com `truck`
    semeado: EUA -7,602 → **-15,153**, MEX -2,054 → **-6,229**, BRA -0,622 →
    **-4,420** (FRA estável -0,687 → -0,694); a soma dos saldos de `tires` foi
    de -5,26 para -27,16 t/d (38 de 45 países em deficit no ON vs 35 de 48 no
    OFF) e o maior superavit do OFF (MDG +9,118) desapareceu no ON (maior
    superavit ON: VEN +0,187). No acumulado de 90 d o comércio doméstico de
    `tires` (`national_qty`) foi **3,9× maior** no ON (977,44 vs 247,67 t) e a
    soma de exportações/importações subiu 34% (167,39 vs 124,67 t), com as
    importações concentradas nos países semeados (CHN 54,91 vs 17,29; JPN
    29,10 vs 18,54; IND 14,92 vs 3,78; DEU 9,33 vs 1,31; BRA 7,40 vs 1,06). A
    cobertura spot diária (`r3_diag.coverage`) mostra o mesmo padrão nos dois
    mundos: o casado nacional desaba depois de d60–d70 (d90: 0,225 ON vs 0,156
    OFF; postado nacional 27,80 vs 15,88; mundial 168,80 vs 128,71), com o ON
    casando mais cedo e em maior volume (d5 7,15 vs 0,00; d30 5,55 vs 0,14) e
    chegando ao d90 com o estoque mais consumido. Os bloqueios de
    caixa/cais/frota do contrato não explicam a queda (bloqueado por caixa
    13,40 vs 13,24; cais 19,99 vs 28,60; frota 18,08 vs 30,24 t/d, menores no
    ON). **Leitura**: a semente não "reduziu" pneus; ela antecipou o consumo de
    uma oferta de pneus que não cresceu (sem semente de `tires`), elevou o
    preço e esgotou o excedente vendável até o d90 — o 0,5155 é o fim de linha
    de estoque, não a ausência de comércio (o acumulado é 3,9× maior).
    **Questão aberta (dados)**: os JSONs existentes só publicam agregados (sem
    snapshot/save por cidade em `G:/opengs_tmp/r8`), então não é possível
    nomear por cidade cada comprador que postou `tires` no d90 nem separar
    exatamente quanto da queda é estoque vs bloqueio logístico; não foi rodada
    sonda nova.
  - **Produção nos países semeados (output avg30, t/dia)**: `truck` BRA
    0,0722 / IND 0,0658 / MEX 0,1023 / USA 0,0259, **CHN ~0** (2,9e-20; 12
    nações produtoras no total, incluindo DOM 0,0706 e ZMB 0,00005 construídas
    pela IA); `cargo_ship` CHN 0,4079 / JPN 0,2369 / KOR 0,6097;
    `cargo_plane` USA 0,0163 / BRA 0,0021, **FRA ~0 (7,6e-14), DEU ~0 e
    CAN ~0** (sem output no avg30; 9 nações produtoras). A capacidade avg30
    por nação confirma as plantas semeadas (truck CHN 8,84, USA 2,96, JPN
    1,99, IND 1,97, DEU/MEX/KOR/BRA ~0,99; ship CHN 3,59, KOR 0,99, JPN 0,50;
    plane USA 1,75, DEU/FRA ~0,20, BRA/CAN ~0,10; além da semente, a IA
    adicionou truck DOM 2,01/ZMB 1,46, plane IDN 0,49 e capacidade extra em
    ship/plane). As plantas de `truck` da IA migraram de país: no OFF
    (`r85c_on90`) ficavam em KHM 2,03 / MDG 4,68 / RWA 5,17 (output MDG
    0,0056, RWA 0,0128, KHM 0); no ON não aparecem no avg30 (a IA instalou
    DOM/ZMB).
  - **Gargalo de insumos segue limitador (capacidade semeada ociosa)**:
    `realized_over_capacity_avg30` = **0,014526 (1,45%)** em `truck`,
    **0,246793 (24,68%)** em `cargo_ship` e **0,006493 (0,65%)** em
    `cargo_plane` (sobre a capacidade avg30 de 23,19 / 5,08 / 2,83 t/d, que
    inclui plantas da IA além das 20/4/1 semeadas; output avg30 = 0,3368 /
    1,2545 / 0,0184 t/d). Por modal: `truck` roda a 1,5% da capacidade (o
    burst d1–d9 é a exceção; depois cai a ~0,4–2,4 t/d por falta de
    `tires`/componentes e caixa/B2B), `cargo_ship` a 24,7% (o melhor modal,
    ainda longe de saturado) e `cargo_plane` a 0,7% (insumos
    `fuselage`/`special_alloy`/`carbon_fiber` e FRA/DEU/CAN sem output).
    Conclusão: a capacidade 20/4/1 t/d está ociosa; o limitador segue sendo
    insumo/caixa/B2B, não a semente.
  - **Nota 10.1-E (comida, informativa) — comparação ON×OFF**: `food_gate_v2`
    **ON** (`rework.vehicle_seed=true`, `vseed_on90.json`) 28/179 (média
    0,96409, mediana 1,0) **× OFF** (`rework.vehicle_seed=false`, gate R8.5
    `r85c_on90.json`, mesmo HEAD e demais flags) 28/179 (média 0,95754,
    mediana 1,0); diferença de +0,00655 na média (≈+0,7% relativo), mesmo
    número de países abaixo do gate; nenhuma regra de comida foi alterada.
