# Rascunhos Econômicos — referências econômicas do OpenGS

**Canal:** Rascunhos Econômicos (`@RascunhosEconomicos`), apresentador **Léo** — divulgação científica de economia, com teoria ortodoxa e heterodoxa aplicada a temas do debate público.

**Papel no projeto:** consultor econômico de referência do OpenGS. As teses abaixo são a lente teórica usada para escolher e calibrar mecanismos da economia do jogo. Elas **não** são especificação de gameplay e **não** são fonte de número: os números do jogo vêm de `data/definitions/economy/` e das fontes declaradas em `data/definitions/economy/_sources.json`.

**Vídeos:** sete, todos de **2026**. As **transcrições completas** ficam em `docs/economy/referencias/transcricoes/` (um `.txt` por vídeo); `rascunhos_seed.md`, na mesma pasta, é o resumo inicial da coordenação. Os vídeos 1, 2 e 3 não têm transcrição em arquivo — o resumo deles é o do seed.

**Como ler cada seção:**

- **Tese** — argumento central do vídeo, com os números, mecanismos e autores citados.
- **O que o jogo já tem** — sistemas existentes que já refletem (ou contradizem) a tese, com o arquivo onde conferir. Onde aparece **a confirmar**, a verificação não foi concluída dentro do orçamento de busca: não inventar nem completar por analogia.
- **Mecânica candidata** — o que poderia virar mecânica, sempre com custo/risco. Candidata não é compromisso de implementação.

**Convenções:** todo número citado é o do vídeo, não calibração do jogo. Nomes próprios que a transcrição automática grafou de forma duvidosa aparecem com a grafia provável entre parênteses e a marca "grafia da transcrição"; quando nem a forma provável é segura, o nome não é usado.

---

## 1. MMT e FTPL (id `peO9HfVL2yQ`, ~28 min, mar/2026) — resumo da coordenação, sem transcrição em arquivo

### Tese

- **FTPL (teoria fiscal do nível de preços; Sims/Cochrane):** a dívida pública é precificada pelas expectativas de superávits futuros. Sem eles, os agentes esperam pagamento via inflação e **remarcam preços já** — inflação por canal fiscal, antes de qualquer emissão monetária.
- **Capacidade de absorção (BIS/FMI):** instituições **não bancárias** são hoje as maiores compradoras de dívida pública e **não** têm acesso ao balanço do banco central. Isso é uma restrição real de caixa ao financiamento do Tesouro, não uma questão de vontade política.
- **"Superávit privado precede déficit público":** a ordem causal importa — o setor privado decide poupar/endividar antes de o governo absorver.
- Implicação de desenho: dívida sem comprador não bancário não é dívida; é moeda ou é promessa.

### O que o jogo já tem

- **Banco com restrição de capital que recusa crédito** — `docs/economy/wholesale_payer.md:1160`: de 559 recusas de empréstimo de capacidade, **457 (81,8%)** no motivo `banco`; `capital_ratio` 10,38% contra `capital_target` maior. A simulação **já demonstrou** a tese de capacidade de absorção.
- **Financiamento do Tesouro com tetos declarados** — `data/definitions/economy/rework.json` (`rescue_with_debt`, teto de **1% do M0/dia** na moeda com banco central; fundo de capitalização com `max_pct_gdp` 0,25% e `public_month_frac` 10%); `data/definitions/economy/bank_crisis.json` (`treasury_debt_rescue` **false** por default: a dívida pública só existe com comprador não-BC ou por decisão de política).
- **Guardião de conservação** — identidade de balanço em `docs/economy/C1_balance_sheet.md`.

### Mecânica candidata

- **Expectativa de inflação por confiança fiscal**: prêmio de risco sobre títulos soberanos em função do histórico de superávits, não do estoque atual. Custo: precisa de camada de política fiscal e de uma série de expectativas que hoje não existe. Risco: virar número mágico sem fonte.
- **Comprador de dívida com restrição de balanço** (fundo/seguradora sem acesso ao BC) — derivado direto da tese 2. Mais barato que a anterior, porque o banco já tem a restrição modelada.

---

## 2. Focus e juros (id `v-fD0imvqJk`, ~17 min, nov/2026) — resumo da coordenação, sem transcrição em arquivo

### Tese

