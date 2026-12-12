# Empresas nomeadas de extracao + mix de propriedade por pais

Status: ESPEC (desenho + dado). Nada implementado ainda. A "leva" descrita no
item 5 e' a proxima, e ela **nao muda regra economica**.

Documento irmao: `docs/economy/wholesale_payer.md` secao 12 (credito de grupo
C3/D-107 e credito de capacidade R6) - a semantica de financiamento citada aqui
aponta para la' em vez de repetir.

---

## 0. Resumo (o que e' verdade hoje, conferido no codigo)

- **A nomeacao de grupos JA EXISTE.** `core/economy/group_namer.gd` (classe
  `GroupNamer`) le o ranking de grupos do nucleo, gera nomes com
  `BusinessNameGenerator` pela cultura da nacao e grava por
  `EconomySim.set_group_names` (`gdextension/src/economy_sim.cpp:7849`; binding
  em :699). Chamado uma vez em `core/economy/economy.gd:550`.
- **O problema e' o setor de nome, nao a infraestrutura.** O mapa
  `SECTOR_TO_BUSINESS` (`group_namer.gd:19-28`) manda `mining -> construction`,
  `wood -> construction`, `food -> food_service`. Ou seja: hoje um grupo de
  mineracao se chama "Construtora ..." / "Construction ...". O setor `energy`
  (eletricas) ja' tem nome proprio.
- **O gerador das eletricas** e' o mesmo `BusinessNameGenerator`; o que existe de
  especifico e' (a) o setor `energy` nos dados de lingua, (b) o catalogo
  `data/definitions/energy/companies.json` com **1.074 empresas** (= 179 nacoes
  x 6 slots: national + regional1-3 + private1-2), gerado por
  `tools/gen_energy_company_names.gd`.
- **Grupos existem e sao por (nacao, setor do bem), em lotes de 12 ativos**
  (`kGroupChunkAssets`, `gdextension/src/sim/sim_constants.h`; semeadura em
  `gdextension/src/sim/blocks/crisis/investment.cpp:235`,
  `promote_private_buildings_to_groups`). A cifra de **386 grupos de mineracao**
  vem do briefing do dono (2026-12-12); esta espec exige medi-la por
  `get_groups()` no dia 0 antes de fechar a leva (item 5.3).
- **A nomeacao e' apresentacao, nao economia:** `Group::name` e' so' um campo
  publicado (`economy_sim.cpp:7932`; save em `save_state.cpp:787`/`2045`).
  Nomear nao move dinheiro - e' por isso que a leva de nomes pode ser
  byte-identica.
- **O mix de propriedade de extracao hoje e' uma lista no gerador de semente,**
  nao dado: `STATE_OIL_GAS` e `STATE_BY_COMMODITY` em
  `tools/build_extraction_seed.py:76-83`, auditado em
  `data/definitions/natural/extraction_2025.json` campo `owner` por
  nacao/recurso. A leva converte isso em dado versionado.
- **Estatal e privada ja' tem caminhos de financiamento distintos** (item 4):
  Tesouro/orcamento municipal para o ativo `state`, credito de grupo para a
  privada.
- **Nao duplicar:** `data/definitions/economy/ownership_baseline.json` ja'
  guarda IDE e `state_sectors` **qualitativo**, com `soe_share_gdp = null`
  declarado (sem fonte publicada). O arquivo novo abaixo e' outro recorte
  (fracao estatal **na extracao**, por setor e nacao) e nao substitui aquele.

---

## 1. Setores extrativistas cobertos e mapa para bens/receitas

Fonte de verdade do bem: `data/definitions/economy/goods.json` (125 bens,
campo `sector`). Fonte de verdade do primario: `kPrimaries` em
`gdextension/src/sim/ai/ai_templates.cpp` (21 primarios, sem insumo).

