# ROADMAP_STATUS — reconciliação do spec mestre × implementado

**Data:** 2026-12-08 · **Worktree:** `G:/projetos/opengs-wt-r6` · **Branch:** `rework/r6-trabalho`, HEAD `76c98ce6` · **Main:** `3d456dfa`
**Fontes:** `G:\projetos\opengs-icons-private\specs\REWORK_spec_mestre.md` (§1–§12), `docs/economy/rework/*.md` (R0–R6d, `ESCALA_desenho.md` §17–§19, planos e `qa/qa_escala.md`), `GAME_STATE.md` e `git log` da branch e da main.
**Natureza:** documento de leitura/reconciliação. Nenhum código, dado, cena, `project.godot` ou `decisions.json` foi tocado. O worktree tem alterações não commitadas pré-existentes em `data/definitions/i18n/i18n.csv` e `docs/economy_ai/decisions.json`, **não tocadas** por esta tarefa.

## Legenda

| Status | Significado |
| --- | --- |
| **FEITO-MAIN** | Entregue e presente na `main`; commit/merge indicado. |
| **NA-BRANCH** | Entregue somente em `rework/r6-trabalho` (ou outra branch não mergeada); commit indicado. |
| **PARCIAL** | Mecanismo existe, mas falta parte explícita do item; o que falta está na célula. |
| **PENDENTE** | Não implementado; onde está planejado (bloco, fase ou doc). |
| **ADIADO-DECLARADO** | Decidido fora do escopo atual, com registro em doc. |

> **Nota de nomenclatura.** O spec §12 usa **R8 = frota + visual**. Alguns docs posteriores do R6 (`R6_plano.md`, `R6b_desenho.md`, `R6c_desenho.md`, `POS_R5_simulacao.md` §e) chamam de “R8” uma fase fiscal/comércio/política. Neste documento **R8 é o do spec §12**; a fase fiscal/política aparece em §11.

## Visão rápida

| Bloco | Status geral | Onde está a evidência |
| --- | --- | --- |
| R0 fundações | FEITO-MAIN | merge `c3b61d4b` |
| R1 dinheiro/Tesouro | FEITO-MAIN | merge `dbf5e73d` |
| R2 bancos | FEITO-MAIN (charter só em crise) | merge `e96d7442` |
| R3 externo | FEITO-MAIN | merge `881db855` |
| R4 preços | FEITO-MAIN (venda de arbitragem fora) | merge `3f692f13` |
| R5 pessoas | FEITO-MAIN | merge `e330521a`; flags ON no R5g Leva 3 |
| R6 trabalho + investimento | FEITO-MAIN (mecanismo); flip em `63c74682` | merge `0b1553d0` |
| ESCALA indústria | FEITO-MAIN; resíduos abertos | merges `5c4556a7`, `ba31283c`, `3d456dfa` |
| Energia §5 | PARCIAL só na branch | `9df9018c` (P1 mínimo, flag `power_fuel` OFF) |
| R7 moradia | PENDENTE | nenhum doc/commit de implementação |
| R8 frota + visual | PENDENTE (frete ao dono parcial no R3b) | `R3.md` §13; sem doc R8 |

---

## §1 DINHEIRO E ATORES

### §1.1 Indivíduos (ex-famílias)

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Coortes por região: 8 faixas etárias × 5 estratos (+ gênero) | FEITO-MAIN | R5a, merge `e330521a`; `docs/economy/rework/R5.md` §R5a; `people.cohorts` no `rework.json` e 2 gêneros nas células (R5a) |
| Estratos nomeados (Vulneráveis…Elite) em pt/en/es | FEITO-MAIN | R0.1, merge `c3b61d4b`; `I18n.stratum_name()` |
| Cultura e religião como distribuições regionais | FEITO-MAIN (pré-rework) | `GAME_STATE.md` §9 (dados de cultura v2) |
| Posição política como distribuição | PENDENTE | fase política (§11); não há camada de opinião/partido no núcleo |
| Escolaridade como atributo da coorte; renda pelo mercado | FEITO-MAIN | R5e (Barro-Lee/UNESCO) e R5b/R5d; flags `people.education` ON desde o R5g Leva 3 |
| Consumo por hierarquia de Maslow; fim do rateio de 45% | FEITO-MAIN | R5b, merge `e330521a`; `docs/economy/rework/R5.md` §R5b |
| Reserva de segurança de 6 meses de cesta | FEITO-MAIN | R5b (colchão de 180 d) |
| Dívida de família (campo morto) apagada | FEITO-MAIN | não há campo `family_debt`/`household_debt` no núcleo (busca em `gdextension/src/sim/`); sem leva do rework |
| Provisórios: renda externa de subsistência e imposto flat | FEITO-MAIN | R3d (teto/subsistência) e imposto flat existente; ambos declarados provisórios |
| Futuro: pensão, seguro-desemprego, dividendos/ações, tributação completa | PENDENTE | fase política (§11) |

