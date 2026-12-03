"""Pipelines de dado do R5 (D1/D2/D3/D6).

Cada script desta pasta:
  * baixa a fonte pública citável em `G:\\opengs_tmp\\r5dados` (OPENGS_TMP);
  * pina o arquivo-fonte por SHA-256 e grava `url`, `retrieved` e `sha256`
    no cabeçalho do JSON gerado;
  * é idempotente (segunda execução com o mesmo cache produz o mesmo JSON);
  * nunca interpola: nação sem dado entra em `no_data`, não no corpo do arquivo.

Ordem sugerida (cada script é independente):

    python tools/data_pipeline/build_education_attainment.py   # D1
    python tools/data_pipeline/build_mortality_weights.py      # D6
    python tools/data_pipeline/build_urban_trajectory.py       # D2
    python tools/data_pipeline/build_labor_market.py           # D3
    python tools/data_pipeline/validate_data_pipeline.py       # valida as saídas

O mapeamento ISO -> nações do jogo é único e vive em `nation_codes.py`.
"""