| setor de extracao | bens (id em goods.json) | `goods.sector` | ativo tipico | 1 nome por |
|---|---|---|---|---|
| `mining` (minerios, fosfato, carvao) | iron, copper, bauxite, lead, gold, phosphate, tungsten, rare_earths, sulfur, diamond, **coal**, **uranium** | `mining` (10) + `energy` (coal, uranium) | mina (`resolve_initial_mines`, `core/economy/geography_service.gd:931`) | grupo |
| `oil_gas` (petroleo/gas) | oil, gas | `energy` | poco (costa: `COASTAL_RESOURCES`, `geography_service.gd:31`) | grupo |
| `forestry` (madeira) | wood | `wood` | serraria/floresta (aptidao `forest_cover`) | grupo |
| `fishing` (pesca) | **nenhum** | - | **nenhum** | nao se aplica |
| `livestock` (pecuaria/frigorifico) | meat (receita `meat`: 1 feed -> 1 meat) | `food` | frigorifico/fazenda de criacao | grupo |

Notas de honestidade:

- **Pesca nao esta' modelada.** Nao existe bem, ativo, receita nem deposito de
  pesca no jogo (busca por `fish|pesca` em `goods.json`, `recipes.json`,
  `agriculture.json`: zero). O setor fica declarado no dado com
  `"modeled": false` e **sem fracoes**; o validador recusa fracao de pesca
  enquanto `modeled` for falso. Nada e' inventado para preencher a linha.
- **Carvao tem duas origens.** `coal` e' primario mineral (deposito) e tambem
  saida da receita `charcoal` (`wood -> coal`, `recipes.json`). Carvao de
  carvoaria e' **manufatura** (sector `wood`), nao extracao: o mix de `mining`
  nunca deve incidir sobre carvoaria.
- **`group.sector` nao distingue petroleo de carvao/uranio:** os tres caem em
  `goods.sector == "energy"`. Por isso o mapa bem -> setor (`sectors.*.goods`
  no JSON do item 3) e' a fonte unica, e a leva precisa expor, **so' leitura**,
  o bem dominante do grupo (item 5.1).
- **Receita** de um grupo de extracao = venda dos bens acima no mercado local
  (preco de `goods.json`, `base_price`) somada em `Group::revenue_total`. Nao
  ha' receita de concessao/royalty separada nesta conta; `Building::royalty` e'
  caminho existente (`concede`, `economy_sim.h`) e fica fora desta leva.

---

## 2. Nomeacao

### 2.1 Onde o gerador das eletricas vive

| peca | caminho | papel |
|---|---|---|
| gerador de runtime | `core/culture/business_name_generator.gd` | compoe `{type} {qualifier}`, `{type} {surname}`, `{surname} & {surname} {legal}`, `{type} {place}`... por cultura+setor+semente |
| dados por lingua | `data/definitions/culture/business_names/<code>.json` (32 linguas) | `sector_words.<setor>`, `types.<setor>` (10 por setor), `qualifiers`, `surnames`, `legal_suffixes`, `patterns`, `native` |
| mapa cultura -> lingua | `data/definitions/culture/culture_language.json` | cultura da nacao (em `CultureDb`) -> codigo de lingua |
| overlay do setor `energy` | `tools/business_names_data/_energy_sectors.py` | 1 `sector_word` + exatamente 10 `types` por lingua |
| builder | `tools/build_business_names.py` | injeta o overlay (`ENERGY_OVERLAY`, linhas 30 e 411-419) e valida o contrato |
| validador | `tools/validate_energy_names.py` + `tools/energy_brand_denylist.txt` | prova que nenhuma marca real sobrou nos pools e no catalogo |
| catalogo por nacao | `tools/gen_energy_company_names.gd` -> `data/definitions/energy/companies.json` | 179 nacoes x 6 slots = **1.074** empresas; semente `absi(hash("<ISO3>:<slot>")) % 100000`; ausencia declarada (`name_status = "no_data"`) |

### 2.2 O que ja' existe para grupos

- `GroupNamer.name_groups(sim, place_by_nation)` (`core/economy/group_namer.gd:33`):
  le `get_group_ranking()`/`get_groups()`, pega `origin_nation` + `sector`,
  cultura via `CultureDb.national_culture`, lugar = capital (ou vazio), semente
  `absi(hash(group_id)) % 100000`, unicidade no lote e fallback declarado
  `"<Setor> <ISO3>"` quando nao ha' cultura/setor.
- Grava por `set_group_names` (dicionario id -> nome) no nucleo; nomes persistem
  no save.
- **Limitacao real:** o mapa `SECTOR_TO_BUSINESS` e' generico. A extracao nao
  tem setor proprio.

### 2.3 O que a leva acrescenta (nomes)