### §1.2 Caixa regional e Empresas

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Fusão `firm_cash` + `service_cash` → caixa privado por região | FEITO-MAIN | R1a, merge `dbf5e73d`; `rework.regional_cash.enabled=true` |
| `Group` → Empresas privadas, operando 100% do caixa próprio | FEITO-MAIN | R0.1 (rótulo) + R1c (`firms_own_cash`, commit `894d666e` conforme `GAME_STATE.md` §14) |
| Nascimento por semeadura/investimento/incorporação e teto por país | PARCIAL | grupos da D-131 existem e investem; “incorporação de negócio local” e teto por país não estão fechados nos docs do rework |
| Categorias futuras: construtoras, tradings, empresas de logística | PENDENTE | fase futura (§11) |
| Lucro excedente distribuído aos estratos (peso renda^1,6) | FEITO-MAIN (pré-rework) | mecanismo anterior; re-baselinado no R6/FB2 (`FB2_desenho.md` §7.3) |
| Sem falência de região: salário atrasado + planta fecha aos 60 d | FEITO-MAIN (pré-rework) | C1/D-102 + D-126/D-083; não reaberto no rework |
| Serviços com emprego demanda-dirigido (pêndulo) | FEITO-MAIN | R6b, merge `0b1553d0`, flip em `63c74682` |
| Nacionalização (arquitetura pronta; ação política) | PENDENTE | fase política (§11); dono/ativo já muda de mão no leilão/crise (R2c), mas o botão de nacionalização não existe |

### §1.3 Mercados

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Mercado regional como único nível de formação de preço | FEITO-MAIN (pré-rework, mantido) | R4 preserva o mercado regional; `floor_cost` não muda quem forma preço |
| Camada nacional (frete, sem tarifa; índice informativo) | FEITO-MAIN | R3a, merge `881db855` |
| Camada mundial país↔país real | FEITO-MAIN | R3c, merge `881db855` |
| Blocos econômicos e trânsito entre vizinhos | PENDENTE | fase de diplomacia (§11) |

### §1.4 Governo Nacional

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Prefeitura/IPTU municipal morrem; um Tesouro por país | FEITO-MAIN | R1b, merge `dbf5e73d`; `rework.national_treasury.enabled=true` |
| Envelopes mensais automáticos às regiões | FEITO-MAIN | R1b (limite mensal por população com piso; sem saldo estacionado) |
| Envelopes como decisões/sliders do jogador | PENDENTE | fase política |
| Investidor estatal nacional prioriza o país | FEITO-MAIN (pré-rework) | D-131; “desenvolvimento regional dirigido” pelo jogador não existe |
| Dívida pública com títulos reais e juros atrelados à taxa básica | FEITO-MAIN (pré-rework) | C2b1/D-104 (`gov_bonds`, Taylor); regras de emissão/compradores pendentes na fase política |
| Emissão do BC ≤1% M0 como válvula | FEITO-MAIN (pré-rework) | C2b1/D-104 |
| Imposto flat provisório | FEITO-MAIN | mantido como provisório declarado |
| Royalties sobre extração privada (CFEM/petróleo, alíquotas por recurso) | PARCIAL | existe royalty de concessão B5 com `kConcessionRoyaltyRate = 0.05` (`gdextension/src/sim/sim_constants.h`); não há alíquotas por commodity nem âncora CFEM/petróleo |
| Concessões, tarifas e IPTU → imposto nacional sobre imóveis | PENDENTE | fase política |
| Cesta `army` inerte até a fase militar | ADIADO-DECLARADO | §1.4: segue inerte, como decidido; fase militar em §11 |