- **Pessoa/Fongaro, 25 anos de dados:** o mercado (boletim Focus) **subestima** a inflação em **86,7%** das acelerações (erro médio **1,34 p.p.** em 6 meses; **2,61 p.p.** em 12 meses) e superestima só **0,39 p.p.** nas desinflações.
- Logo, a narrativa de "Focus manipulado para manter juros altos" é falsa: o erro é **assimétrico na direção da subestimação**, e o Copom tem projeção própria, distinta do mercado.
- Implicação: expectativa de mercado é um **dado**, não um decreto; e ela erra de forma sistemática.

### O que o jogo já tem

- **Regra de política monetária com inflação corrente** — `data/definitions/economy/monetary_policy.json`: `target_inflation` 0,015, `neutral_rate` 0,025, `taylor_inflation_weight` 1,5, `taylor_gap_weight` 0,5, passo máximo 0,25% ao dia. São **defaults declarados**, não dado observado; o arquivo declara explicitamente que não há fonte de meta de inflação nem de independência para as 179 nações (`bank_independence = no_data` na C2a).
- **Não há expectativas**: busca por "expectativa de inflação" em `docs/economy/*.md` não retorna nada; preços são spot. O jogo **não tem** nada equivalente ao Focus nem projeção própria de BC.
- **Honestidade de dado já é regra** — o mesmo `monetary_policy.json` registra a ausência de fonte em vez de preencher.

### Mecânica candidata

- **Expectativa adaptativa simples por nação** (média móvel da inflação observada) antes de qualquer versão racional: barato, dá inércia inflacionária e faz a regra de Taylor reagir a expectativa em vez de só ao spot.
- **Erro sistemático de previsão** (viés de subestimação em acelerações) como parâmetro do "mercado" simulado: só faz sentido se existir um ator mercado com previsão publicada — custo alto; provavelmente depois.

---

## 3. Bretton Woods (id `PhQypgwdGMs`, ~24 min, nov/2026) — resumo da coordenação, sem transcrição em arquivo

### Tese

- **Mecânica do arranjo:** dólar conversível a **US$ 35/onça** de ouro; os EUA recebiam a liquidez internacional em ouro e o resto do mundo podia manter reservas em dólar; **trindade impossível** e **controles de capital** como peças do sistema.
- **Crescimento pós-guerra é catch-up (Eichengreen), não mérito do arranjo monetário.**
- **"Era do capital produtivo" é mito:** repressão financeira com **juros reais negativos em metade de 1945–80** (Reinhart & Sbrancia: liquidação de dívida via inflação).
- **Eurodólar e dilema de Triffin** dentro do próprio arranjo; **Nixon 1971 = calote**; o colapso foi **interno e anterior** ao choque do petróleo.

### O que o jogo já tem

- **Câmbio por par e moedas nacionais** — `data/definitions/economy/currencies.json` (unidade-âncora interna **XGS**, taxa derivada de PIB PPP por nação, `source: derived:gdp_ppp`, sem regime declarado) e `docs/economy/C2c_real_fx.md` (regimes fixo/banda/flutuante, âncoras: USD 58, EUR 10, ZAR 3, INR 2, SGD 1; 7 moedas travadas).
- **Ouro como ativo, sem o par de 1944** — `docs/economy/C2b2_fx_gold.md:83-84`: o par histórico **USD 35/onça não é usado**, porque o nível de preço do jogo não é o dólar de 1944.
- **Tesouro e banco por nação** — `docs/economy/C1_balance_sheet.md`, `docs/economy/C2_central_bank.md`.
- **Repressão financeira / teto de juros doméstico:** **a confirmar** (não encontrado nos docs consultados).

### Mecânica candidata

- **Regimes cambiais como política com custo em reservas** — já existe o regime (`C2c`); falta o custo explícito de defender a âncora. Barato e verificável.
- **Repressão financeira como ferramenta de redução de dívida** (teto administrativo de juros + inflação): médio prazo; precisa da dívida com prazo e indexação (ver item 4).

---

## 4. Déficit e juros — metodologia (id `Nrsbv7IHmp8`, ~38 min, dez/2026) — transcrição em `transcricoes/deficit_juros_Nrsbv7IHmp8.txt`

### Tese

Base do seed: teoria precede econometria; há dois mecanismos (déficit → risco → prêmio; déficit → expectativa de inflação → resposta monetária); o gráfico viral é desmontado (taxa de política vs custo médio de financiamento; primário vs nominal; Brasil incomparável; Alemanha na UEM; Rússia sancionada; Argentina com índice quebrado); equação dinâmica `dD = (r-g)·D - S`; variáveis omitidas; um ano não testa hipótese de longo prazo.