1. **5 setores de nome novos**, no mesmo contrato do `energy`:
   `mining`, `oil_gas`, `forestry`, `fishing`, `livestock` - 1 `sector_word` +
   exatamente 10 `types` por lingua (32), grafia "Romanizado|Nativo" nas nao
   latinas. Arquivo de overlay novo:
   `tools/business_names_data/_extraction_sectors.py`, injetado explicitamente
   pelo builder como o `ENERGY` (mesma checagem de cobertura: faltam/sobram).
2. **Remapear `SECTOR_TO_BUSINESS`** para extracao, decidindo pelo bem dominante
   do grupo (nao so' pelo `goods.sector`):
   `mining -> mining`; `oil_gas -> oil_gas`; `wood -> forestry`;
   `food` com `meat` dominante -> `livestock`; `energy` com `oil`/`gas`
   dominante -> `oil_gas`, com `coal`/`uranium` dominante -> `mining`.
3. **1 nome por GRUPO**, nunca por planta: a chave e' `group.id` (que ja' e'
   por nacao+setor+lote de 12 ativos). Plantas continuam com o rotulo que tem
   hoje (`"%s - %s (mina)"`); a leva nao cria nome de planta.
4. Determinismo: a semente e' hash do `group.id` e o registro de unicidade e'
   por lote. Reexecutar em outro dia/save da' o mesmo nome; nao ha' sorteio com
   estado.

### 2.4 Sufixos/tipos por setor e lingua (exemplos de desenho)

Tipos genericos (nunca marca). Coluna = `sector_word`; celulas = 2-3 dos 10
`types` a curar por lingua.

| setor | pt | en | de | es | fr | ru (romanizado) |
|---|---|---|---|---|---|---|
| mining | Mineracao / Mineradora, Extracao Mineral | Mining / Mining Company, Ore Extraction | Bergbau / Bergbaugesellschaft, Erzbergbau | Mineria / Minera, Extractora | Mines / Miniere, Extraction Miniere | Gornoe Delo / Gornaya Kompaniya |
| oil_gas | Petroleo / Petroleira, Petroleo e Gas | Oil and Gas / Oil Company, Gas Exploration | Erdoel / Erdoelgesellschaft, Erdgas | Petroleo / Petrolera, Gas Natural | Petrole / Petroliere, Gaz Naturel | Neft i Gaz / Neftyanaya Kompaniya |
| forestry | Madeira / Madeireira, Florestal | Timber / Timber Company, Forestry | Forstwirtschaft / Forstbetrieb, Holz | Madera / Maderera, Forestal | Bois / Forestiere, Exploitation Forestiere | Lesnoe Delo / Lesnaya Kompaniya |
| fishing | Pesca / Pescaria, Pescados | Fishing / Fisheries, Fishing Company | Fischerei / Fischereibetrieb | Pesca / Pesquera | Peche / Pecherie | Rybnoe Delo / Rybnaya Kompaniya |
| livestock | Pecuaria / Frigorifico, Carnes | Livestock / Meatpacking, Meat Company | Fleisch / Fleischverarbeitung, Viehwirtschaft | Ganaderia / Frigorifico, Carnica | Elevage / Abattoir, Viande | Zhivotnovodstvo / Myasnaya Kompaniya |

Regra de marca (mesma do `energy`): so' categorias descritivas, combinadas com
sobrenomes/lugares genericos que o gerador ja' tem. Denylist estendida com
marcas reais de extracao (checagem, nao dado de jogo): Petrobras, Codelco,
Vale, Saudi Aramco, Gazprom, Rosneft, Equinor, Statoil, Pemex, PDVSA, YPF,
Sonatrach, Pertamina, Petronas, Coal India, ONGC, Ma'aden, LKAB, OCP,
Gecamines, Alrosa, Norilsk, Debswana, Namdeb, Meatco, Sonangol, NNPC,
Ecopetrol, ADNOC, QatarEnergy, KPC, Bapco, NIOC.
Validador: clone de `tools/validate_energy_names.py` para os 5 setores
(contagem 1+10, nativas, denylist, ids/nomes unicos).

### 2.5 Quantos nomes?