### §1.5 Bancos e BC

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Capitalizar os 3 bancos/nação no dia 0 com dado real | FEITO-MAIN | R2a, merge `e96d7442`; `data/definitions/economy/bank_seed.json` |
| Competição e alocação por relacionamento + solidez + pêndulo | FEITO-MAIN | R2b1 (`deposits_alloc` no `rework.json`) |
| Depósitos de regiões/empresas; pessoas físicas fora | FEITO-MAIN | R2b1 |
| Dividendo por meta de capital (~10%, sem 50% fixo) | FEITO-MAIN | R2a (`dividend.target_ratio = 0.10`) |
| Falência de banco privado: leilão com desconto, públicos como último comprador | FEITO-MAIN | R2c (`resolution=true`, `auction`) |
| Criar banco público em runtime (charter) | PARCIAL | `charter_public_bank` existe como alavanca de crise (`R2.md` §9.1); botão formal e regras da fase política não existem |
| Rating de crédito A–CCC por estrato | PENDENTE | planejado com o crédito imobiliário no R7 (`R2_plano.md` §72) |
| Câmbio (paridades, peg, reservas, ouro) mantido | FEITO-MAIN (pré-rework) | C2c, não alterado pelo rework |
| Sem juros de depósito | FEITO-MAIN (declarado) | R2_plano; política futura |

### §1.6 Setor Externo

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| `foreign_cash` sem orçamento eliminado; comércio país↔país | PARCIAL | R3c/R3f, merge `881db855`: o vazamento sem orçamento morre (tudo passa pelo BoP; `P_RoW = -foreign_cash`), mas a conta nominal do Resto do Mundo **não é zerada** por decreto; caminho OFF legado preservado |
| Preço mundial emerge da oferta/demanda | FEITO-MAIN | R3c |
| Combustível fantasma das térmicas morre | NA-BRANCH | `9df9018c` (leva P, etapa 1), flag `rework.power_fuel` **default OFF** e ainda ausente do `rework.json` |
| Balança de pagamentos por país | FEITO-MAIN | R3e, save v45; merge `881db855` |
| `transport_cash` morre; frete vai a quem transporta | FEITO-MAIN | R3b, merge `881db855` (dono provisório: setor privado da origem; frota real no R8) |
| IDE das empresas; portfólio futuro | PARCIAL | IDE existe; portfólio/ações de pessoa física é fase futura |

---

## §2 PRODUÇÃO E PLANTAS

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Manutenção proporcional ao tamanho/nível da planta; sem pagar → degrada → hiberna | FEITO-FLAG | `rework.plant_maintenance` + `rework.maintenance_efficiency` (default **false**), taxas declaradas em `data/definitions/economy/maintenance.json` (2%/ano indústria, 1%/ano estrutura, SMRP MC/RAV; share 0,50 herdado do b2): accrual diário não monetário no custo/margem/EMA e curva diária de eficiência até `crisis.mothball_efficiency_retention` (0,60) em `crisis.mothball_days` (50 d), sem substituir o gatilho `loss_days` (D-126). Falta: gate 10/90 d e flip |
| Infraestrutura afeta produção e frete; orçamento de obras com efeito econômico | FEITO-FLAG | `rework.infra_production` liga `infra_productivity_multiplier` (B5, 1,0–1,30) no teto da planta INDUSTRIAL pelo mesmo helper do primário; `rework.infra_freight` liga `infra_access_multiplier` no frete RODOVIÁRIO da origem-cidade (navio/avião em 1,0). Ambos default **false**; falta: gate 10/90 d e flip |
| Demolição com valor de sucata | FEITO-FLAG | `rework.demolition_scrap` (default **false**): comando `demolish` com sucata = valor de livro × `crisis.auction_discount` (30%, reusa D-126), paga pelo setor de serviços ao dono (dinheiro conservado), demissão e remoção no prólogo do dia seguinte; bloqueia falida, último fornecedor e estratégica sem o Estado. Sem IA na v1; falta: gate 10/90 d e flip |
| Produção ancorada em vendas+estoque-alvo, `pick_recipe`, rampas, hibernação/leilão, safras/perdas/autoconsumo, expansão | FEITO-MAIN | mantidos; ver `GAME_STATE.md` §6/§8 e `R6_plano.md` |
| Futuro: tecnologia, qualidade de produto, poluição | PENDENTE | §11 (educação/pesquisa, qualidade “talvez”, poluição com saúde) |

