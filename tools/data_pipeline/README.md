# tools/data_pipeline — pipelines de dado do R5 (D1/D2/D3/D6)

Scripts de dado autorizados pelo dono (`R5_plano.md` §6, decisões `R5-D4/D5/D8/D10`).
Nada aqui roda dentro do jogo: são builders + validador em Python, fora do Godot.

## Regras

- **Nenhum número inventado.** Nação sem dado vai para `coverage.no_data` com o
  motivo; nunca é interpolada, extrapolada ou preenchida com média regional.
- **Fonte citável e pinada.** Todo JSON carrega `source`, `url`, `retrieved` e
  `sources[]` com `bytes` + `sha256` (64 hex) do arquivo-fonte baixado.
- **Downloads e temporários em `G:\opengs_tmp\r5dados`.** Raiz sobrescrevível por
  `OPENGS_TMP` ou `--cache`; nada é escrito no C:.
- **Idempotente.** Rodar duas vezes com o mesmo cache produz o JSON byte a byte
  igual (o `pins.json` do cache guarda o SHA de cada fonte; divergência aborta).
- **Mapeamento único de países.** `nation_codes.py` resolve ISO3 → 179 ids do
  jogo (`direct`, `iso_alias`, `proxy_parent`); nenhum builder tem tabela própria.

## Ordem

```powershell
$py = "C:\Users\artur\AppData\Local\Python\pythoncore-3.14-64\python.exe"
& $py tools/data_pipeline/build_education_attainment.py   # D1 -> education_attainment.json
& $py tools/data_pipeline/build_mortality_weights.py      # D6 -> mortality_by_age_2026.json
& $py tools/data_pipeline/build_urban_trajectory.py       # D2 -> urban_trajectory_wup.json
& $py tools/data_pipeline/build_labor_market.py           # D3 -> labor_market_2026.json
& $py tools/data_pipeline/build_service_consumption.py    # D-SERV -> service_consumption_shares.json
& $py tools/data_pipeline/validate_data_pipeline.py       # valida o que existir
```

Cada builder aceita `--check` (não escreve; só relata cobertura) e `--cache DIR`.

## Saídas

| ID | Arquivo | Consumidor no R5 |
| --- | --- | --- |
| D1 | `data/definitions/population/education_attainment.json` | R5e (semente de `edu_years`) |
| D6 | `data/definitions/population/mortality_by_age_2026.json` | R5c (`kAgeDeathWeight8`, `e0`) |
| D2 | `data/definitions/population/urban_trajectory_wup.json` | R5f (ΔWUP por nação) |
| D3 | `data/definitions/economy/labor_market_2026.json` | R5d/R5x (gate E) |
| D-SERV | `data/definitions/economy/service_consumption_shares.json` | R6b (leva futura: substitui `kServicesShare*`) |

`data/definitions/population/_sources.json` é o índice de fontes do diretório:
cada builder grava/atualiza só o próprio bloco (idempotente, ordem indiferente).

## D1 — escolaridade (Barro-Lee v2.2 + UNESCO UIS)

- `build_education_attainment.py`, ano semeado **2010** (último observado da v2.2).
- Barro-Lee `BL2013_MF_v2.2.csv` (ambos os sexos, grupos de 5 anos): `yr_sch` por
  faixa é a média **ponderada pela coluna `pop` da própria fonte**.
- Faixa 0-14: `yr_sch = 0` e `share_level = [1,0,0]` **por construção** (o
  Barro-Lee começa em 15 anos).
- `share_level` = `[lu+lp, ls, lh]` — aproxima `<8 / 8-12 / >12` anos por **nível
  de atendimento**; a distribuição crua fica em `attainment` e a regra em
  `share_level_rule`. É medida de nível, **não** de anos: não use como gate de
  identidade do `edu_years`.
- UNESCO UIS `MYS.1T8.AG25T99` entra só como **complemento nacional** (média 25+):
  preenche `no_data[].uis_national_yr_sch_25plus` para quem falta no Barro-Lee.
  Abrir faixas a partir de uma média nacional seria interpolação inventada — não
  é feito.
