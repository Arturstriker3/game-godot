# R5 — pipelines de dado (D1/D2/D3/D6)

Registro das entregas de **dado** autorizadas pelo dono em 01/12/2026
(`R5_plano.md` §0.1, decisões `R5-D4/D5/D8/D10` e §6/§7).
Branch: `rework/r5-dados` (worktree `G:/projetos/opengs-wt-r5dados`), criada a
partir de `rework/r5-pessoas` em `78ba900f`.

Código em `tools/data_pipeline/` (ver o `README.md` da pasta). Nada aqui roda
dentro do jogo; são builders Python fora do Godot.

## Resumo por dataset

| ID | Arquivo gerado | Fonte pinada | SHA-256 da fonte | Cobertura | `no_data` | Commit |
| --- | --- | --- | --- | --- | --- | --- |
| **D1** | `data/definitions/population/education_attainment.json` | Barro-Lee v2.2 `BL2013_MF_v2.2.csv` (2010) + UNESCO UIS `MYS.1T8.AG25T99` | `99046222…5cec574` (3.614.949 B) / `d91a1e5b…` (8.956 B) | **140/179** | 39 | `9c8d37c8` |
| **D6** | `data/definitions/population/mortality_by_age_2026.json` | WPP2024 mortes por idade simples 2024-2100 + população 5 faixas + indicadores | `c66a441c…` (48.452.229 B) / `a04d7d14…` (29.948.947 B) / `286ac36b…` (16.557.272 B) | **179/179** | 0 | `67b22366` |
| **D2** | `data/definitions/population/urban_trajectory_wup.json` | WUP2025 F15 (percentage urban, definição nacional), 1950-2050 | `5fdc43a9…` (872.960 B) | **179/179** | 0 | `069649a7` |
| **D3** | `data/definitions/economy/labor_market_2026.json` | ILOSTAT `UNE_DEAP_SEX_AGE_RT_A` + World Bank `CLASS.xlsx` | `6e47257d…` (30.040.250 B) / `18b4e644…` (68.154 B) | **172/179** | 7 | `adceb22a` |

SHAs completos ficam no campo `sources[].sha256` de cada JSON (e em
`tools`/cache `pins.json`). `retrieved` = `2026-12-01` em todos.

## D1 — escolaridade (Barro-Lee v2.2 + UNESCO UIS)

- Fonte: Barro & Lee (2013), v2.2, ambos os sexos, ano **2010** (último
  observado); `https://barrolee.github.io/BarroLeeDataSet/BLData/BL2013_MF_v2.2.csv`.
- `yr_sch` por faixa = média dos grupos de 5 anos ponderada pela coluna `pop`
  da própria fonte (nenhum peso inventado). Faixa 0-14 = 0 por construção.
- `share_level = [lu+lp, ls, lh]` (nível de atendimento aproximando `<8/8-12/>12`);
  a distribuição crua está em `attainment` e a regra em `share_level_rule`.
  **Não é** a distribuição de anos: não serve de gate de identidade do `edu_years`.
- Códigos WB legados `ROM`→MDA e `SER`→SRB aplicados com conferência do rótulo.
- Complemento UNESCO UIS: preenche só a média **nacional 25+** das nações sem
  Barro-Lee (`no_data[].uis_national_yr_sch_25plus`). Abrir faixas a partir de
  uma média nacional seria interpolação — não foi feito.
- `no_data` (39): AGO, ATG, AZE, BFA, BHS, BIH, BLR, BTN, DJI, DMA, ERI, ETH,
  GEO, GIN, GNB, GNQ, GRD, KNA, LBN, LCA, MDG, MKD, MNE, NGA, OMN, PRK, PSX,
  SAH, SLB, SOL, SOM, SSD, SUR, TCD, TKM, TLS, UZB, VCT, XKX.
- Diagnóstico: agregação das 7 faixas × linha 15+ publicada → mediana 0,034 ano,
  máximo 0,401 (GTM).

## D6 — mortes por faixa etária (WPP2024)