- Por grupo existente, por setor e nacao; nao ha' catalogo por planta.
- Ordem de grandeza estrutural: `grupos = ceil(ativos_do_setor_na_nacao / 12)`.
  Se os **386 grupos de mineracao** do briefing se confirmarem, isso implica
  ~4,6 mil ativos de mineracao no dia 0 (386 x 12); o numero e' derivado, nao
  medido, e entra no relatorio da leva medindo `get_groups()` no dia 0.
- A leva nao pre-gera catalogo: o nome e' derivado do `group.id` em runtime
  (diferente das 1.074 eletricas, que sao catalogo estatico porque o catalogo e'
  por nacao - 6 slots fixos - e nao por usina).

### 2.6 Estatais de extracao: buraco conhecido, decidido fora desta leva

`promote_private_buildings_to_groups` so' promove `building.owner == "private"`.
Ativo `state` **nao vira grupo** - logo, nao tem `Group::name` e nao recebe nome
por este caminho. Companhia estatal nomeada hoje so' nasce por
`create_state_company(nation, name, capital)` (`economy_sim.h`), com
`sector = "state"`.

Pergunta aberta para o dono (registrada aqui, **nao decidida**): nomear tambem as
estatais de extracao (por exemplo promovendo ativos `state` a `state_owned` com
nome) muda fluxo de dinheiro (item 4.3) e portanto **nao** entra na leva de
nomes. Fica como decisao da leva 2 junto com a aplicacao do mix.

---

## 3. Mix de propriedade por pais, como DADO

### 3.1 Arquivo

Novo: `data/definitions/economy/extraction_ownership.json`.
Substitui, como fonte de verdade, as listas `STATE_OIL_GAS` /
`STATE_BY_COMMODITY` de `tools/build_extraction_seed.py` (o script passa a ler o
JSON; a lista sai do codigo).

### 3.2 Contrato (ASCII)

```json
{
  "version": 1,
  "note": "Fracao ESTATAL de capacidade por setor de extracao e nacao. Banda fechada + fonte publica; nao e' medicao por empresa nem por campo. Ausente = default (privado).",
  "default_state_share": 0.0,
  "share_unit": "fracao da capacidade instalada do setor na nacao (0..1), ponto da banda",
  "applies_to": "ativos de extracao do setor (building.owner = state)",
  "bands": {
    "none": [0.0, 0.0],
    "minority": [0.10, 0.35],
    "mixed": [0.40, 0.60],
    "majority": [0.65, 0.90],
    "monopoly": [1.0, 1.0]
  },
  "sectors": {
    "mining": {"modeled": true, "goods": ["iron", "copper", "bauxite", "lead", "gold", "phosphate", "tungsten", "rare_earths", "sulfur", "diamond", "coal", "uranium"]},
    "oil_gas": {"modeled": true, "goods": ["oil", "gas"]},
    "forestry": {"modeled": true, "goods": ["wood"]},
    "fishing": {"modeled": false, "goods": [], "note": "sem bem/ativo de pesca; sem fracoes"},
    "livestock": {"modeled": true, "goods": ["meat"]}
  },
  "nations": {
    "BRA": {
      "oil_gas": {
        "band": "majority",
        "state_share": 0.6,
        "basis": "state_control_documented",
        "note": "Uniao controla o capital votante da Petrobras; operacao do pre-sal majoritariamente da companhia",
        "sources": [
          {"title": "Petrobras - Composicao acionaria", "url": "https://petrobras.com.br/investidores/composicao-acionaria", "year": 2025}
        ]
      },
      "mining": {
        "band": "none",
        "state_share": 0.0,
        "basis": "no_majority_state",
        "note": "Vale privatizada em 1997; BNDESPar e fundos de pensao sao minoritarios (sem controle estatal)",
        "sources": [
          {"title": "Vale - Estrutura acionaria", "url": "https://vale.com/pt/investidores", "year": 2024}
        ]
      }
    }
  }
}
```

Regras de leitura (contrato, nao sugestao):

1. Chave ausente em `nations.<ISO3>` ou setor ausente = `default_state_share`
   (0.0, privado). Nada e' inferido de vizinho, regiao ou PIB.
2. `state_share` e' **o unico numero que o codigo le**; `band` + `sources` sao a
   prova de que ele nao foi inventado. O validador exige `state_share` dentro da
   faixa da `band` e `sources` nao vazio quando `basis != "declared"`.