Pontos concretos acrescentados pela transcrição:

- **A pergunta certa é micro, não agregada:** "quem financia o Estado exige mais quando a condição fiscal piora?" — e ela é **assimétrica**: a piora pode elevar o prêmio e a melhora pode **não** reduzi-lo (rigidez de contratos e de remuneração do capital).
- **Dois canais, mais um no Brasil:** (i) deterioração fiscal → percepção de risco → prêmio exigido; (ii) deterioração fiscal → expectativa de inflação → resposta do BC. No Brasil o segundo canal é **retroalimentado**: ~**48% da dívida mobiliária em dez/2025** está indexada a taxa flutuante (predominantemente Selic), então juro de política vira custo da dívida. No mesmo 2025, Selic média ≈ **14,3%** contra custo médio da dívida ≈ **12%** — prova de que taxa de política ≠ taxa de financiamento.
- **Primário vs nominal esconde a necessidade de financiamento:** país A com primário −4% do PIB e juro líquido 1% termina em **−5% nominal**; país B com primário −1% e juro líquido 7% termina em **−8% nominal**. Usar só o primário faz o B parecer mais virtuoso; é endogeneidade e variável omitida ("sorvete e tubarão").
- **Três países distorcem o gráfico:** **Alemanha** (política monetária do BCE, dívida alemã como base e prêmio dos outros), **Rússia** (economia de guerra, sancionada, sem risco país de mercado: OFZ comprados por bancos estatais — VTB, "Nordes Bank" — com liquidez no BC, senhoriagem indireta) e **Argentina** (índice de preços com ponderação de consumo de 2004/05, programa com o FMI, bimonetarismo).
- **Equação da dívida com exemplo numérico:** estoque de 30% vs 100% do PIB, `r` real 5%, crescimento zero, superávit primário 2% → a dívida sobe **3,5 p.p.** vs **7 p.p.** do PIB com o **mesmo** resultado primário.
- **Variáveis omitidas e método:** quem plotou usou taxa de política, resultado primário e dados do FMI sem harmonização; a crítica do artigo do Nobel de 2018 (grafado "Paul Homer" na transcrição; **Paul Romer**, "The Trouble with Macroeconomics") é exatamente contra isso — não contra a teoria. Referência brasileira citada: **Blanchard (2002/2004)** sobre o Brasil de 2002.
- **Instituições são o que muda devagar:** para mexer na trajetória de juros, reforma previdenciária, tributária e micro; entregar superávit é o instrumento rápido. No Brasil, "o Estado não cabe no orçamento" e a produtividade está estacionada — financiamento só via dívida e impostos.

### O que o jogo já tem

- **Dívida soberana explícita** — `docs/economy/C1_balance_sheet.md:47-48`: `gov_bonds` por nação no passivo do governo; comprar título cria M0 e reduz dívida.
- **Identidade e teto de emissão** — `docs/economy/C2b1_monetary_policy.md`: `dívida pública - (M0 - títulos do BC) = 0`; teto de **1% do M0/dia**.
- **Resgate bancário via dívida** — `docs/economy/C6_bank_crisis.md:141` (dívida carregada pelo BC da moeda ou pelo exterior em `external_bonds`) e `data/definitions/economy/bank_crisis.json` (`treasury_debt_rescue=false` por default).
- **Sem indexação nem prazo relevante:** busca por indexação/prazo da dívida em `docs/economy` não encontrou modelagem de duration ou de título pós-fixado — **a confirmar** se existe em `C2b1`/`C3`.
- **Sem prêmio de risco soberano por histórico fiscal**: a taxa é a de política (`monetary_policy.json`); risco país **não** existe no modelo.

### Mecânica candidata

- **Juro da dívida da nação função de `(r-g)` e do histórico fiscal**, separado da taxa de política — é a tradução direta de `dD = (r-g)·D - S` e o único caminho honesto para o canal (i).
- **Custo médio vs custo marginal:** manter um `debt_service_rate` (custo médio do estoque) distinto da taxa de política evita o erro que o vídeo aponta; serve também de gate de sanidade.
- **Custo:** exige prazo/indexação da dívida, que hoje não existe; sem isso, a mecânica anterior vira ficção. Risco: acoplamento com tetos da C2b1 e com o resgate da C6.