- Códigos legados do Banco Mundial usados pelo Barro-Lee (`ROM`→MDA, `SER`→SRB)
  são aplicados só quando o rótulo do próprio arquivo confere, e o registro sai
  com `method: "legacy_wbcode"`.

## D6 — mortes por faixa etária (WPP2024)

- `build_mortality_weights.py`. O plano cita
  `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz`; esse arquivo **não existe** na
  publicação do WPP2024 (que traz mortes por idade **simples**). A agregação para
  as 8 faixas é feita aqui a partir de `WPP2024_DeathsBySingleAgeSex_Medium_2024-2100.csv.gz`
  — mesma fonte e mesma família de arquivos já pinada em `age_structure_2026.json`
  (os SHAs de população e indicadores conferem com os de lá).
- `death_weight8[i] = (mortes_i/pop_i) / (Σmortes/Σpop)`; média ponderada por
  população = 1 (publicado em `diagnostics`). O núcleo usa só a razão entre os
  pesos, então o total de mortes é preservado por construção.
- Traz o gradiente que o legado de 5 faixas não tinha: par **65-74 / 75+** e as
  metades 25-34/35-44 e 45-54/55-64.
- `e0_wpp` = LEx do WPP2024 em 2026, só para validar o `e0` derivado do modelo
  (§2.3) — não é semente.
- Cobertura **179/179** (SOL usa a estrutura da Somália, `proxy_parent`, low).

## D2 — trajetória de urbanização (WUP2025)

- `build_urban_trajectory.py`, arquivo
  `WUP2025-F15-National-Definitions_percPop_by_category.xlsx` (aba `Urban`,
  definição nacional, 1950-2050). **Não existe revisão WUP de 2024**: a vigente
  é a de **2025**, publicada depois do WPP2024 — divergência declarada no script.
- Sai `urban_share_by_year` (nível publicado, 2026-2050) e `delta_by_year`
  (nível − nível de 2026). O R5f usa a **variação**; o nível nunca vira alvo.
- Validação cruzada contra as 10 nações-âncora de `urban_share_reference.json`
  (World Bank SP.URB.TOTL.IN.ZS, 2025): **diferença 0,000 p.p. nas 10** — as duas
  fontes são a mesma família WUP. O script só **relata** (tolerância 1 p.p.);
  nada é sobrescrito.
- Cobertura **179/179**, sem `no_data`.

## D3 — desemprego e classificação de renda (ILOSTAT + Banco Mundial)

- `build_labor_market.py`. ILOSTAT `UNE_DEAP_SEX_AGE_RT_A` pela API pública
  (`rplumber.ilo.org`), filtro `SEX_T` + `AGE_YTHADULT_YGE15`, **ano mais recente
  por país** (publicado em `unemployment_year`; 92 nações têm 2025, 20 têm 2024,
  e 20 ficam entre 2001 e 2019 — o ano real de cada uma está no arquivo).
- `unemployment_rate` em fração 0..1 e `unemployment_rate_pct` como publicado.
- `CLASS.xlsx` do Banco Mundial (aba `List of economies`) → `income_group`
  `HIC/UMC/LMC/LIC/INX`, com `income_group_by_nation` cobrindo as 179. O arquivo
  **não** carrega o rótulo "FY2026" no corpo: o que se publica é a classificação
  vigente na coleta (declarado em `income_classification.note`).
- Cobertura do desemprego: **172/179**; 7 em `no_data` (CAF, ERI, OMN, PRK, SAH,
  TKM, XKX) — sem interpolação. SAH e VEN sem classificação de renda (`INX`).

## D-SERV — participação de serviços no consumo (ICP 2021)

- `build_service_consumption.py` → `data/definitions/economy/service_consumption_shares.json`.
  Substitui **como dado** o proxy do R6b (`kServicesShareLic/Lmc/Umc/Hic` =
  0,30/0,40/0,50/0,60 em `sim_constants.h`). O código de consumo continua no
  proxy até uma leva futura do R6b re-caracterizá-lo.