3. `basis` e' um destes: `state_control_documented` (Estado controla a
   companhia dominante), `state_monopoly_documented` (monopolio legal/de fato),
   `partial_state_documented` (participacao estatal relevante, sem controle),
   `no_majority_state` (setor privado, com a fonte provando o "nao"),
   `declared` (escolha de design em regime estatal sem companhia listada; exige
   `note` explicando) e `not_modeled` (setor sem bem/ativo).
4. Refinamento por bem dentro de um setor (realidade muito desigual):
   ```json
   "IND": {
     "mining": {
       "band": "minority", "state_share": 0.20, "basis": "partial_state_documented",
       "sources": [{"title": "NMDC Annual Report", "url": "https://www.nmdc.co.in/investors", "year": 2024}],
       "by_good": {
         "coal": {"band": "majority", "state_share": 0.80, "basis": "state_control_documented",
                  "note": "Coal India responde por ~4/5 da producao nacional",
                  "sources": [{"title": "Coal India Annual Report", "url": "https://www.coalindia.in/investors", "year": 2024}]}
       }
     }
   }
   ```
   `by_good` vence o setor para aquele bem; ausente, vale o setor.
5. Validacao de coerencia com o jogo: todo `goods` listado em `sectors.*` deve
   existir em `goods.json`; toda nacao deve existir em
   `data/definitions/world/out/nations.csv`; `fishing` com fracao = erro.

### 3.3 Ancoras reais (faixas, nao numeros finos)

Estas linhas entram no JSON com a fonte; aqui so' o desenho da banda. "Banda"
nunca e' medida de producao - e' **fracao estatal declarada para o jogo**.

Petroleo/gas (`oil_gas`):

| nacao | companhia estatal de referencia | banda |
|---|---|---|
| SAU | Saudi Aramco (Estado ~98%) | monopoly |
| IRN | NIOC | monopoly |
| IRQ | INOC/SOMO | monopoly |
| KWT | KPC | monopoly |
| ARE | ADNOC | monopoly |
| QAT | QatarEnergy | monopoly |
| BHR | Bapco/Nogaholding | monopoly |
| DZA | Sonatrach | monopoly |
| LBY | NOC | monopoly |
| AGO | Sonangol | monopoly |
| VEN | PDVSA | monopoly |
| MEX | Pemex | monopoly |
| BOL | YPFB | monopoly |
| AZE | SOCAR | monopoly |
| TKM | Turkmennebit | monopoly |
| UZB | Uzbekneftegaz | monopoly |
| MYS | Petronas | monopoly |
| CHN | CNPC/Sinopec/CNOOC | majority (0.9-1.0) |
| IDN | Pertamina | majority |
| OMN | OQ/PDO (PDO 60% Estado) | majority |
| NOR | Equinor (Estado ~67%) | majority |
| RUS | Rosneft/Gazprom (controle estatal) | majority |
| KAZ | KazMunayGas | majority |
| COL | Ecopetrol (Estado ~88%) | majority |
| NGA | NNPC | majority |
| VNM | PetroVietnam | majority |
| THA | PTTEP (via PTT estatal) | majority |
| ECU | Petroecuador | majority |
| ARG | YPF (Estado 51%) | majority |
| EGY | EGPC | majority |
| IND | ONGC (Estado ~60%) | majority |
| BRA | Petrobras (capital votante da Uniao) | majority (0.6) |
| PER | Petroperu (refino; upstream privado) | minority |
| MMR | MOGE | monopoly |
| COG | SNPC | monopoly |
| USA, CAN, GBR, AUS, FRA, GUY, SUR | setor privado (sem estatal de controle) | none |

Mineracao (`mining`):