---

## 5. China e renda média (id `fYyf5dH4Enw`, ~43 min, dez/2026) — transcrição em `transcricoes/china_fYyf5dH4Enw.txt`

### Tese

Base do seed: China = "Brasil do milagre"; PIB pc PPP 31,8 mil vs Brasil 24,6 mil vs EUA ~90 mil; catch-up (Solow) vs destruição criativa (Schumpeter/Aghion-Howitt); patentes 71% do mundo mas só 3,5% orientadas ao exterior; Acemoglu (distance to frontier) — instituições de crescimento ≠ instituições de fronteira; hukou administra a desigualdade; consumo 40% do PIB = armadilha; credora líquida ≠ Brasil devedor.

Pontos concretos acrescentados pela transcrição:

- **Classificação é institucional, não retórica:** FMI, Banco Mundial e a própria China classificam o país como **renda média alta / em desenvolvimento** (mesma faixa do Brasil); em **set/2025** a China abriu mão de **novos** tratamentos especiais diferenciados na OMC, mas manteve o status e os direitos adquiridos — há interesse diplomático nos dois sentidos.
- **Escala distorce leitura:** 1.400 milhões de habitantes, ~1/7 da economia terrestre; **reservas de 3,36 tri de dólares** no fim de 2025 (Brasil ~0,3 tri) equivalem a ~480 bi quando divididas por 7 — "fora da média, mas não tão distante"; +1.000 por habitante na produção anual = **+1,4 tri** no PIB mundial.
- **Solow (1956) e difusão (Barro & Sala-i-Martin, 1997):** com pouco capital por trabalhador, os ganhos de acumular são enormes e decrescentes; copiar tecnologia custa menos que criá-la — é por isso que é mais fácil sair da pobreza do que sair da renda média.
- **O Brasil do milagre como espelho:** PTF brasileira cresceu **acima da fronteira mundial entre 1967 e 1976** (Gomes, Pessoa & Veloso, "Evolução da produtividade total dos fatores"); Embraer nasce em 1969; Samuel Pessoa: o país produzia "quase tudo". A industrialização veio com capital e tecnologia estrangeiros, bancos públicos e Estado investindo em infraestrutura e insumos.
- **O que a China ainda não faz:** criar a fronteira. Carro elétrico como conhecemos = Tesla; IA como conhecemos = EUA e o complexo militar; litografia EUV = ASML (Holanda). A China aperfeiçoa e industrializa em escala, mas **não** reorganiza a atividade econômica pela destruição criativa fora de setores localizados (baterias é o caso forte).
- **Patentes: quantidade ≠ qualidade.** 71,2% das famílias de patentes do mundo em 2023 (relatório OMPI de 2026), mas só **3,5%** orientadas ao exterior (EUA ~20%, Japão ~18%) e **~97%** das patentes chinesas registradas em **um único** escritório; proteção internacional custa caro e só se paga o que vale. O estudo de 2024 "The Anatomy of Chinese Innovation" (patentes de 1985 a 2019) acha queda de relevância entre 2000 e 2010 e recuperação depois, compatível com patentes de processo/produto já dominados.
- **Desigualdade administrada:** estudo de 2014 (Banco Mundial + Centro de Pesquisa do Conselho de Estado chinês) mostra desigualdade chinesa mais próxima do **Brasil dos anos 70** que da **Coreia dos anos 80**; o **hukou** condiciona acesso a serviço público ao registro domiciliar e administra o exército de reserva — leitura kaleckiana (Kalecki, 1943, "Aspectos políticos do pleno emprego"), sem pressão salarial.
- **O gargalo é a demanda:** consumo privado ≈ **40% do PIB** e investimento ≈ outros 40%; com a infraestrutura construída e o déficit habitacional resolvido, o retorno marginal do investimento cai; já há **deflação industrial** e limite político de absorção pelo resto do mundo. Sair disso exige mudar estrutura distributiva, previdência e saúde (o "relatório Beveridge" 70 anos depois) — e o sistema tributário é a bomba-relógio que ninguém cita. Some-se a demografia.
- **Nem quebra nem ultrapassagem:** a China tem recursos, capacidade tecnológica e produtiva; a aposta do vídeo é **armadilha da renda média** (Banco Mundial inclui Brasil e China entre os que precisam concluir a transição), com renda pc convergindo para algo como o Japão, não para superar os EUA.

