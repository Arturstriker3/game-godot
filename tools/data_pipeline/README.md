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