---

## §3 PREÇOS E MERCADO

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Piso do preço = custo variável; preço-base vira referência | FEITO-MAIN | R4a, merge `3f692f13`; `prices.floor_cost=true` |
| Arbitragem por preço (comprar barato/vender caro) | PARCIAL | compra ON (R4b-1, default); venda **ADIADO-DECLARADO** por D17 (`R4_plano.md` §0.1) |
| Frete pago ao dono da frota que transportou | PARCIAL | R3b paga ao setor privado da **região de origem**, provisório até o R8 (`R3.md` §13) |
| Tetos arbitrários (512 embarques/dia, 1 kg/hab/dia) morrem; capacidade = frota real | PARCIAL | B2 (merge `ba31283c`) trocou 1024/512 por teto de cais; capacidade de frota real continua no R8 |
| Markup dinâmico 8–220% e estoque como pool regional | FEITO-MAIN (pré-rework, mantido) | R4_plano §2.4 (o que não muda) |
| Futuro: estocagem especulativa e contratos de longo prazo | PENDENTE | o B2B v1 em desenho (`76c98ce6`, §19.13) é contrato de **fluxo**, não estocagem especulativa |

---

## §4 TRABALHO

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Emprego persistente nas coortes (pêndulo com memória) | FEITO-MAIN | R5d, merge `e330521a`; `people.employment` ON |
| Fazenda fora de safra / planta hibernada não empregam; desemprego sazonal | FEITO-MAIN | R5a (`seasonal_offseason_grace`) + R5d (demissão por hibernação/fechamento) |
| Escolaridade inicial semeada de dado real (UNESCO/Barro-Lee) | FEITO-MAIN | R5e, `education_seed = barro_lee` |
| Taxa de desemprego agregada por região/nação no status | FEITO-MAIN | R5.0/R5d (`unemployment_ilo`, `unemployment_formal`, `informality_rate`) |
| Migração interna recalibrada com âncora real de urbanização | PARCIAL | R5f implementou a muleta ΔWUP (ON no jogo); a **Migração 2.0** (salário × vaga) segue PENDENTE no `POS_R5_simulacao.md` §d |
| Corrigir prêmio salarial invertido em país pobre (bug) | FEITO-MAIN | corrigido em `c5495718` (R5d): o piso por nível `floor_lvl = floor × ratio[level] / ratio[0]` (`kLaborWageRatio` 1,00/1,15/1,30) existe no ramo sem valor adicionado e no alvo; prêmios **1,15** e **1,13043478** > limiar estrito 1,10 da escola (1,00/1,00 com `education_floor_off`). Regressão C++ em `test_employment.cpp` chamando `SimCore::update_wages` (gdp=0, comida cara, piso dominante) |
| Informalidade (ILOSTAT real) mantida | FEITO-MAIN | B7 + R5g; `informality_endogenous` ON |
| Fuga para o subemprego: informalidade como escolha endógena por coorte | FEITO-MAIN (mecanismo) | R6c (informalidade endógena) + R6d (subemprego D4), merge `0b1553d0`, flip `63c74682` |
| Equilíbrio do subemprego (Parte B) e alavancas de combate | ADIADO-DECLARADO | `R6d_desenho.md` §0 e D-R6d-8: D4 **não** reduz o ILO; o equilíbrio depende de demanda/investimento (fase b) e as alavancas (seguro-desemprego, encargos, formalização) são da fase política |
| Nuance fiscal: informal escapa da renda, não do IVA | PENDENTE | fase tributária/política (§11) |

---

