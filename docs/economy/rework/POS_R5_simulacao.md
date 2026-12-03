# Pós-R5 — mapa da simulação (aprovado pelo dono)

> Documento de direção. **Não** é promessa de escopo nem autorização para
> inventar número: cada fase abaixo é uma frente com gate próprio, flag e prova
> de round-trip. O que está aqui é a ORDEM acordada e o porquê.

## Filosofia

**Dado real = dia 0. A simulação sustenta daí em diante.**

- Todo estado inicial continua vindo de dado versionado e citado (ILOSTAT,
  World Bank, WUP, WPP, PIB PPP etc.); nenhum número de simulação substitui
  dado observado no dia 0.
- A simulação não pode "recalcular do zero todo dia" o que o dado já disse.
  Ela evolui a partir do estado real com regras declaradas (margens, pêndulos,
  envelopes) e o save carrega a memória exata (round-trip bit-exato).
- Onde não há dado, o estado é **vazio honesto** (`no_data`), nunca um default
  apresentado como observação.
- Toda fase nova entra atrás de flag (`rework.*`), com o caminho OFF
  byte-identico ao anterior até o flip; qualquer estado novo vai ao save como
  bloco aditivo e precisa de prova `N = K + (N−K)` com ON.

## Fases (ordem aprovada)

| # | Fase | O que substitui / entrega | Por que nesta ordem |
|---|---|---|---|
| **a** | **Trabalho real** | Serviços por **demanda** (gasto Maslow) + **informalidade endógena** + **subemprego D4**; substitui a identidade residual `service_jobs ≈ (1 − natural_unemployment) × (força − plantas)` de `sim_core.cpp:1541-1560`. | O R5d já tem emprego persistente e métrica ILO; sem trabalho real, o setor de serviços continua sendo um resíduo contábil, e nem informalidade nem subemprego têm canal de demanda. É a base das fases seguintes (renda → investimento). |
| **b** | **Investimento endógeno** | Envelopes **mensais** → **capex por margem persistente**, com **depreciação e saída** de plantas. | Só faz sentido depois que a renda/emprego (a) definem a margem e a demanda; antes disso o investimento seria uma constante inventada. |
| **c** | **Demografia viva (junto ao R5g)** | Modificadores de **TFR/mortalidade ON** como parte do R5g (fecundidade e saúde reagem ao estado). | O R5c deixou TFR/mortalidade como medição/estrutura; ligar os modificadores exige a economia real de (a)+(b) para não gerar feedback circular sem lastro. |
| **d** | **Migração 2.0** | Diferencial de **salário × vaga** entre cidades/nações; **WUP só como calibração** (não como regra diária). | A migração atual é estrutural (WUP/êxodo); com trabalho real e investimento endógeno, o sinal salário-vaga passa a existir e pode substituir a âncora demográfica. |
| **e** | **R8 — comércio/política** | Como já previsto no plano do R8. | Depende de preços, renda e investimento endógenos estáveis; é a última camada. |

### (a) Trabalho real — detalhes

- **Serviços por demanda:** as vagas de serviço deixam de ser o resíduo
  `força − plantas` e passam a responder ao **gasto das famílias** (cestas
  Maslow por nível/quintil), com preço, produtividade e liquidez do setor.
- **Informalidade endógena:** a fração informal deixa de ser só o seed B7 +
  formalização mensal; passa a reagir ao custo de formalização, à demanda e ao
  desemprego (canal já esboçado em `informality.cpp`), mantendo a identidade
  ILO de medição do R5d.
- **Subemprego D4:** trabalhadores aceitam vaga abaixo da qualificação; o
  excedente vira subemprego declarado (não desemprego), com métrica publicada.
  A cascata de slots do `labor_day` já tem a mecânica; falta o estado e a
  publicação.
- **Substitui:** `sim_core.cpp:1541-1560` (alvo residual de `service_jobs`).
  O caminho OFF continua exatamente o de hoje.

### (b) Investimento endógeno — detalhes

- Envelopes **mensais** (poupança/lucro retido) viram **capex** por **margem
  persistente** (EMA), não pelo lucro de um dia.
- **Depreciação** e **saída** de plantas (falência/fechamento) fecham o ciclo
  de capital; nenhum dinheiro é criado.
- Estado novo (margem persistente, fila de capex, depreciação acumulada) entra
  no save como bloco aditivo sob a flag.

### (c) Demografia viva (R5g)

- TFR e mortalidade passam a ter **modificadores ON** (renda, saúde,
  escolaridade, food security), preservando o D6 (WPP) como estrutura e o
  `no_data` onde não há observação.
- Roda junto ao R5g; não antecipar antes de (a)+(b) para não realimentar
  demografia com uma economia ainda residual.

### (d) Migração 2.0

- Fluxo por **diferencial de salário e vaga** (e custo de moradia), com
  fricções declaradas.
- **WUP permanece só como calibração** de nível/estrutura, não como regra
  diária; a simulação passa a sustentar a trajetória a partir do dia 0.
- O estado de migração já existente (coortes por faixa/estrato, poupança que
  acompanha) é a base; o round-trip bit-exato continua obrigatório.
- **Muleta declarada (R5f):** a migração por trajetória ΔWUP implementada no
  R5f **não é** a Migração 2.0. Ela é uma muleta explícita — dado observado
  (WUP2025) emprestando a direção enquanto o diferencial salário × vaga ainda
  não existe (fases (a)+(b)). O alvo é a **variação** da série sobre a fração
  urbana do próprio mundo, nunca o nível do WUP; a flag `people.migration`
  continua OFF no jogo. Quando (a)+(b) estiverem estáveis, a Migração 2.0
  substitui a muleta e o WUP volta a ser **apenas calibração**; não estender
  a trajetória como desenho final nem transformar `urban_trajectory_wup.json`
  em regra diária permanente.

## Registro de dados — semente de informalidade

- A semente B7 usa `data/definitions/economy/informality.json`
  (ILOSTAT `EMP_NIFL_RT`, janela 2022–2024). Quem não tem linha cai na âncora
  de renda (`sector_anchor_values().informal`) — no laboratório (índice de
  renda 1,0) isso dá **29,3%**.
- **Pendência de cobertura:** EUA, JPN, KOR e CHN estão em `missing` e hoje
  caem nesse default de 29,3%, o que é um viés grande para HIC/CHN. Próximo
  passo de dados: buscar cobertura ILOSTAT melhor (série harmonizada ICLS-13
  em anos anteriores, ou fonte nacional citada) e atualizar
  `informality.json` pelo pipeline do Gerente de Dados — sem estimar número à
  mão e sem sobrescrever a âncora de `sector_employment.json`.
- Enquanto o dado não chega, o valor continua declarado como default (não
  como observação), e a calibração do R5d já contempla o viés (§4 do R5.md).

## Guarda-corpos para todas as fases

1. **Flag + OFF byte-identico** ao commit anterior até o flip.
2. **Estado novo no save como bloco aditivo**; save antigo carrega pelos
   defaults/migração documentados; nenhuma reprojeção no load (padrão R5a).
3. **Prova de round-trip** `N = K + (N−K)` (e `K+1`) bit-exata com ON, e save
   OFF igual ao anterior.
4. **Suíte C++ completa** verde + testes headless de contrato.
5. **Dado primeiro:** qualquer número observado entra com fonte e data; o que
   não existe vira `no_data`/vazio honesto.