- `death_weight8[i] = (mortes_i/pop_i) / (Σmortes/Σpop)`; média ponderada por
  população = 1 (`diagnostics.weight_mean_by_population` 0,9999997…1,0000003).
- Traz o gradiente 65-74/75+ e as metades das faixas antigas — ex.: 75+ BRA 10,12,
  JPN 4,53, USA 7,15; 0-14 NGA 0,98 contra JPN 0,013.
- `e0_wpp` (LEx 2026) entra só como validação do `e0` derivado; `deaths_2026`,
  `population_2026` e `crude_death_rate_per_1000` são crus da fonte.
- Cruzamento: soma das mortes por idade × coluna `Deaths` dos indicadores →
  diferença máxima 0,009 milhar.
- SOL usa a estrutura da Somália (`proxy_parent`, confidence `low`).

## D2 — trajetória de urbanização (WUP2025, base 2026)

- `urban_share_by_year` (2026-2050) e `delta_by_year` (nível − nível de 2026).
- Validação cruzada: as 10 âncoras de `urban_share_reference.json` (World Bank
  `SP.URB.TOTL.IN.ZS`, 2025) dão **diferença 0,000 p.p.** contra o WUP 2025.
  O script reporta (tolerância 1 p.p.) e **não sobrescreve** nada.
- Sem salto anual acima de 2 p.p. em nenhuma nação.

## D3 — desemprego e renda (ILOSTAT + Banco Mundial)

- `SEX_T` + `AGE_YTHADULT_YGE15`; ano mais recente por nação (92 em 2025, 20 em
  2024, 20 entre 2001-2019 — o ano de cada uma está em `unemployment_year`).
- `no_data` (7): CAF, ERI, OMN, PRK, SAH, TKM, XKX.
- Renda: `HIC` 54, `UMC` 47, `LMC` 47, `LIC` 29, `INX` 2 (SAH, VEN), cobrindo
  as 179 em `income_group_by_nation`.

## Divergências do plano (declaradas, não silenciosas)

1. **D6**: o plano cita `WPP2024_DeathsByAge5GroupSex_Medium.csv.gz`, que **não
   existe** na publicação do WPP2024 (a revisão traz mortes por idade *simples*).
   A agregação para as 8 faixas é feita a partir de
   `WPP2024_DeathsBySingleAgeSex_Medium_2024-2100.csv.gz`. População e indicadores
   são os mesmos arquivos já pinados em `age_structure_2026.json` (SHA idêntico).
2. **D2**: não existe revisão "WUP 2024"; a vigente é a **WUP 2025** (publicada
   depois do WPP2024), e é ela que traz a série 1950-2050 com 2026 no meio.
3. **D3**: `CLASS.xlsx` não carrega "FY2026" no corpo; publica-se a classificação
   vigente na data de coleta, com a ressalva em `income_classification.note`.
4. **UNESCO UIS** entra só como média nacional (25+) para as faltantes do
   Barro-Lee, conforme a regra "sem interpolação inventada".

## Como reproduzir

```powershell
$py = "C:\Users\artur\AppData\Local\Python\pythoncore-3.14-64\python.exe"
& $py tools/data_pipeline/build_education_attainment.py
& $py tools/data_pipeline/build_mortality_weights.py
& $py tools/data_pipeline/build_urban_trajectory.py
& $py tools/data_pipeline/build_labor_market.py
& $py tools/data_pipeline/validate_data_pipeline.py
```

Downloads e temporários em `G:\opengs_tmp\r5dados` (`OPENGS_TMP`/`--cache`).
Cada builder é idempotente: a segunda execução grava o JSON byte a byte igual
(verificado por SHA antes e depois em todos os quatro).

## O que falhou

Nada. Os quatro datasets foram baixados e gerados. O único problema de fonte foi
o nome do arquivo de mortes citado no plano (item 1 acima), resolvido com o
arquivo equivalente da mesma publicação.

## GAME_STATE.md

Não foi tocado de propósito: o R5 inteiro está em `rework/r5-pessoas` e o
`GAME_STATE.md` é atualizado no fechamento (R5g), para não conflitar com o
trabalho paralelo. Este documento é a evidência de dado até lá.