## §5 ENERGIA

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Usinas privadas construídas/possuídas por empresas; cérebro D-131 investe em geração | PENDENTE | a usina é `PowerPlant` com dono nacional; `ESCALA_desenho.md` §19.4 nota que o cérebro não constrói usina nova na v1 |
| Combustível 100% real; embargo de óleo/gás como mecânica | NA-BRANCH | `9df9018c` (P1 mínimo): massa em t/MWh, demanda postada antes do trade e folha ancorada, atrás de `rework.power_fuel` default OFF. Embargo não existe |
| Manutenção/rampa de usina (regra da §2) | PENDENTE | depende da §2 (manutenção por planta), que segue aberta |
| Energia por prédio: MWh/t por receita, defaults declarados | PENDENTE | desenho em §19 (P1/P6); sem consumo industrial por planta no tick |
| Elasticidade-preço leve da demanda | PENDENTE | §19.8/§19.9 não implementado |
| Baterias, fator de pico, série mensal de vento | ADIADO-DECLARADO | §5 do spec: “NÃO entram”; balanço diário mantido |
| Despacho por mérito, redes/ilhas, interconexões, apagão, reserve-margin | FEITO-MAIN (pré-rework) | E2/E3/D-116; `ESCALA_desenho.md` §19.1 |
| Rede elétrica nacional v1-básica (contrato do pool + agregado no status) | PENDENTE | desenhada em §19.4.1 (P1b), flag `rework.power_grid_v1` default OFF |
| Seed de urânio e re-âncora de carvão/óleo/biomassa | PENDENTE | P2 e P5 de §19.9 |

---

## §6 MORADIA E URBANO

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Compra da casa própria com financiamento bancário; rating A–CCC por estrato | PENDENTE | R7; `R2_plano.md` §72 registra o rating como bloco do R7 |
| Sem prefeitura; expansão de zona por gatilho; moradia social pelo Tesouro; terra paga o Tesouro | PARCIAL | prefeitura/equalização morreram no R1b; orçamento de obras existe; moradia social e compra de terra pelo Tesouro não foram fechadas (R7) |
| Recalibrar construção vs depreciação (estoque encolhe ~0,5–1%/ano) | PENDENTE | R7; nenhuma mudança no rework |
| Ligar `housing_stress` → migração (fio solto) | PENDENTE | `gdextension/src/sim/housing.cpp:529` publica o sinal; não há consumidor na migração (só `housing.h`/`urban_types.h`) |
| Métricas novas: déficit habitacional e sem-teto por região | PENDENTE | R7 |
| Futuro: mercado de terra, especulação, construtoras nomeadas | PENDENTE | §11 |

---

## §7 DEMOGRAFIA

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| 8 faixas etárias (de 5) e gênero | FEITO-MAIN | R5a, merge `e330521a` |
| Nascimentos por TFR × mulheres em idade fértil | FEITO-MAIN | R5c |
| Mortes por CDR com pesos etários + excesso por fome | FEITO-MAIN | R5c + D6 (WPP2024); excesso por fome/severidade documentado em `R5.md` §R5c |
| Calibração com modificadores vivos (renda/educação/urbanização → fecundidade; fome/saúde → mortalidade) | PENDENTE | `R5.md` §R5c declara os modificadores de fecundidade **deferidos ao R5g**; não há implementação registrada. Está no `POS_R5_simulacao.md` §(c) (Demografia viva) |
| Expectativa de vida por país como métrica derivada | FEITO-MAIN | R5.0 (`life_expectancy`) |
| Escala de simulação (16,7% da pop real) mantida | FEITO-MAIN (pré-rework) | inalterada |

---

## §8 FROTA E LOGÍSTICA

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Frota no inventário da região (dono privado local, compra do caixa único; frota estatal via orçamento) | PENDENTE | R8; sem doc de implementação; hoje a capacidade é `fleet_scale`/`init_fleets` por população |
| Frete pago ao dono da frota | PARCIAL | R3b paga ao setor privado da região de origem, provisório até o R8 (`R3.md` §13.6) |
| Consumo de combustível na origem | PARCIAL | F4 (pré-rework) modela frota/combustível; a regra “na origem” do R8 não foi auditada aqui |
| Parâmetros reais por modal (navio/avião ≠ caminhão; âncoras IEA/UNCTAD) | PENDENTE | R8; `R3_plano.md` §1.5/§6 lista as fontes |
| Migração do save: frota nacional dividida por população | PENDENTE | R8 |
| Trem | PENDENTE | “não existe; candidato futuro” (§8) |