| nacao | ancora | banda |
|---|---|---|
| CHL | Codelco (100% Estado, ~1/4 do cobre) | mixed (0.25-0.35) |
| MAR | OCP (fosfato) | monopoly (by_good phosphate) |
| TUN | Gafsa (fosfato) | monopoly (by_good phosphate) |
| SWE | LKAB (ferro) | monopoly (by_good iron) |
| UZB | Navoi MMC (ouro) | majority (by_good gold) |
| KGZ | Kyrgyzaltyn (ouro) | majority (by_good gold) |
| SAU | Ma'aden (Estado majoritario) | majority |
| BOL | COMIBOL | majority |
| VEN | CVG/Ferrominera | monopoly |
| CHN | Chinalco/Minmetals/China Coal | majority |
| IND | NMDC/Coal India (por bem) | minority setor; coal majority |
| IDN | MIND ID (51% da Freeport Indonesia) + Antam | majority (copper/gold); coal minority (by_good) |
| ZMB | ZCCM-IH (Mopani; minoritaria nos demais) | minority |
| NAM | Namdeb (50/50) | mixed (by_good diamond) |
| BWA | Debswana (50/50) | mixed (by_good diamond) |
| COD | Gecamines (participacoes minoritarias) | minority |
| RUS | Alrosa (participacao estatal) | minority |
| MNG | Erdenes Tavan Tolgoi (carvao) | minority/mixed |
| UKR | setor de uranio estatal | majority (by_good uranium) |
| NER | Somair (Estado minoritario) | minority (by_good uranium) |
| BRA, AUS, CAN, USA, ZAF, PER | sem estatal de controle (Vale, BHP/Rio, Cameco, Sibanye privados) | none |

Madeira (`forestry`):