- **Fonte**: World Bank, International Comparison Program (ICP) 2021, DataBank
  (referência 2021; publicado em maio/2024), medida
  `Expenditure, PPP-based (US$, billions)`, relatório `ICP-2021-Cycle`
  (`id 3a11040d`). Cada share é a razão entre duas despesas PPP da **mesma
  tabela/ano**; a lista de países da API do Banco Mundial entra só para
  `nome → ISO3`. O JSON pina `bytes` + `sha256` dos dois arquivos.
- **Cesta (COICOP/ICP)**: 07.3 serviços de transporte (1107300), 08 comunicação
  (1108000), 09 recreação/cultura (9110000), 10 educação (9120000),
  11 restaurantes/hotéis (1111000), 06 saúde (9080000), 12 serviços diversos
  (9140000). **Fora**: 01 alimentos, 02 álcool/tabaco, 03 vestuário, 04 moradia/
  utilidades (9060000; já modelada à parte), 05 mobiliário, 07.1 veículos,
  13 compras líquidas no exterior — são bens ou ajustes, não serviços.
- **Duas leituras declaradas** (o ICP 2021 público só expõe saúde, educação,
  recreação e serviços diversos como rubricas *actual* = famílias + governo):
  - `share_total` = as 7 rubricas / AIC (`9020000`), derivada das despesas PPP
    (inclui provisão pública nas 4 rubricas *actual*);
  - `share_total_household_hfce` = só as 3 rubricas publicadas só para as
    famílias / HFCE (`9100000`) — **piso**, pois a parte privada das outras 4
    não está no release público e não é inventada.
  - `share_discretionary_household_strict` e `share_discretionary_actual_upper`
    usam o denominador conceitual do proxy (`9260000 − 1101000`: consumo das
    famílias sem moradia e sem alimentos). O teto pode passar de 1,0.
- **Cobertura**: **161/179**; 18 em `coverage.no_data` — 16 economias ausentes
  do ICP 2021 (AFG, BHS, BRB, CUB, ERI, HTI, IRN, LBY, MMR, PNG, PRK, SLB, TKM,
  TLS, VEN, YEM), SAH (ESH não é economia ICP) e XKX (linha inconsistente no
  export). Nenhuma é preenchida por média regional.
- **Proxy × real por grupo de renda** (mediana; `share_total` no AIC):

  | grupo | n | proxy R6b | mediana real | Δ (real−proxy) | piso só-famílias/HFCE | banda discricionária (piso/teto) |
  | --- | --- | --- | --- | --- | --- | --- |
  | LIC | 25 | 0,30 | 0,375 | +0,075 | 0,088 | 0,153 / 0,840 |
  | LMC | 41 | 0,40 | 0,508 | +0,108 | 0,117 | 0,197 / 1,047 |
  | UMC | 43 | 0,50 | 0,565 | +0,065 | 0,119 | 0,194 / 1,155 |
  | HIC | 52 | 0,60 | 0,604 | +0,004 | 0,107 | 0,162 / 1,216 |

  Leitura: o proxy está **0,4–10,8 p.p. abaixo** da leitura real de 7 rubricas
  no AIC (quase exato em HIC) e dentro da banda `[piso, teto]` em todos os
  grupos. O piso so-famílias é muito menor porque 4 das 7 rubricas só existem
  como *actual* no ICP público.
- **Download manual** (fallback se o DataBank recusar o export): abra
  `https://databank.worldbank.org/embed/ICP-2021-Cycle/id/3a11040d?inf=n`,
  escolha Classification = *Expenditure, PPP-based (US$, billions)*, Time =
  *2021*, Download → Excel, salve como
  `G:\opengs_tmp\r6\sevcons\ICP2021_expenditure_ppp_usd_bn_2021.xls`. O builder
  confere o SHA-256 e aborta se o arquivo mudar.
- Cache padrão: `G:\opengs_tmp\r6\sevcons` (respeita `OPENGS_TMP`); aceita
  `--cache DIR` e `--check`.