---

## §9 VISUAL DO COMÉRCIO

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Híbrido fita de fluxo (shader) → comboios/estrada viva (zoom perto) | PENDENTE | R8; o LOD atual de comboios (`GAME_STATE.md` §13.3) não é o híbrido do spec |
| 6 modelos aprovados, tipo do veículo = categoria da carga | PENDENTE | branches `feat/vehicle-models` e `feat/rotas-visual-proto` não estão na `main` |
| MultiMesh/instancing; teto de 24 comboios morre; escala formiguinha | PENDENTE | R8 |
| Cada comboio visível = viagem real da frota | PARCIAL | comboios existem; a ligação “1 comboio = 1 viagem real” não foi auditada aqui |

---

## §9b VISUAL DAS FORÇAS ARMADAS

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Mini-diorama (longe) → formação viva (perto), transição contínua | PENDENTE | fase militar/política; §9b declara “junto da fase militar/política” |
| Sem sombras; pictogramas por ramo; força em pips | PENDENTE | idem |
| Referências canônicas e MultiMesh dos comboios | PENDENTE | depende do R8 |

---

## §10 REGIÃO

| Item do spec | Status | Evidência / o que falta |
| --- | --- | --- |
| Unidade econômica = cidade + região (um mercado, um caixa, população de coortes com flag rural) | FEITO-MAIN | B3/D-085 (região = estados), R1a (caixa privado regional), R5a (coortes por cidade/interior) |
| Infra 0-3 como alavanca real e alvo de orçamento regional | PARCIAL (infra pré-rework) | B5/D-089 (`region.infra`) e R1b (orçamento de obras); o efeito econômico do orçamento de obras da §2 segue aberto |
| Decidido NÃO entrar agora: eventos naturais, ambiente/desmatamento, vocação regional visível | ADIADO-DECLARADO | §10 e §11 |
| Interior como um agregado por região | FEITO-MAIN (pré-rework) | B1/B4; escala de 16,7% mantida |

---

## §11 FORA DO REWORK (fases futuras)

| Fase | Status | Onde está registrada |
| --- | --- | --- |
| Política e impostos completos (tributação, tarifas, títulos, garantia de depósito, migração, eleições/partidos) | PENDENTE | §11; `POS_R5_simulacao.md` §(e); docs R6b/R6c |
| Telas/UI | PENDENTE | §11; `GAME_STATE.md` §11/§16 |
| Militar (demanda, M4, recrutamento por gênero) | PENDENTE | §11 |
| Macropolítica/diplomacia (blocos, acordos de passagem) | PENDENTE | §11 |
| Educação/pesquisa (tecnologia) | PENDENTE | §11 |
| Eventos naturais | PENDENTE | §11 |
| Ações/bolsa para pessoas físicas | PENDENTE | §11 |
| Concessões | PENDENTE | §11 (B5 cobre concessão de mina/fazenda, não o leilão geral) |
| Mercado de terra/especulação | PENDENTE | §11 |
| Tradings/contratos | PENDENTE | §11; B2B v1 (§19.13) é o primeiro contrato de fluxo |
| Qualidade de produto (talvez) | PENDENTE | §11 |
| Poluição/saúde | PENDENTE | §11 |
| Port da geração de mundo para C++ | PENDENTE | §11 (“decidido: pós-rework”) |

---

## §12 ORDEM DE IMPLEMENTAÇÃO (R0–R8)