### O que o jogo já tem

- **Produção e produtividade por prédio/setor** — `data/definitions/economy/services.json` (F8), `data/definitions/economy/goods_production_2026.json`, `data/definitions/economy/sector_employment_2026.json`; cadeia produtiva em `docs/economy/production_chains_data.md`.
- **Comércio exterior e balanço de pagamentos por nação e moeda** — `docs/economy/rework/R3.md` (contas CA/KA, `settlement_n` de soma zero, save v45).
- **Grupos empresariais e balanço consolidado** — `docs/economy/C3_group_balance.md`.
- **Semicondutores como setor modelado** — `docs/economy/G1_semiconductors.md` (útil porque é exatamente o gargalo que o vídeo aponta: produzir eletrônico ≠ produzir a máquina de litografia).
- **Inovação, patentes e distância à fronteira:** **a confirmar** — não há modelo de inovação/patente encontrado nos docs consultados; a produtividade cresce por capital e operação, não por P&D.

### Mecânica candidata

- **Catch-up de produtividade por distância à fronteira:** nações longe da fronteira ganham mais produtividade por unidade de capital novo (rendimento decrescente do investimento). Barato, encaixa no que já existe de produtividade por setor; risco: precisa de uma "fronteira" declarada — dado que o jogo não tem, teria de ser parâmetro de balanceamento, não número observado.
- **Transição consumo/investimento como política:** participação do consumo na demanda como alvo com custo político (salário real × margem). Caro — mexe em salário, margem e investimento endógeno ao mesmo tempo.
- **Patentes/P&D:** não recomendado agora; sem fonte de dados, viraria número inventado.

---

## 6. Industrialização e serviços (id `y2STLrVMi-4`, ~29 min, ago/2026) — transcrição em `transcricoes/industrializacao_y2STLrVMi-4.txt`

### Tese

Base do seed: caso Armênia (serviços de alto valor agregado como via; PIB pc PPP ultrapassou o Brasil; reexportações pós-sanções + ~50 mil profissionais russos qualificados); a questão certa não é indústria vs serviços, mas **baixa vs alta produtividade**; Apple = serviços com fábricas terceirizadas; polos exportadores de serviços; List/CEPAL vs visão de bem-estar.

Pontos concretos acrescentados pela transcrição:

- **Números do caso:** Armênia com **21.153** de PIB pc PPP em 2025 (Banco Mundial, preços constantes de 2021) contra **20.025** do Brasil — **+5,6%**, com Gini menor; ~3 milhões de habitantes, **sem litoral**, fronteira fechada com dois vizinhos e comércio terrestre só pela Geórgia e pelo Irã. O Brasil está **abaixo** da média mundial de PIB pc PPP; a Armênia, um pouco acima.
- **Choque 1 — reexportação:** a Armênia está na União Econômica Euroasiática; com as sanções, mercadorias que não podiam ir direto à Rússia passavam por ela com margem (~10% no exemplo do vídeo) — PIB sobe contabilmente **e** circula renda. Já perde força: a Rússia acha outros fornecedores, a logística é péssima e EUA/Europa apertam o cerco financeiro.
- **Choque 2 — capital humano importado:** dezenas de milhares de russos (números citados: centena de milhar de chegadas, ~**50 mil** qualificados que ficaram) — programadores, engenheiros, financistas, que **continuaram exportando serviços** por internet para clientes nos EUA, Europa e Japão. Efeito: exportação de serviços de **5,65 bi** contra importação de **3,8 bi** (superávit **1,85 bi** de dólares); o dram apreciou de ~**550/USD (2022)** para ~**360/USD**. "Como receber uma nova Petrobras sem investimento em capital físico."
- **Custo do choque:** inflação por efeito renda (custo de vida dobrou), **desemprego ~13%**, informalidade alta; entre 2008 e 2024 o setor privado criou ~**181 mil** empregos, mas só **9 mil** para quem não tem ensino superior — o transbordamento é parcial.
- **Crédito ao desenvolvimentismo:** para **List** o agente econômico é o Estado e o objetivo são as forças produtivas nacionais; para a **CEPAL**, a divisão centro-periferia, a heterogeneidade estrutural e a deterioração dos termos de troca. "Vender montanhas de minério para importar TVs" é diagnóstico real.
- **Mas a pergunta que o vídeo faz é outra:** "por que desejamos desenvolvimento?" Se a resposta é bem-estar material (PIB pc PPP, Gini, IDH, salário, moradia), então **complexidade industrial não é fim**, é meio — e pode custar bem-estar no curto prazo.
- **O argumento da Apple:** a produção física é terceirizada; o valor fica em pesquisa, engenharia, design, chips, marketing, propriedade intelectual e coordenação de cadeia. Sem fábrica não há iPhone, mas possuir a fábrica não é controlar a parte valiosa. "Serviços" é categoria heterogênea: entregador, programador, cirurgião e gestor de fundos no mesmo balde.
- **Escala não é desculpa:** 3 milhões de habitantes é metade do Rio de Janeiro; a política não precisa transformar o território inteiro de uma vez — um polo exportador de serviços em região de indicador baixo já produz convergência, e quem fez um faz outro.
- **Volatilidade comparada:** capital externo que abre fábrica e sai em choque geopolítico deixa capacidade ociosa; pessoas que criaram família e empresa no país são um ativo mais pegajoso.