| nacao | ancora | banda |
|---|---|---|
| MMR | Myanmar Timber Enterprise | majority |
| IDN | Perhutani (teca; pulpwood privado) | minority |
| RUS | fundo florestal estatal, exploracao privada | minority |
| SWE | Sveaskog (~14% da area florestal) | minority |
| FIN | Metsahallitus | minority |
| NOR | Statskog | minority |
| CHN | fazendas florestais estatais + producao coletiva | minority |
| BRA, CAN, COD, GAB | concessoes privadas (terra publica licenciada nao e' empresa estatal) | none |

Pecuaria/frigorificos (`livestock`):

| nacao | ancora | banda |
|---|---|---|
| NAM | Meatco | majority |
| BWA | Botswana Meat Commission | majority |
| CUB | setor estatal | monopoly (basis declared) |
| CHN | COFCO/fazendas estatais | minority |
| SAU | SALIC (fundo estatal) | minority |
| RUS/BLR | agro-holdings estatais | minority |
| BRA, ARG, URY, AUS, USA, CAN, NZ | JBS/Marfrig/Minerva, frigorificos privados/cooperativas | none |

Pesca (`fishing`): `modeled: false` - nenhuma fracao, nenhuma ancora.

### 3.4 O que este dado NAO afirma

- Nao afirmamos fracao exata de producao, capacidade, receita ou lucro. A
  `state_share` e' ponto de uma banda declarada para o jogo; a fonte ancora a
  direcao e a banda.
- Codelco nao e' "100% da mineracao chilena": a banda `mixed` existe exatamente
  para isso.
- Nao herda nada de `ownership_baseline.json` (IDE/`state_sectors` qualitativo)
  nem o substitui.
- Nao cobre IDE, banco, energia eletrica, servicos nem industria de
  transformacao: so' os 5 setores acima.
- Nacao ausente = privada. Sem fonte, sem fracao - e isso e' dito no relatorio.

---

## 4. Semantica: como estatal e privada ja' financiam capex

### 4.1 Caminho estatal (existe hoje)

- Ativo com `owner == "state"`: obra/capex e' pago pelo **orcamento do
  municipio** (`gdextension/src/sim/actions.cpp:352-355`, `commit_budget =
  city->government_budget`; erro limpo "orcamento insuficiente").
- Grupo `state_owned` (criado por `create_state_company`, capital tirado do
  orcamento das cidades, conservando o dinheiro): **lucro vai para o orcamento
  do anfitriao** em vez de dividendo (`blocks/crisis/investment.cpp:159-166`);
  nao paga dividendo (`blocks/money/fiscal.cpp:112`); toma credito do **banco
  publico** da nacao de origem (`blocks/money/bank_credit.cpp:416`); nao entra
  na bolsa (`blocks/money/stock.cpp:389`).
- Conferido em `fiscal.cpp:104-113`: o `b2b_spend_advance_day` roda **antes**
  do `continue` de `state_owned`, entao a janela do pagador B2B continua em dia
  para a estatal. Se a leva 2 mexer em `state_owned`, esta ordem e' invariante a
  preservar.

### 4.2 Caminho privado (existe hoje)

- Caixa do grupo primeiro; acima dele, **credito de grupo** (C3/D-107:
  `bank::lend`, juro e amortizacao em `bank_period.cpp`), incluindo o credito de
  **capacidade** do R6. Contrato completo em
  `docs/economy/wholesale_payer.md` secao 12 e `docs/economy/C3_group_balance.md`.
- Reserva de capital de giro e a precedencia de earmark (R6 12.7) seguem valendo
  para o grupo privado; nao se mexe nisso.

### 4.3 Consequencia para o escopo

Aplicar o mix **muda fluxo de dinheiro**: um grupo que vira `state_owned` deixa
de pagar dividendo e manda lucro ao orcamento; um ativo que vira `state` passa a
gastar orcamento municipal em vez de caixa de grupo. Portanto:

- **Leva 1 (esta): nomes + dado + relatorio. O mix NAO e' aplicado.** O
  `owner`/`state_owned` do mundo continua exatamente como hoje (incluindo a
  lista atual de `build_extraction_seed.py`, que so' passa a ler o JSON).
- **Leva 2 (futura): aplicar o mix** de forma declarada, com flag propria e
  gate de equivalencia - ela **nao** podera ser byte-identica por construcao, e
  precisa do proprio plano de teste.

### 4.4 Conversao de propriedade (privatizar/nacionalizar) - alavanca futura

A API **ja' existe** e nao sera' tocada:

- `EconomySim::privatize(city, building, buyer_group)` - comprador paga o valor
  contabil ao governo (`economy_sim.h`).
- `EconomySim::nationalize(city, building)` - vira `state`, compensa 50% do
  valor contabil (`kNationalizationCompensation`), derruba confianca por
  `kNationalizationDays` (=180) para 0.35 (`sim_constants.h:747-749`;
  `economy_sim.cpp` `apply_nationalize`).
- `concede(city, building, group, royalty)` - concessao de mina estatal com
  royalty (B5).

Transformar isso em **alavanca do jogador** (UI/ordem com custo politico
visivel, notificacao, i18n) e' leva futura e explicitamente **fora** desta
espec. Nada de UI aqui.

---

## 5. Escopo da leva, quando vier

### 5.1 Entra

1. Overlay `tools/business_names_data/_extraction_sectors.py` (5 setores x 32
   linguas, 1 `sector_word` + 10 `types`) + injecao no
   `tools/build_business_names.py` + regeneracao dos
   `data/definitions/culture/business_names/*.json` + validador
   `tools/validate_extraction_names.py` com denylist de extracao.
2. Remapeamento do `SECTOR_TO_BUSINESS` (`core/economy/group_namer.gd`) por bem
   dominante (item 2.3).
3. Campo **so' leitura** no `get_groups()`/`get_group_ranking()`: bem dominante
   (e fracao de capacidade dos demais), para o namer escolher o setor. Sem
   mudanca de tick.
4. `data/definitions/economy/extraction_ownership.json` + loader/validador
   (`tools/validate_extraction_ownership.py`) + leitura pelo
   `tools/build_extraction_seed.py` no lugar de `STATE_OIL_GAS`.
5. Relatorio em status: por nacao/setor, **declarado** (JSON) vs **efetivo**
   (`get_investment_status` ja' publica producao/emprego/capacidade por
   estatal/nacional/estrangeiro) + lista de grupos de extracao com nome.
6. Flag unica `extraction.named_groups` (dado de flags do projeto, default
   **OFF**). Com OFF: `GroupNamer` usa o mapa de hoje e o status nao ganha
   campos novos; com ON: setores novos + campos novos.

### 5.2 Nao entra

- `owner_kind`, `state_owned`, credito, preco, dividendo, tick, save schema,
  UI/HUD, i18n.csv, `docs/economy_ai/decisions.json`.
- Nomear ativos `state` / estatais de extracao (item 2.6).
- Aplicar o mix (item 4.3) e expor privatizar/nacionalizar ao jogador (4.4).

### 5.3 Criterio de aceite

- **OFF = mundo identico:** os testes de 5.4 e uma sonda de 90 d com a flag OFF
  produzem **save e status byte-identicos** ao baseline, e os nomes de grupo sao
  exatamente os de hoje.
- **ON = nomes aparecem:** 0 grupos de extracao com `name == id`; amostra de 3
  nacoes com `nome`, `setor de nome` e `bem dominante` no status; unicidade
  dentro da nacao+setor.
- **Nenhuma marca real** nos pools/catalogo (validador + denylist).
- **Dado do mix:** 100% das entradas com `sources` (ou `basis` explicito),
  `state_share` dentro da banda, `by_good` coerente com `goods.json`, `fishing`
  sem fracao.
- **Relatorio:** declarado vs efetivo publicado por nacao/setor, com o
  `default_state_share` explicitado para as nacoes ausentes (nada de buraco
  silencioso).
- **Save/load:** nomes persistem apos salvar e carregar (campos ja'
  serializados; teste de round-trip).
- **Contagem:** `get_groups()` no dia 0 registra os grupos de extracao por
  setor (mineracao incluida) - o numero do briefing (386) e' confirmado ou
  corrigido no relatorio, nunca repetido de memoria.

### 5.4 Testes a rodar (so' os relevantes)

- `tools/economy_integration_test.gd` e `tools/economy_ai_test.gd` (contrato e
  status).
- `tools/population_demo_test.gd` (fixture AGRIA/PORTUS continua verde).
- Sonda de equivalencia OFF/ON 90 d (save + status) - a prova do criterio.
- **Nao** rodar `economy_long_run_test.gd` (a leva nao muda acumulacao) nem
  `economy_panel_test.gd` (BOM pre-existente, painel fora do escopo).
- Se o campo novo do grupo entrar no C++: build da GDExtension e
  `sim_unit_tests` verdes (as assercoes do bloco de investimento nao devem
  mudar).

### 5.5 Riscos e regressoes esperadas

- **Renomeacao de saves existentes:** os nomes atuais foram gravados por
  `GroupNamer` com o mapa generico. Com a flag ON, o mesmo grupo passa a
  `Mineradora ...`. E' apresentacao, mas o save muda; declarar no changelog da
  leva e nao reescrever nome por cima de nome ja' dado ao jogador sem aviso.
- **Status e' baseline de gate:** qualquer campo novo fora da flag quebra
  comparacoes (`trajectory` 498bd2fd e afins). Por isso o item 5.1.3 e' gated.
- **Custo de dados:** 5 setores x 32 linguas = 160 blocos de 11 termos para
  curar, com regra de marca. E' o trabalho real da leva; o codigo e' pequeno.
- **Ambiguidade `energy`:** se o bem dominante nao for exposto, petroleo vira
  "Coal India" e carvao vira "Petroleo". O item 5.1.3 nao e' opcional.
- **Duplicidade de fonte de verdade:** enquanto `STATE_OIL_GAS` existir no
  `build_extraction_seed.py` **e** o JSON, os dois podem divergir. A leva tem de
  remover a lista do script no mesmo commit.

---

## 6. Referencias

- Nomes: `core/culture/business_name_generator.gd`,
  `core/culture/culture_db.gd`, `data/definitions/culture/business_names/`,
  `data/definitions/culture/culture_language.json`,
  `tools/build_business_names.py`, `tools/business_names_data/_energy_sectors.py`,
  `tools/validate_energy_names.py`, `tools/energy_brand_denylist.txt`.
- Catalogo das eletricas: `tools/gen_energy_company_names.gd`,
  `data/definitions/energy/companies.json` (1.074).
- Nomes de grupo: `core/economy/group_namer.gd`,
  `gdextension/src/economy_sim.cpp` (`set_group_names`, `get_groups`),
  `gdextension/src/sim/save_state.cpp`.
- Grupos e propriedade: `gdextension/src/sim/blocks/crisis/investment.cpp`,
  `gdextension/src/sim/blocks/money/{fiscal,bank_credit,stock,state_levers}.cpp`,
  `gdextension/src/sim/actions.cpp`, `gdextension/src/sim/sim_constants.h`.
- Extracao: `data/definitions/natural/deposits.json`,
  `tools/build_extraction_seed.py`, `data/definitions/natural/extraction_2025.json`,
  `core/economy/geography_service.gd`, `docs/economy/mine_stages.md`.
- Dinheiro de grupo: `docs/economy/wholesale_payer.md` secao 12,
  `docs/economy/C3_group_balance.md`, `docs/economy/B5_state_levers.md`.
- Base de IDE/estatais por pais (nao substituida):
  `data/definitions/economy/ownership_baseline.json`.