| Fase | Status | Commit/leva | Observação |
| --- | --- | --- | --- |
| R0 — fundações | FEITO-MAIN | merge `c3b61d4b` | renames, TEMPLATES, constantes |
| R1 — dinheiro | FEITO-MAIN | merge `dbf5e73d` | caixa único, Tesouro, orçamento regional; royalties seguem parciais (B5) |
| R2 — bancos | FEITO-MAIN | merge `e96d7442` | capital, depósitos, dividendo, resolução |
| R3 — externo | FEITO-MAIN | merge `881db855` | camada nacional, frete ao dono, mundo, serviços, BoP |
| R4 — preços | FEITO-MAIN | merge `3f692f13` | piso = custo variável; arbitragem de compra |
| R5 — pessoas | FEITO-MAIN | merge `e330521a` | R5.0–R5g; flags ON no R5g Leva 3 |
| R6 — produção/energia | PARCIAL | merges `0b1553d0`, `5c4556a7`, `ba31283c`, `3d456dfa`; branch `9df9018c`, `76c98ce6` | trabalho/investimento no default; energia só na branch; §2 e §5 abertos |
| R7 — moradia | PENDENTE | — | sem doc/commit de implementação |
| R8 — frota + visual | PENDENTE | — | frete ao dono parcial no R3b; frota/visual sem início |

---

## Fila acordada

1. **Itens restantes do R6 (ANTES do merge).** Energia §5 (P0–P6 de §19.9: dado/massa em t/MWh, rede v1 `power_grid_v1`, urânio, liquidação, emprego, carvão/óleo/biomassa, prédio no mapa); §2 manutenção/demolição/infra (implementados atrás de flags default OFF — falta gate 10/90 d e flip); usinas privadas (`rework.private_plants`, S=0,483); elasticidade; resíduos de comida/ILO; fertilizante/fosfato; carvão; determinismo do RT com B2; UI da cauda de serviços. O **prêmio salarial** saiu desta fila: corrigido em `c5495718` (ver §4).
2. **QA independente da leva e merge para a `main`.**
   - B2B v1 desenhado em `76c98ce6` (`ESCALA_desenho.md` §19.13): contrato de fluxo comprador-grande → produtor, flag `rework.external.b2b_v1` default OFF, tarefas 1 (núcleo) e 2 (medição), sem flip; o flip só após 90 d e aceite do dono (§19.13.4).
   - O merge fecha a leva depois da QA; sondas 10 d (OFF = pin `626b1331…`) e flips só com aceite do dono.
3. **Blocos + telas.** Fila do dono; não há doc de detalhamento deste item neste worktree (declarado, não inventado).
4. **R7 — moradia.** Hipoteca + rating A–CCC, construção vs depreciação, moradia social por orçamento regional, `housing_stress` → migração, déficit/sem-teto.
5. **R8 — frota + visual.** Frota no inventário da região, parâmetros reais por modal, frete ao dono, comboios híbridos (MultiMesh/fita), §9b das forças armadas junto da fase militar.
6. **Levas futuras.** Saneamento de regiões/território (pendências de curadoria: `RUS-DON`/`RUS-MAR` em `GAME_STATE.md` §15; auditorias de cidade/porto); carvão energético (P5 de §19.9); B3 — portos construíveis como building no lote (§17.13.5); semicondutores/microchips (G1 parte D, `GAME_STATE.md` §16); fase política completa; militar; blocos/diplomacia; educação/tecnologia; eventos naturais; bolsa de pessoa física; concessões; mercado de terra; tradings; qualidade; poluição; port da geração de mundo para C++.

## Resíduos declarados (não maquiar)

| Resíduo | Fonte |
| --- | --- |
| Comida v2 em 28–30/179 (90 d) e 52/179 (365 d); ILO 170/172 | `ESCALA_desenho.md` §17.16/§18.10; `qa/qa_escala.md` §53–§62 |
| Barra numérica do fertilizante (`matched/posted`) sem limiar; fosfato ainda hiberna (42 no combo10; ~433–500 na Parte E) | §17.16.6/§17.16.9 |
| Lacuna de dado do carvão (seed ~2,2 kt/dia vs demanda ~107 kt/dia) | §17.14.9; §19.5 |
| Determinismo do RT com `port_budget` ativo não coberto pelo runner | `qa/qa_escala.md` §45 |
| `decisions.json` com resíduo de sonda de 05/12, fora dos commits | `GAME_STATE.md` §14 (entradas de 07/12) |
| `i18n.csv` e `decisions.json` modificados no worktree (não tocados nesta tarefa) | `git status` em 2026-12-08 |

## Testes

Nenhum teste executado: tarefa exclusivamente documental (um arquivo novo em `docs/`). Não houve Godot, build, lock, captura de UI ou de mapa.