### O que o jogo já tem

- **Serviços como setores simulados** — `data/definitions/economy/services.json`: 20 setores (varejo, atacado, alimentação, hospedagem/turismo, logística, transporte, saúde, educação, financeiro etc.) com demanda, insumos, preço-âncora e `employment_note` (postos por unidade). Estrutura é **estimativa declarada**, não dado observado.
- **Exportação de serviços ao "fantasma" (resto do mundo)** — `gdextension/src/sim/services.cpp:45-88`: a única saída global é a exportação de divisas; com R3 ligado, o serviço exportado entra como **crédito de serviços** na conta corrente e alimenta `cities[*].service_export_revenue` (`docs/economy/money_int64.md`). Ou seja: **a mecânica central da tese já existe embrionária**.
- **Migração** — `docs/economy/B4_migration.md`: modela **êxodo rural e cidade-cidade na mesma nação**; migração **internacional** de qualificados: **a confirmar** (não encontrada).
- **Produtividade por setor/serviço diferenciada por qualificação:** **a confirmar** — existe mix de educação por setor em `services.json`; não foi verificado se isso se traduz em produtividade distinta.

### Mecânica candidata

- **Serviços exportáveis de alta produtividade:** já há export ao fantasma; falta diferenciar o setor exportável (software/financeiro) do doméstico (varejo) e deixar o polo depender de qualificação local. Barato e verificável — o tubo existe.
- **Migração qualificada como choque positivo:** chegada de trabalhador de produtividade acima da média, com pressão de aluguel/inflação e transbordamento parcial para baixa qualificação (o caso Armênia tem os dois lados medidos). Custo: acopla B4, mercado de trabalho e habitação; risco de virar "botão de imigração" sem custo político.
- **Evitar:** reclassificar todo serviço como alta produtividade — a tese é justamente contra isso.

---

## 7. Dólar insubstituível (id `C_KabqbO6WY`, ~37 min, fev/2026) — transcrição em `transcricoes/dolar_C_KabqbO6WY.txt`

### Tese

**O dólar é insubstituível como moeda global, e o que o sustenta hoje não é decreto nem força: é a necessidade dos agentes — microfundamentação.** Nenhuma moeda, commodity metálica ou criptomoeda o substitui sem que se substitua a ordem econômica internacional inteira. O argumento, na ordem do vídeo:

- **Origem:** o dólar já era unidade de conta em prata no comércio do Atlântico Norte desde as grandes navegações (o dólar espanhol e a unidade de prata da região do Sacro Império) — muito antes de ser moeda americana. Em **Bretton Woods (1944)** vira a moeda global: uma quantidade fixa de dólares por onça de ouro, e os EUA se comprometem a entregar ouro pela liquidez internacional, para que os outros países não precisem manter reserva metálica. A consolidação também teve **pressão política** — acordos com produtores de insumo (o exemplo citado é a Arábia Saudita) para que o dólar fosse sempre aceito nessas compras.
- **Curso forçado existe, mas só dentro do Estado.** O plano de trocar o real por uma moeda nova ("tupi") funciona porque o BC decide que as reservas bancárias são na moeda nova, os impostos são nela, os contratos e salários são nela: quem se recusa a receber não recebe pagamento. **Mas o curso forçado precisa de aceitabilidade como pano de fundo**: a loja de máquinas, o locador e o empregado têm de aceitar, senão a produção não fecha. É o caso **bimonetário argentino**: o aluguel é **calculado** em dólar (1% do valor do imóvel), **pago** em pesos pela taxa do dia — quando se pode pagar em dólar, a taxa de câmbio deixa de importar.
- **Aceitabilidade = expectativa racional de continuar produzindo.** Um ofertante só aceita aquela moeda se souber que com ela paga salários, aluguel, insumos e máquinas. "Se eu vendo pastel, preciso comprar óleo e carne."
- **Unidade de conta do capital.** A controvérsia de Cambridge (circularidade: para saber o lucro preciso do preço do produto e do custo do capital, e o custo do capital depende do preço do produto) mostra que **a unidade de conta é pré-requisito do cálculo do investimento**. O dólar é essa unidade **mesmo no Brasil**: para abrir a fábrica de camisetas ou o "novo Gurgel", o empresário referencia o preço e o custo do concorrente importado, e o capital fixo tem preço em dólar porque o capital financeiro tem preço em dólar.
- **Capital financeiro é precificado em dólar.** Dívida interna em moeda local convive com a referência de 4% do título americano: ninguém compra dívida a 15% sem contar o **risco cambial** — no exemplo do vídeo, 10% de juro em real some quando o dólar vai de 5,00 para 5,50. É por isso que carry trade, debênture em dólar e risco país existem: o juro interno tem de cobrir o Fed, a curva privada americana e um prêmio (o Brasil pagando ~1,5 ponto acima da referência). "O custo do capital é dado em dólar, mesmo para a padaria no interior da Bahia."
- **A cadeia produtiva global é precificada em dólar.** Metrô, trens, máquinas de escavação, engenheiros e softwares de geologia, empresas de tecnologia comparadas ao benchmark americano, gasto em P&D comparado ao laboratório militar americano — nada disso se converte para outra unidade sem trocar o sistema de preços.
- **Dilema de Triffin, incontornável.** Para o mundo usar a moeda, o emissor precisa **fornecer** a moeda; para fornecer, precisa ter **saída maior que entrada** — déficits comerciais ou investimento direto massivo. A "moeda azul" chinesa teria de rodar déficit com Tailândia e Brasil, e aceitação 1:1 seria **promessa de dívida**, não moeda. Os EUA resolveram isso na origem comprando o ouro do mundo e distribuindo dólares (investimentos e transferências à Europa, Japão e América Latina; comissões mistas Brasil–EUA no pós-guerra) — hoje isso é impraticável na escala necessária.
- **Por que BRICS não substitui:** o acordo em renminbi existe, mas é **encaixe**: sobra saldo de um lado, falta do outro; quando o fluxo persiste, os países compram título do outro ou compram **dólar** pela taxa. Substituir o dólar exige substituir o mercado de capitais americano, o pagamento de royalties e o sistema de preços — "não se substitui sem um plano de transição", e o plano teria de importar o sistema de preços dos EUA.
- **Por que Bitcoin não substitui:** o preço do Bitcoin é **dado em dólar**; quem vende bitcoin, petróleo, carro ou avião **quer dólares**. Não é unidade de conta nem meio de pagamento final — é um ativo cotado na moeda que se quer substituir.
- **Por que ouro/prata não substituem:** também são precificados em dólar; poderiam servir de lastro, mas reintroduziriam o **sistema de preços do dólar** e trazem o problema clássico da **rigidez da base monetária** num sistema metálico (Hayek, Friedman, Fisher). No limite, o dólar voltaria a ter lastro, não o contrário.
- **Quem segura a dívida mundial é liquidez em dólar.** As dívidas públicas hoje são compradas majoritariamente por instituições **não bancárias** — fundos de pensão, seguradoras, fundos de investimento — e o dinheiro que elas põem na mesa é dólar; a liquidez global que faz hedge e segura a dívida é referenciada em dólar. (O vídeo atribui essa observação a uma palestra sobre o BIS que o canal analisou; a transcrição credita a fala a "Hernando de Soto" como presidente do BIS — **atribuição a conferir**, o BIS é presidido por Agustín Carstens e De Soto é economista peruano.)
- **Dólar mais fraco não é dólar morto.** Quando o preço relativo do dólar cai, a capacidade de compra dos países sobe e a demanda por dólar volta; quando o dólar sobe muito, os países testam alternativas. Isso é **dolarização**, não fim da dominância. Tarifas, disputas na Suprema Corte e capacidade financeira americana são "notas de rodapé" diante da estrutura.
- **Conclusão:** há uma demanda global por dólares — para capital físico, capital financeiro, salários e encaixes. Substituí-la exigiria um sacrifício do emissor, um plano de transição e o colapso da economia como a conhecemos. O vídeo chama de "império do dólar" esse conjunto de amarras econômicas, financeiras e políticas.

### O que o jogo já tem

- **Uma moeda de reserva declarada** — `data/definitions/economy/monetary_policy.json`: `world.standard = "fiat"` e `world.reserve_currency = "USD"`. O modelo já diz **qual** é a moeda de reserva; o que ele não faz é explicar **por que** ela é usada (o vídeo diria: porque os agentes precisam).
- **Moedas nacionais e câmbio por par** — `data/definitions/economy/currencies.json` (unidade-âncora interna **XGS**, taxa derivada de PIB PPP, `regime: null` com nota "sem fonte para regime cambial"), `docs/economy/C2c_real_fx.md` (pares, pegs, 58 nações ancoradas no USD), `docs/economy/C2b2_fx_gold.md` (ouro como ativo).
- **Balanço de pagamentos por nação e por moeda** — `docs/economy/rework/R3.md`: contas CA/KA por nação, `settlement_n` de soma zero, reservas por moeda.
- **Moeda de liquidação do comércio:** **a confirmar / não modelada.** Nos docs consultados o comércio é registrado por par bilateral e por moeda (`R3.md`), mas não há uma **moeda veicular de faturamento** explícita, nem custo de aceitabilidade de moeda estrangeira; o XGS é unidade **interna** de conta, não moeda de comércio.
- **Risco cambial como custo do capital:** **a confirmar** — não foi encontrado mecanismo que faça o juro doméstico embutir a expectativa de câmbio (que é o núcleo do argumento no vídeo).

### Mecânica candidata

- **Moeda de reserva emergente por uso, não por decreto:** a aceitabilidade cresce com o volume liquidado naquela moeda (efeito de rede) e com a profundidade do mercado de títulos do emissor; emitir a moeda global exige rodar déficit externo (Triffin). Custo: alto — mexe em comércio, BoP e dívida; risco: sem dado de faturamento por moeda, o efeito de rede vira número declarado.
- **Prêmio de risco cambial no juro doméstico:** `juro_local ≈ juro_da_reserva + prêmio + expectativa de desvalorização`, separando o que hoje é taxa de política. Mais barato e é a versão jogável do argumento; depende de expectativa de câmbio (ver item 2).
- **Recusa de moeda na conversão de regime:** quando o Estado troca a moeda, só a aceitabilidade (contratos, insumos, salários) faz a moeda nova pegar — o curso forçado sozinho não é suficiente. Boa mecânica de "custo de transição monetária"; exige que contratos e insumos estejam em moeda, o que hoje **não** está (caixas na âncora XGS).
- **Evitar por ora:** modelo de lastro em ouro (existe ouro como ativo, mas o par histórico não é usado — `C2b2`) e qualquer mecânica de "moeda dos BRICS" sem mecanismo de oferta de liquidez.

---

## Notas de uso

- **Prioridade sugerida pela dependência entre teses:** (1) expectativas adaptativas (itens 2 e 7) → (2) custo médio da dívida e prêmio por histórico fiscal (itens 1, 4 e 7) → (3) polo exportador de serviços e migração qualificada (item 6) → (4) catch-up por distância à fronteira e transição consumo/investimento (item 5) → (5) oferta de moeda de reserva e Triffin (item 7), que é o mais caro.
- **Coerência entre vídeos:** os itens 1 e 7 dizem a mesma coisa por caminhos diferentes — quem compra dívida pública é instituição não bancária com caixa em dólar; a restrição é de balanço, não de preferência. Mecânica que ignore isso vai contradizer o `wholesale_payer.md`.
- **Regra de honestidade:** candidata que não tenha fonte de dado em `data/definitions/economy/` deve entrar como **parâmetro declarado de balanceamento**, nunca como "dado observado" — o padrão já usado em `monetary_policy.json` e `rework.json`.
- **Transcrições:** os `.txt` são transcrição automática; nomes próprios e números podem estar errados. Em caso de dúvida, vale o vídeo, e o erro deve ser registrado aqui em vez de silenciado.
