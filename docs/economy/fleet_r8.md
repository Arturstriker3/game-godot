# R8 - Frota real + visual do comercio (comboios por tipo de carga) - desenho

**Estado:** R8.1 implementado atras de `rework.fleet_entities`; R8.3 etapa 1 da instrucao (aquisicao/baixa de veiculos do escopo R8.2 do doc, `rework.fleet_acquisition`) implementada com save v53; R8.3 do doc (frete ao dono, `rework.fleet_freight`) implementado como "R8.2 etapa 1" da instrucao com save v52; a secao 5 declara a implementacao real e os desvios. R8.4 (reserva diaria de capex da frota, D-155) implementado com save v54; R8.5 da instrucao (sinal de demanda de reposicao da frota, `rework.fleet_replacement_signal`, etapa 1 sem bump de save) implementado; R8.5 iteracao 3 (compra internacional de veiculos pelos pools pelo canal B2B mundial, save v55) implementada; R8.2 de capacidade real/credito segue em desenho.

**Data:** 2026-12-15 **Base:** `main` 04e0ac3e **Escopo das levas:** nucleo C++
(`gdextension/src/sim/`), `data/definitions/economy/` quando houver default
novo, status/API, manifesto de dinheiro e testes. A fase visual (R8.5) e
somente leitura no cliente Godot (status -> MultiMesh); sem UI/HUD, sem
`decisions.json`, sem i18n, sem asset visual novo nesta tarefa.

**Relacao com o resto:** fecha os itens de logistica do roadmap
(`docs/economy/rework/ROADMAP_status.md`: "R8 frota + visual"; "frota no
inventario da regiao, frete ao dono, parametros reais por modal, migracao do
save", "comboios hibridos/MultiMesh"; `R3.md` secao 13.6 e `R3_plano.md` secao 1.5
marcam o R3b como dono provisorio do frete, "provisorio ate o R8"). A ancora
atual do frete por modal e `docs/economy/freight_anchor.md`. O credito por
perfis e o modulo unico decidido em `docs/economy/seasonal_credit.md` secao 11.1
("capacidade, safra e os perfis futuros ... frota na R8"). O formato deste
documento segue `docs/economy/housing_r7.md` e `docs/economy/seasonal_credit.md`.

**Convencao deste documento:** todo numero que nao sai de arquivo de dados ou
de medicao registrada e **default de jogo declarado**, com essa marca explicita
e o ponto de calibragem nomeado. Nenhum default aqui e dado observado. O texto
e ASCII por regra de documento deste repositorio. Dinheiro so em `Money`/ticks
(porta `port_to_money`/`port_to_double`; quantiza uma vez por fluxo, move o
MESMO valor para a contraparte); nada de RNG novo no nucleo. Onde nao existe
dado (classe de carga, dono, custo de veiculo), o sistema declara a ausencia,
nunca inventa numero.

---

## 0. Leitura rapida

1. **A frota de hoje e nacional e derivada, sem dono.** `WorldState::fleets` e
   um `map<nation, Fleet>` criado em `init_fleets()` a partir de populacao e
   indice de renda (`kFleetTrucksPerCapita` etc.), com `derived = true`. Nao
   existe entidade frota, nem dono grupo/empresa, nem inventario por regiao:
   a frota e um estoque agregado da nacao (caminhoes/navios/avioes em numero).
2. **O frete ja sai do comprador e ja e receita de alguem - mas nao do dono
   da frota.** Com `external.freight_owner` ON (default do jogo desde o R3f),
   `settle_freight` credita `seller.firm_receive` (setor privado da regiao de
   ORIGEM do embarque) e registra BoP. Com OFF, o comprador credita a si mesmo.
   Em nenhum dos dois casos o dinheiro vai para quem efetivamente transportou:
   e o "dono provisorio" declarado do R3b (`R3.md` secao 13.6).
3. **O custo da frota ja e dinheiro real e sai do caixa da nacao/sede.**
   Todo dia multiplo de 30, `phase_fleet()` compra diesel, querosene, pecas e
   veiculos (`fleet_buy_core`, bens de mercado `truck`/`cargo_ship`/
   `cargo_plane`, 1 t = 1 veiculo) usando `kFleetBudgetShare` (0.10) do
   orcamento publico da cidade-sede (maior populacao) ou, com
   `national_layer`/`freight_owner`, do lado privado somado das cidades da
   nacao. O vendedor recebe pelo mercado; a frota e do Estado, na pratica.
4. **O aviao e ModeSpec sem perna real.** `kPlane` existe em `freight.cpp`
   (tarifa/tempo/capacidade) e `route_demand`/`arbitrage` tratam
   `TransportMode::Plane`, mas nenhum caminho de comercio chama `make_leg`
   com `Plane`: `goods_trade.cpp`, `food_trade.cpp` e `arbitrage.cpp` so emitem
   `Truck` e `Ship`. O risco declarado em `freight_anchor.md` secao 6 continua
   valendo: **o frete aereo nunca emite perna**, e a frota de avioes (alvo
   `target_planes`) e o querosene reservado sao mantidos/comprados sem demanda
   de transporte correspondente.
5. **A capacidade depende de veiculo e combustivel da nacao VENDEDORA.**
   `fleet_capacity_scale` limita o embarque por
   `veiculos * health - busy` e por diesel/querosene em estoque;
   `fleet_reserve` reserva veiculos e debita combustivel no embarque;
   `fleet_release`/`phase_arrival` liberam navios na chegada (caminhoes de
   porta voltam no mesmo dia). Nao ha tipo de carga: o lote e um montante de
   toneladas generico.
6. **Portos e rotas ja sao reais.** `ports.cpp` usa os portos de
   `ports_2026.json` (capitania, capacidade t/dia do dado, `port_budget` B2
   por cais, `port_charge`/demurrage). A rota e montada por massa de terra:
   mesma massa = so caminhao; entre massas = caminhao cidade->porto + navio
   porto->porto + caminhao porto->cidade (porto nacional mais proximo por
   nacao+massa). `TradeOrder`/`Leg` publicam `from_px`/`to_px`, `mode`,
   `distance_km`, `transit_hours`, `cost`.
7. **O visual atual e cliente e desacoplado da frota.** `core/economy/trade_convoys.gd`
   le `trade_orders` (sinal do tick), acha rota por A* na mascara de
   navegacao, instancia modelos por modo, anima com tween e e limitado a
   `MAX_CONVOYS = 24` visiveis. Nao e MultiMesh, nao e "1 comboio = 1 viagem
   real da frota" (o pedido de comercio existe mesmo quando o nucleo ja
   resolveu o transporte no C++).
8. **O R8 desenha:** frota como pool por (dono, modal, classe) com dono grupo
   (privado ou estatal pelo mix pragmatico: ancora real curada so para ~15
   paises + regra privado/herdada da extracao-energia no resto; reconsiderado
   pelo dono em 15/12/2026, ~10:30), capacidade por modal e por classe de carga (granel/conteiner/
   liquido/refrigerado), aquisicao/baixa de veiculos como investimento do
   dono (privado: caixa/credito de grupo; estatal: Tesouro; perfil "frota"
   no modulo unico), frete regulado pelo `ModeSpec` pago ao DONO da frota
   (receita do grupo, nao sumidouro; so muda quem recebe), rotas/escalas
   sobre os portos reais, e uma fase visual separada e so leitura (status
   por rota/comboio -> MultiMesh no Godot, veiculo individual so visual
   derivado).
9. **Entrega em seis levas curtas (R8.0 a R8.5)**, cada uma atras de flag
   default OFF em `data/definitions/economy/rework.json`, com testes e gate
   proprios; OFF mantem trajetoria/digest identicos (lcao do R7.1: o byte do
   save difere so no cabecalho de versao quando o schema sobe). Flip de
   default e decisao do dono depois da QA.

---

## 1. Estado atual honesto (o que existe, linha por linha)

| Pergunta | Onde esta no codigo/dado | O que ja faz | O que falta para o R8 |
| --- | --- | --- | --- |
| Quem e dono da frota | `sim_types.h` `Fleet` (1288-1328); `fleets.cpp` `init_fleets` (111-166); `world_state.h` `fleets` (`map<nation, Fleet>`) | Estoque nacional derivado de populacao x PIB (`factor = clamp(0.6+0.4*income, 0.6, 2.0)`); `derived = true`; sem grupo, sem empresa, sem regiao | Entidade frota com dono (grupo privado ou estatal), inventario por modal/classe, migracao da frota nacional derivada |
| Veiculos sao bens de verdade? | `fleets.cpp` `fleet_buy_core` (294-459); `goods.json` `truck` 1556.93, `cargo_ship` 66469.82, `cargo_plane` 67004.19; `recipes.json` receita `truck` (1953-1983) | Sim: 1 t do bem = 1 veiculo; comprado do estoque de mercado de cidades da nacao (ordem determinista por preco/indice); `fleet_buy_core` grava `vehicles_bought_total` | Aquisicao como investimento do grupo (decisao de compra, baixa/sucata, manutencao como custo do dono) |
| Quem paga a frota | `fleets.cpp` `fleet_buy_core` (336-419); `arrival.cpp` `phase_fleet` (70-200) | Sem `national_layer`/`freight_owner`: orcamento publico da cidade-sede via `treasury::take_budget_money`. Com as flags: `private_pay` somado das cidades da nacao. `kFleetBudgetShare = 0.10` por chamada; reposicao mensal (dia % 30), atrito 0.2%/mes, saude por pecas, fila por falta de frota | Custo (combustivel, pecas, manutencao, atrito) no dono da frota (caixa do grupo), com o mesmo bolso que recebe o frete |
| Quem recebe o frete | `freight.cpp` `settle_freight` (171-199); chamadores `goods_trade.cpp:486,599`, `food_trade.cpp:1024,1166`, `arbitrage.cpp:417,508` | OFF: `buyer.service_receive` (comprador credita a si mesmo). ON `freight_owner`: `seller.firm_receive` (firmas da regiao de origem), `seller.freight_revenue`, `r3.note_freight_owner`, BoP CA; `ws_.transport_cash` deixa de receber frete novo | Frete pago ao **dono da frota** (grupo que transportou), nao a regiao de origem; BoP preservado; demurrage/taxa de acesso com destino decidido |
| Taxa de acesso / demurrage | `freight.cpp` `settle_transport_fee` (201-218); `ports.cpp` `port_charge` (138-155); `goods_trade.cpp:592-601`, `food_trade.cpp:1157-1168` | Demurrage: `treasury::take_budget_money(buyer_city, demurrage)` e `settle_freight` -> origem (ON) ou comprador (OFF). `settle_transport_fee` OFF -> `ws_.transport_cash`, ON -> `origin.service_receive` | Manter ou direcionar ao dono do porto/frota: decisao aberta (secao 7) |
| Capacidade fisica do embarque | `fleets.cpp` `route_demand` (168-218), `fleet_capacity_scale` (220-259), `fleet_reserve` (261-279), `fleet_release` (22-32); `arrival.cpp` `phase_arrival` (20-68) | `veiculos = ceil(tons / batch_capacity_tons)` por perna; combustivel `tons * km * fuel_per_ton_km`; escala `min(1, livre/necessario)`; navio reservado ate `arrival_day`; caminhao de porta no mesmo dia; `queue_today`/`missed_no_fleet`/`missed_no_fuel` | Capacidade da frota DONA por modal e classe de carga; roteamento/atribuicao deterministico do embarque a uma frota real |
| Parametros por modal | `freight.cpp` `spec` (28-80): caminhao 25 t, navio 2000 t, aviao 20 t; tarifa/fuel/fleet cost re-ancorados (`freight_anchor.md` secao 4) | Tarifa unica por modal, sem classe de carga; tarifa + combustivel + uso da frota (`leg_unit_freight`); comida paga so tarifa no preco (`leg_unit_freight_food`) mas exige veiculo e combustivel | Comboio por tipo de carga (granel/conteiner/liquido/refrigerado): classe de carga do produto (dado declarado), capacidade e malha por classe |
| Perna aerea | `freight.cpp` `kPlane` (67-69); `route_demand` case Plane (188-191); `fill_leg_status` (768-783) | ModeSpec pronto e tarifado; **nenhuma perna aerea e emitida** (`make_leg` so e chamado com Truck/Ship em `goods_trade.cpp`, `food_trade.cpp`, `arbitrage.cpp`); `freight_anchor.md` secao 6 declara o limite | Decisao aberta: reintroduzir selecao por valor (perna real) ou parar de manter avioes/querosene sem uso (secao 7) |
| Portos e cais | `ports.cpp` (`init_port_capacities`, `port_charge`, `port_budget_*`); `ports_2026.json`; `rework.json` `ports_day0`/`port_budget` | Capacidade t/dia real (PortWatch/UNCTAD derivada), fila/demurrage, teto por dois cais (B2), reserva de comida por cais | Usar os mesmos portos como escala/rota da frota real; sem porto novo inventado |
| Teto legado de importacao por cidade | `sim_constants.h` `kTradeCapacityPerCapita = 0.001`; `goods_trade.cpp:350-353`, `food_trade.cpp` (room_ge) | Limite `pop * 0.001` t/dia de importacao por cidade, independente de frota/porto | Roadmap: "tetos arbitrarios (512 embarques/dia, 1 kg/hab/dia) morrem; capacidade = frota real". Reduzir/retirar so na leva de capacidade real (R8.2), com gate |
| Status de rotas/pedidos | `status_cache.cpp` `build_orders` (286-329); `economy_sim.cpp` `fill_leg_status` (768-783); `get_trade_orders` (4319-4328) | Publica pedidos do dia: `from_city`/`to_city`, `good`, `amount`, `transit_hours`, `freight_cost`, `legs[]` com `mode`, `from_px`/`to_px`, `distance_km`, `load_tons`, `trips`, `transit_hours`, `cost`, `speed_kmh`, `batch_capacity_tons` | Status de frota/rota/comboio em leitura: dono, classe de carga, dia de saida/chegada, progresso; cliente desenha MultiMesh |
| Visual de comboios | `core/economy/trade_convoys.gd` (cliente; `MAX_CONVOYS = 24`, A*, pool de nos, tween por `SECONDS_PER_DAY = 60`, modelos `truck/ship/plane.glb`); `game/main_game.gd` conecta `Economy.trade_orders_ready` | Enfileira, roteia e anima pedidos de comercio; teto de 24 visiveis; nao ha MultiMesh; nao ha ligacao com a frota | Fase separada R8.5: MultiMesh por classe de carga, interpolacao por dia a partir de status so leitura; zero escrita no nucleo |
| Save | `sim_constants.h` `kSaveVersion = 49` no HEAD 04e0ac3e; `save_state.cpp` | Frota nacional persistida; `fleets` por nacao | Blocos aditivos por leva (frota entidade, contadores do perfil de credito, status) com migracao segura |

**Resumo do que e so ModeSpec:** hoje o aviao inteiro e ModeSpec + reserva
ociosa (`target_planes`, compra mensal de `cargo_plane`/`jet_fuel` quando ha
folga alimentar), sem perna emitida. A tarifa `kPlane` de `freight_anchor.md`
secao 4 e a que valera quando/quando o embarque aereo voltar; nao ha como medir
frete aereo executado no digest porque nenhum `Leg` com `mode == "plane"` nasce.

---

## 2. Desenho da frota REAL

### 2.1 Entidade frota e dono

- **Frota = entidade com dono grupo** (`FleetEntity`, `Fleet` atual fica como
  legado quando a flag esta OFF). Dono e um `Group` existente (F9): privado ou
  estatal (`Group::state_owned`, campo ja existente). Nao se cria entidade de
  caixa: **o caixa da frota e o caixa do grupo** (`Group::cash`, `Money`);
  frota estatal usa o fluxo de lucro/prejuizo que ja existe
  (`route_group_profit`: estatal -> orcamento do anfitriao; privado -> imposto
  + dividendo) ou, se o dono for "state", o orcamento pelo mesmo caminho dos
  demais ativos publicos.
- **Dono na partida (DECIDIDO 15/12/2026 e RECONSIDERADO pelo dono em
  15/12/2026, ~10:30: MIX PRAGMATICO):** a mecanica dono privado vs estatal
  existe desde a partida - frota privada financia via credito de grupo
  (perfil "frota", secao 2.3); frota estatal financia via Tesouro/orcamento
  publico, mesmo padrao das eletricas/extracao. Mas o dado NAO e pesquisado
  para os 179 paises: so ~15 paises onde transporte e identidade ganham
  ancora real CURADA (China estatal pesada/COSCO; Dinamarca, Franca, Japao
  e Taiwan privados; Russia e Golfo estatais; Coreia mista; Brasil privado
  com estatal em liquidos/Transpetro; etc.). TODO O RESTO cai em regra
  simples declarada: privado por padrao, com fracao estatal herdada da
  fracao estatal que o pais ja tem na extracao/energia (dado existente);
  onde nem essa fracao existir, a ausencia e declarada (I6), sem numero
  inventado. Sequenciamento barato: o pool pode nascer com tudo nos grupos
  comerciais existentes (privado) e o recorte estatal liga numa sub-leva
  seguinte - propriedade e um campo do pool, migracao sem retrabalho.
- **Granularidade (DECIDIDO 15/12/2026, decisao do dono):** pool por (dono,
  modal, classe de carga) com capacidade t/dia agregada; o navio/caminhao
  individual existe SO como visual derivado (hibrido visual) no R8.5, nunca
  como ativo rastreavel por posicao na simulacao.
- **Identidade deterministica:** `F-<group_id>-<serial>` (ou id estavel por
  (grupo, nacao-base, indice)); ordem por indice de grupo, indice de frota,
  indice de cidade. Sem sorteio.
- **Estoque por modal:** caminhoes (`truck`), navios (`cargo_ship`), avioes
  (`cargo_plane`) - os MESMOS bens de `goods.json`, 1 t = 1 veiculo, sem bem
  novo inventado. Manutencao (diesel, `jet_fuel`, `spare_parts`, atrito,
  `health`) segue o mecanismo F4/F0, so muda o bolso: sai do dono da frota e
  nao do orcamento/private_pay generico.
- **Ancora nos grupos existentes:** grupos sao criados por (nacao, setor)
  (`promote_private_buildings_to_groups`, `investment.cpp:244-299`); o setor
  `transport` ja existe nos produtos `truck`/`cargo_ship`/`cargo_plane`
  (`goods.json` `sector: "transport"`, `recipes.json`), logo grupos do setor
  `transport` ja sao o gancho natural de dono privado. Onde nao ha grupo/setor
  no dado, a ausencia e declarada (status `null`/0 explicado), nao se cria
  empresa fantasma com numero inventado.

### 2.2 Capacidade por modal e tipo de carga (comboios por classe)

- **Classes de carga (4, nomes do roadmap):** `bulk` (granel), `container`
  (conteiner/general), `liquid` (liquido), `reefer` (refrigerado).
- **Ausencia no dado:** `goods.json` nao tem campo de classe de carga (tem
  `sector`, `kind`, `tier`, `food`). O R8 nao inventa o dado no carregador:
  a classificacao e uma **tabela declarada de jogo** em
  `data/definitions/economy/cargo_class.json` (novo arquivo de definicao,
  com `source: "default de jogo (declarado)"` e nota por classe), mapeando
  produto -> classe com defaults por `kind`/`sector` onde faltar e `"container"`
  como fallback declarado para o que nao for classificado (ausencia explicita
  no status `cargo_class_source = "declared_default"`). Ponto de calibragem
  no gate R8.4; nenhum numero e dado observado.
- **Veiculos por classe:** `ModeSpec` continua o piso fisico de toneladas por
  lote (`batch_capacity_tons`); a classe entra como **fator declarado de
  capacidade/utilizacao por veiculo** (default inicial declarado 1.0 para
  `bulk`/`container`, menor para `liquid`/`reefer`, com ponto de calibragem
  no gate R8.4) e como tipo visual do comboio (mesh). A classe de um lote de
  embarque e a do produto; um veiculo alocado a uma classe nao serve uma
  classe incompativel na mesma viagem (sem conversao instantanea; troca de
  classe e em porto/cidade com a mesma regra de `phase_fleet`).
  - Navio graneleiro/liquido/conteiner/reefer: mesmo `cargo_ship` do
    mercado; a diferenca e a configuracao declarada da frota (alocacao de
    veiculos por classe), nao um bem novo.
  - Caminhao: `truck` cobre granel/conteiner; `liquid`/`reefer` exigem
    configuracao declarada (tanque/frio) com fator proprio. Se o dado nao
    existir, a classe fica disponivel so onde houver veiculo configurado
    (status declara `unsupported` em vez de inventar capacidade).
- **Reserva/liberacao:** a mecanica de `route_demand`/`fleet_capacity_scale`/
  `fleet_reserve`/`fleet_release` e preservada; muda o sujeito: em vez de
  `ws_.fleets[nacao]`, consulta-se a frota DONA candidata (regra de escolha
  determinista na secao 2.3) com capacidade livre por (modal, classe). A
  unidade e o pool por (dono, modal, classe) (decisao de 15/12/2026); o
  veiculo individual nao tem estado proprio na simulacao (so visual derivado
  no R8.5).

### 2.3 Rota, escala e atribuicao

- **Geometria e portos: os existentes.** Mesma massa de terra = caminhao
  direto; entre massas = caminhao cidade->porto nacional mais proximo
  (`city_port`), navio porto->porto, caminhao porto->cidade. `Port` de
  `ports_2026.json`, capacidade/cais/demurrage do B2 intactos; nenhum porto
  novo e nenhuma rota artificial.
- **Escala da frota real:** a perna do navio e uma travessia porto->porto;
  o porto e a escala (cais de origem/destino com orcamento B2). Escalas
  intermediarias (hub/transbordo) ficam fora desta leva (futuro declarado).
- **Dono do embarque:** default declarado de jogo (calibravel; secao 7):
  o frete e contratado de uma frota real da **nacao vendedora** (a mesma do
  R3b atual), escolhida deterministicamente entre as frotas com capacidade
  livre na classe: maior capacidade livre, desempate por id da frota. Se
  nenhuma frota da nacao vendedora serve, o lote enfileira
  (`queue_today`/`missed_no_fleet`) como hoje - o dono de fora/terceiro e
  pergunta aberta. O comprador nunca "pega emprestado" dinheiro: ele paga
  o frete ao dono que transportou.
- **Aquisicao e baixa de veiculos (investimento do grupo, nunca sistema
  paralelo):**
  - **Compra:** o grupo dono decide comprar `truck`/`cargo_ship`/
    `cargo_plane` do mercado (mesmo `fleet_buy_core` adaptado ao bolso do
    grupo: `Group::spendable_cash()`/`Group::pay_cash`, mesmo padrao de
    `industry_owner_cash`/reabertura), com orcamento por mes
    (`kFleetBudgetShare` como ponto de calibragem) e demanda desejada no
    mercado da cidade-base (sinal para a IA produzir/importar, como hoje).
  - **Credito:** perfil **"frota"** do modulo unico de credito
    (`seasonal_credit.md` secao 11.1): usa `bank::lend`, `Group::debt`/
    `debt_claims`, `choose_credit_bank`, `credit_limit_for_capacity`,
    `capacity()`, o MESMO servicing (`bank_period.cpp`), o MESMO
    `policy.default_days` e a MESMA resolucao C6. Nada de banco, claim,
    amortizador ou contador de divida paralelo. Elegibilidade e
    dimensionamento declarados no perfil (ex.: compra comprovada por decisao
    de investimento + demanda de frete ociosa + teto do tomador
    `credit_limit_for_capacity`; atribuicao em contadores
    `credit_fleet_*` como `credit_reopen_*`/`credit_season_*`). Frota
    privada financia por esse credito de grupo; frota estatal e financiada
    pelo Tesouro/orcamento publico, no mesmo padrao das eletricas/extracao
    (decisao do dono, 15/12/2026), sem perfil de credito para o Estado.
  - **Baixa/sucata:** venda de volta ao mercado (estoque de `truck`/
    `cargo_ship`/`cargo_plane` na cidade-base) ou sucata pelo desconto ja
    existente (`crisis.auction_discount`, 30%, reuso declarado; a flag
    `demolition_scrap` da R6 nao e dobrada). Receita vai ao caixa do grupo.
  - **Atrito/manutencao:** o `phase_fleet` mensal (pecas, `health`,
    `kFleetAttritionMonth`) passa a ser do dono (compra de pecas/combustivel
    do caixa do grupo); sem pecas, `health` cai e a capacidade efetiva
    encolhe como hoje.

### 2.4 Frete pago ao DONO da frota (receita do grupo, nao sumidouro)

- **Preco do frete (DECIDIDO 15/12/2026, decisao do dono):** REGULADO agora
  pelo `ModeSpec` (`freight.cpp`/`freight_anchor.md`) nas primeiras sub-levas
  - nenhuma margem do dono, nenhuma tarifa nova. O R8.3 muda SO QUEM recebe
  (o dono da frota, nao a regiao de origem). Preco de mercado (margem por
  rota/escassez) fica para sub-leva propria futura, com gate proprio.
- **Fluxo:** o comprador ja debita o frete por `split_trade_payment` (um
  `Money` quantizado uma vez, `goods_trade.cpp:455-486`,
  `food_trade.cpp:980-1024`, `arbitrage.cpp`). Com a flag do R8.3 ON,
  `settle_freight` credita o **dono da frota que transportou**:
  `owner_group.cash += freight` (grupo existente), registra
  `owner_group.fleet_freight_total += freight` e o contador por frota, e
  mantem `bop::note_ca` (servico de transporte) e `r3.note_freight_owner`
  apontando para o dono real (cidade-base/nacao do grupo). O credito NUNCA
  e um sumidouro: e a receita do grupo, soma-zero com o debito do pagador.
- **Soma-zero entre bolsos:** o pagador (pool privado do comprador, via
  `trade_firm_pay`, ou orcamento/poupanca conforme o caso ja existente)
  debita; o dono recebe o MESMO valor. A origem do frete nao e mais a regiao
  de origem do bem por padrao - o bem pode sair de A e o frete ir para a
  transportadora B (dono da frota), que e o ponto do R8.
- **Custo operacional no mesmo bolso:** combustivel, pecas, manutencao e
  compra de veiculos saem do caixa do grupo dono (secao 2.3). O grupo que
  nao cobre o custo nao mantem a frota: vende/sucata, ou cai no servico de
  credito existente (sem subsidio implicito).
- **Fora do bolso do dono nesta leva:** `settle_transport_fee` (taxa de
  acesso da regiao) e demurrage continuam como estao (origem/comprador)
  ate decisao do dono (secao 7). Nao se muda um fluxo de dinheiro sem
  decisao explicita.

---

## 3. Fronteira economica

**Invariantes rigidas (todas as levas):**

- **I1 Dinheiro conservado.** Todo fluxo e transferencia entre contas que
  entram em `money_total`/`money_total_ticks` (`Group::cash`,
  `City::private_cash`/sub-saldos, `government_budget`, `Bank`). Nenhuma
  folha nova de dinheiro fica fora do manifesto e do `audit_money_ticks`.
  Credito da frota cria/destroi como o modulo unico (M1 documentado em
  `bank_money_today`/`bank_money_delta_total`, amortizacao pela mesma porta
  caixa->deposito).
- **I2 Dinheiro so em `Money`/ticks.** Campos monetarios novos (frete por
  frota, receita/custo total do dono, contadores `credit_fleet_*`, capex/
  sucata) sao `Money`; quantiza-se UMA vez por fluxo e move-se o MESMO valor
  para a contraparte (`port_to_money`/`split_largest_remainder`). Tarifa,
  capacidade, saude e preco de veiculo (nao-caixa) continuam `double`.
- **I3 Determinismo.** Zero RNG novo no nucleo. Ordem por indice de grupo,
  indice de frota, indice de cidade, id de lote; desempate lexicografico.
  Teste 1 vs 8 threads identicos no que for paralelo; fases de frota no laco
  serial de cidade como `phase_fleet` hoje.
- **I4 Modulo unico de credito.** O perfil frota usa `bank::lend`,
  `BankLoan`/claims, `offer_rate`/`capacity`, servicing e calote existentes.
  Proibido caminho de credito paralelo por setor.
- **I5 Sem caixa paralelo.** A frota nao tem caixa proprio: o dinheiro mora
  em `Group::cash` (privado/estatal) ou no orcamento no caminho publico
  legado (OFF). Nao se cria banco, cofre ou claim de frota.
- **I6 Agregacao honesta.** Onde nao ha dado (classe de carga, grupo dono,
  avio sem perna, cidade sem porto) o status declara ausencia (`null`/0
  explicado, `cargo_class_source`), nunca numero inventado.
- **I7 Save aditivo.** `kSaveVersion` atual e 49 (HEAD 04e0ac3e). Cada leva
  que persistir estado sobe a versao em 1 e migra save anterior com default
  seguro. Com a flag OFF nenhum bloco novo e serializado; o byte do save
  difere no maximo no cabecalho de versao (decisao declarada no gate, como
  o R7.1). Campos derivados (status, metricas) nao vao ao save.
- **I8 Flags default OFF.** Toda leva nasce atras de flag em
  `data/definitions/economy/rework.json` (nomes na secao 5), lida pelo
  loader existente (`definitions_loader.cpp`). OFF reproduz o caminho atual
  byte a byte (hash de trajetoria identico). Flip e decisao do dono.
- **I9 Comida primeiro.** Nenhuma decisao de compra/credito de frota toca a
  reserva de comida; a ordem do orcamento publico/privado existente para
  alimento continua acima da reposicao de frota (o `phase_fleet` de hoje ja
  corta reposicao quando `!nation_food_secure`).

**Fronteira contabil (manifesto `money_paths.json` v2, fechado) e espelho
compilado `money_io.cpp` (`money_paths_complete`):** folhas novas propostas,
listadas NOMINALMENTE (os nomes exatos sao fechados na implementacao da leva
que os cria, e a leva atualiza `money_paths.json` E o espelho compilado no
mesmo commit; folha fora do manifesto e erro do save):

| folha proposta | role | storage | leva | observacao |
| --- | --- | --- | --- | --- |
| `groups[*].fleet_freight_total` | stat | ticks | R8.3 | receita acumulada de frete do dono |
| `groups[*].fleet_freight_today` | stat | ticks | R8.3 | frete recebido no dia |
| `groups[*].fleet_cost_total` | stat | ticks | R8.2 | combustivel, pecas, manutencao |
| `groups[*].fleet_capex_total` | stat | ticks | R8.2 | compra de veiculos |
| `groups[*].fleet_scrap_total` | stat | ticks | R8.2 | baixa/sucata |
| `groups[*].fleet_credit_total` | stat | ticks | R8.2 | principal do perfil frota concedido |
| `groups[*].fleet_credit_outstanding` | stat | ticks | R8.2 | principal do perfil frota em aberto |
| `groups[*].fleet_credit_today` | stat | ticks | R8.2 | concedido no dia (earmark) |
| `fleets[*].freight_total` | stat | ticks | R8.3 | receita por frota (agregado a partir do dono) |
| `fleets[*].freight_today` | stat | ticks | R8.3 | frete do dia por frota |
| `fleets[*].opex_total` | stat | ticks | R8.2 | custo operacional por frota |
| `fleets[*].capex_total` | stat | ticks | R8.2 | compra por frota |
| `fleet.freight_paid_total` | stat | ticks | R8.3 | acumulador do mundo (espelho de medicao, nao caixa) |
| `fleet.credit_granted` | stat | ticks | R8.2 | concedido do perfil frota no mundo |
| `fleet.credit_repaid` | stat | ticks | R8.2 | amortizado do perfil frota |
| `fleet.credit_defaults` | stat | ticks | R8.2 | defaults do perfil frota (contador em `units`/memo se nao monetario) |

Regras de escrita do manifesto:

- Nenhuma folha `cash` nova: `group.cash` ja e `cash`/ticks, `bank`/`city`/
  `government_budget` ja estao no manifesto. Se alguma leva precisar de
  caixa novo (nao e o desenho), isso e erro de arquitetura, nao folha nova.
- `fleet.credit_defaults` e contador: se for so contagem, entra como `stat`/
  `units` com `why: "report"` (nao e dinheiro); a decisao final do `role` e
  do implementador da leva contra `money_io.h` (o teste
  `money_paths_complete` reprova divergencia JSON x espelho).
- `ws_.freight_owner_activity` (hoje mapa double em memoria, limpo no load)
  nao e folha salva; nao entra no manifesto.
- As chaves de status da secao 2/4 sao leitura (`units` no JSON, nao dinheiro)
  e nao substituem folha de caixa.

---

## 4. Visual (fase separada, so leitura)

- **Contrato de leitura.** O nucleo publica no status (`get_trade_orders`
  existente, chaves aditivas SO com a flag `rework.fleet_visual` ON; OFF nao
  cria chave nenhuma) um bloco por rota/comboio real:
  - identidade do lote (`order_id`/serial deterministico), dono da frota
    (`group_id`, `nation`), `mode` (`truck`/`ship`/`plane`), `cargo_class`,
    `product`, `amount`, `trips`;
  - pernas com `from_px`/`to_px` (ja publicados em `Leg`), `distance_km`,
    `transit_hours`, e `depart_day`/`arrive_day` inteiros em dias de jogo
    (o `Shipment` ja guarda `arrival_day`; `depart_day` e o dia do embarque);
  - estado: `state = "transit"`, `progress` opcional entre 0..1 no dia
    publicado, ou ausencia declarada quando o dia de fim nao existe.
- **Regra zero-efeito.** O bloco visual e 100% leitura: nao participa de
  `money_total`, nao muda decisao, nao vai ao save, nao e escrito pelo
  cliente. A flag e lida so pelo status/cliente; o nucleo nao processa nada
  diferente por causa dela (gate: trajetoria identica ON x OFF).
- **MultiMesh no Godot (R8.5):** o cliente substitui o pool de nos por
  instancias de `MultiMesh` por (classe de carga x modal): 1 mesh por tipo
  de carga (granel/conteiner/liquido/refrigerado) e por modal fisico
  (caminhao/navio/aviao), instanciado em `MultiMeshInstance3D`; a
  transformacao de cada instancia e interpolada **por dia** (posicao ao
  longo da perna usando `from_px`/`to_px` e `progress`/`depart_day`/
  `arrive_day`, com relogio visual local do cliente como em
  `trade_convoys.gd`). Sem A* por comboio visivel no caminho quente (o
  status ja traz os pontos das pernas); roteamento por malha pode ficar como
  fallback de polimento, nao como dependencia da simulacao.
- **Teto visual.** O `MAX_CONVOYS = 24` vira orcamento de instancias do
  MultiMesh (LOD): o excedente nao some da economia; agrega/omite so o
  desenho. A economia NUNCA depende do numero de instancias desenhadas.
- **Sem asset/inventario visual nesta tarefa:** nenhum `.glb`, cena, HUD,
  shader ou i18n e editado aqui; o R8.5 e a unica leva que toca o cliente
  Godot e fica fora do escopo do nucleo/economia.

---

## 5. Sub-levas (cada uma com flag default OFF, escopo curto, testes e gate)

Flags em `data/definitions/economy/rework.json` (todas default `false`, com
nota declarada) e lidas pelo loader existente; cada leva so muda regra com
gate. Ordem e dependencia:

| Leva | Conteudo | Flag | Depende de | Save |
| --- | --- | --- | --- | --- |
| R8.0 | Diagnostico de leitura: inventario da frota real x derivada, dono candidato (grupos), mapeamento de classe de carga, frete atual x dono real, contagem de lotes por modal/classe. Zero regra | `rework.fleet_diag` | - | sem bump (so leitura) |
| R8.1 | Entidade frota como POOL por (dono, modal, classe) (decisao 15/12/2026), dono grupo (privado/estatal) pelo mix pragmatico (reconsiderado 15/12/2026, ~10:30: ancora real curada para ~15 paises + regra privado/herdada da extracao-energia no resto; pode nascer todo privado nos grupos existentes com recorte estatal em sub-leva seguinte), inventario agregado por modal, migracao da frota nacional derivada para frotas de grupos; capacidade ainda nao decide embarque (sombra; ver implementacao real abaixo) | `rework.fleet_entities` | R8.0 | v51 |
| R8.2 | Capacidade real do pool dono no embarque (`route_demand`/`fleet_capacity_scale`/reserva por frota), aquisicao/baixa de veiculos como investimento do dono (privado: caixa + perfil frota no modulo unico de credito; estatal: Tesouro/orcamento, padrao das eletricas/extracao), custo operacional no dono; teto legado `kTradeCapacityPerCapita` so e tocado se o gate mandar | `rework.fleet_capacity` | R8.1 | v52 (previsto) |
| R8.3 | Frete pago ao DONO da frota (`settle_freight` -> grupo dono) com preco REGULADO pelo `ModeSpec` (decisao 15/12/2026: so muda quem recebe), BoP preservado, contadores/status e folhas novas no manifesto | `rework.fleet_freight` | R8.2 | v53 (previsto) |
| R8.4 | Comboio por tipo de carga: `cargo_class.json` declarado, alocacao/capacidade por classe (granel/conteiner/liquido/refrigerado), status por classe; nenhuma classe suportada e ausencia declarada | `rework.fleet_cargo_class` | R8.2 | v54 (previsto) |
| R8.5 | Visual so leitura: status de rota/comboio (dono, classe, dias, progresso) + cliente MultiMesh por classe/modal (veiculo individual so como visual derivado); zero efeito na simulacao | `rework.fleet_visual` | R8.3, R8.4 | sem bump |

**Numeracao da instrucao x numeracao do doc (16/12/2026):** a entrega chamada
de "R8.2 etapa 1" executou o **R8.3 do doc** (frete pago ao dono da frota,
`rework.fleet_freight`, save v52). A entrega chamada de "R8.3 etapa 1" executa
a sub-leva de **aquisicao e baixa de veiculos** que o doc lista no escopo do
**R8.2** (investimento/aquisicao do dono), em flag propria
`rework.fleet_acquisition`, save **v53**. A capacidade real do pool
(`rework.fleet_capacity`) e o credito de frota seguem pendentes.

Fora das seis levas: **preco de mercado do frete** (margem por rota/escassez)
fica para sub-leva propria futura, com flag e gate proprios (decisao do dono,
15/12/2026); nao entra em R8.1-R8.5.

### R8.0 Diagnostico (zero regra)

- **Escopo:** funcoes derivadas na publicacao/status (sem tocar fases de
  comercio/frota): por nacao/grupo `fleet_vehicles_by_mode`,
  `fleet_capacity_tons_day_by_mode`, `fleet_derived_vs_owned`,
  `freight_paid_to_origin_total`, `freight_lots_by_mode_class`,
  `cargo_class_source` (`declared_default`/`missing`), `air_legs_emitted`
  (hoje declaradamente 0). Nenhuma escrita em estado, save ou dinheiro.
- **Testes:** `economy_integration_test.gd`/`population_demo_test.gd`
  (chaves aditivas com flag ON; ausencia com OFF); caso C++ de derivacao
  puro; `air_legs_emitted == 0` num cenario com avioes comprados (prova a
  lacuna declarada, nao inventa perna).
- **Gate:** 10 d OFF `trajectory_sha256` e save **identicos** ao pai (nenhum
  estado persistido novo); OFF sem chave nova de status; ON so leitura.

### R8.1 Entidade frota com dono (migracao em sombra)

- **Escopo:** `FleetEntity` como POOL por (dono, modal, classe) (decisao de
  15/12/2026: sem veiculo individual rastreavel), dono `group_id` escolhido
  pelo MIX PRAGMATICO (reconsiderado pelo dono em 15/12/2026, ~10:30):
  ancora real CURADA so para ~15 paises onde transporte e identidade (China
  estatal pesada/COSCO; Dinamarca, Franca, Japao e Taiwan privados; Russia e
  Golfo estatais; Coreia mista; Brasil privado com estatal em
  liquidos/Transpetro; etc.); TODO O RESTO em regra simples declarada -
  privado por padrao, com fracao estatal herdada da fracao estatal que o
  pais ja tem na extracao/energia (dado existente), ausencia declarada (I6)
  onde nao houver dado. Sequenciamento barato: o pool pode nascer com tudo
  nos grupos comerciais existentes (privado) e o recorte estatal liga numa
  sub-leva seguinte - propriedade e um campo do pool, migracao sem
  retrabalho. Nacao-base, veiculos agregados por modal, `health`, estoque de
  pecas/combustivel, base/cidade, persistida;
  migracao ON do save/novo jogo: a frota derivada de `init_fleets` e
  repartida entre grupos existentes da nacao conforme o mix declarado
  (preferir `sector == "transport"` quando o dado apontar privado; estatal
  -> `state_owned`/dono publico declarado, sem inventar empresa com numero);
  `phase_fleet` ON passa a operar por pool/entidade (compra de combustivel/
  pecas/atrito no dono) mas `fleet_capacity_scale` continua lendo o agregado
  nacional (sombra: forca `sum(feet_entidades) == nacional` no momento da
  migracao). Frete ainda pela regra atual (R3b). `fleet_diag` continua util.
- **Testes (C++ unitarios):** soma de veiculos por modal das entidades igual
  ao agregado nacional na migracao; dono sempre grupo existente (ou estatal
  declarado, com motivo); save round-trip bit-exato; load de save antigo
  semeia de forma determinista; sem RNG (diff + 100x mesmo estado = mesmo
  resultado); 1 vs 8 threads identicos.
- **Gate:** 10 d OFF `trajectory_sha256` identico ao pai; 10 d ON: 0
  violacoes de conservacao, 0 travados, falencias/comida na tolerancia,
  `sum(veiculos por frota) == frota nacional do OFF` no d1; status publica
  as entidades e o dono; nenhuma mudanca de frete ou de volume de comercio
  esperada (sombra) - desvio > tolerancia reprova.
- **Implementacao real (15/12/2026, R8.1 entregue) e desvios declarados:**
  - Save **v51** (`kSaveVersion = 51`, bump 50->51 sobre o HEAD da leva; o
    `v50` da tabela era o desenho escrito antes do R7.3 ter subido o save
    para v50). Com a flag OFF nenhum bloco e' serializado; o save difere do
    pai so' no cabecalho de versao (I7). O bloco `fleet_entities` so' existe
    com ON; load v51 round-trip bit-exato; save v50/antigo sem bloco com ON
    semeia deterministicamente da frota/grupos carregados; OFF limpa.
  - `phase_fleet`, `fleet_reserve`/`fleet_release` e `fleet_buy_core`
    continuam operando no **agregado nacional** (`ws_.fleets`), nao por
    pool/entidade: a compra mensal de combustivel/pecas/veiculos e o atrito
    seguem no caminho legado do R3b e o dinheiro fica identico ON x OFF. Os
    pools sao um **espelho/sync** (`sync_fleet_entities()` por nacao depois
    da fase/reserva/compra): capacidade, busy, saude e estoques sao copiados
    do mesmo agregado; a capacidade ainda nao decide embarque (sombra).
  - **Atribuicao de donos depois dos grupos `transport` existirem:** no
    mundo real os pools nascem em `initialize_world` antes de
    `seed_industry`/D4b criar os grupos `sector == "transport"` (a semente
    da industria de bens nasce `private` e o D4b promove os predios a
    grupos). `EconomySim::seed_industry()` chama
    `SimCore::reassign_fleet_entity_owners()` logo apos
    `promote_private_buildings_to_groups()`: mesma regra determinista
    (transport privado primeiro, ordem por id), sem tocar
    veiculos/saude/busy/estoques. **Preferencia forte declarada:** existindo
    ao menos um grupo privado `transport`, os 3 modais rotacionam SO entre
    os grupos `transport` (ordem por id); so' nacao sem transport cai nos
    demais grupos privados/estatais existentes. No mundo real (10 d ON) isso
    faz 522/537 pools e 192/207 donos distintos serem transport (92,8% dos
    donos), contra 0/239 antes da correcao. Load de save v51 continua
    usando os donos salvos (nao re-atribui).
  - **Status:** bloco aditivo `fleet_entities` na raiz SO com a flag ON
    (`count`, `source=pool`, `cargo_class_source=missing`, `entities[]` com
    `owner_group_id`/alias `group_id`, `owner_kind`, `owner_reason`, `nation`,
    `base_city`, `modal`, `cargo_class`, `vehicles`, `health`, `busy`,
    combustiveis/pecas e `capacity_tons_day`); OFF nao cria a chave.
  - **Testes adicionais do QA:** `tools/fleet_entities_world_test.gd` faz o
    init completo do mundo (definicoes do jogo + `rework.json` com
    `fleet_entities`/`fleet_diag` ON + `seed_industry`) e exige donos
    transport onde existem candidatos, maioria transport e soma == legado;
    `test_fleet_entities.cpp` cobre reassign pos-D4b, 1 vs 8 threads com
    fleet_entities ON (mesmo digest/save/pools) e duas execucoes
    independentes do mundo do zero (mesmos donos/digest) alem da prova OFF
    x ON de que o save/status difere so' pelo bloco aditivo. `fleet_diag`
    continua util (R8.0).

### R8.2 Capacidade real + investimento/aquisicao + credito da frota

- **Escopo:** embarque escolhe frota DONA real (secao 2.3, determinista),
  capacidade por (modal, classe) com `health`/`busy`/combustivel do dono;
  `fleet_reserve`/`fleet_release`/`Shipment` guardam `fleet_id` (aditivo);
  aquisicao de `truck`/`cargo_ship`/`cargo_plane` e pecas/combustivel pelo
  caixa do grupo (`pay_cash`/`spendable_cash`), baixa (venda ao mercado ou
  sucata pelo desconto existente `crisis.auction_discount`); frota privada
  financia pelo perfil "frota" no modulo unico de credito (`bank::lend`,
  `credit_limit_for_capacity`, `credit_fleet_*`, mesma amortizacao/calote);
  frota estatal financia via Tesouro/orcamento publico, mesmo padrao das
  eletricas/extracao (decisao do dono, 15/12/2026); `phase_fleet` passa a
  operar no dono. `kTradeCapacityPerCapita` so muda se o gate 10 d ON mostrar
  que ainda e o gargalo (decisao declarada no doc da leva).
- **Testes (C++ unitarios):** escolha de frota determinista (ordem/desempate
  por id); capacidade parcial proporcional e fila/motivo (`no_fleet`/
  `no_fuel`) contabilizados na frota certa; custo de combustivel/pecas sai
  do grupo dono e o vendedor recebe o mesmo `Money`; compra integral respeita
  `spendable_cash` e o earmark do credito do dia; credito da frota usa
  `bank::lend` (identity `sum fleet claims <= bank.loans`, `equity`/
  `capacity` sem caso especial, `credit_fleet_outstanding` cai com a mesma
  amortizacao, calote em `policy.default_days` -> `writeoffs`/`defaults`);
  baixa conserva dinheiro; save round-trip; sem RNG; threads 1/8 iguais.
- **Gate:** 10 d OFF byte-igual; 10 d ON: 0 violacoes de conservacao, 0
  travados, comida/falencias sem regressao; status publica inventario e
  creditos por frota; volume transportado nao cai alem da tolerancia
  declarada (o frete ja limita por frota hoje, mudar o sujeito nao pode
  encolher o comercio por bug); 90 d ON registra compra/baixa/credito e a
  fatia da frota que nao cobre custo; M1 do perfil dentro do teto declarado
  no doc da leva.

### R8.3 etapa 1 da instrucao (escopo R8.2 do doc): aquisicao e baixa de veiculos pelo grupo dono

- **Flag/numero:** `rework.fleet_acquisition` (default **false**), exige
  `rework.fleet_entities` E `rework.fleet_freight` ON; sem as duas a config e'
  recusada com `config_error` visivel e a flag fica desligada. Save **v53**
  (bump 52->53 por I7: contadores novos em ticks). Numeracao: instrucao
  chama esta sub-leva de R8.3 etapa 1; no doc a aquisicao/baixa esta no
  escopo do R8.2. OFF bit a bit igual ao caminho legado (save OFF difere so'
  no cabecalho de versao).
- **Decisao da pergunta aberta 8 (orquestrador, 16/12/2026):** nesta sub-leva
  a aquisicao e' **A VISTA pelo caixa do grupo dono** (`groups[].cash` ->
  vendedor, soma-zero em ticks, mesmo padrao de pagamento dos grupos via
  `spendable_cash()`/`pay_cash_money()`); **credito de frota fica para
  sub-leva propria futura**; o tomador estatal (grupo `state_owned` ou
  orcamento) idem. Nenhum perfil de credito, banco ou caixa paralelo nasce
  aqui (I4/I5).
- **Implementacao real:**
  - **Aquisicao (`SimCore::fleet_acquisition_step`, chamado por
    `phase_fleet` todos os dias com a flag ON):** pools processados em ordem
    determinista por `id` (empate por indice); o dono e' o grupo existente do
    pool (`owner_group_id` vazio/ausente = sem compra, I6). Comida primeiro
    (`nation_food_secure`, I9): sem folga alimentar o grupo nao compra
    veiculo. Alvo = alvo legado do modal (`target_trucks/ships/planes`,
    `queue_today` e `urgency` de `phase_fleet`), comparado com a capacidade
    efetiva do pool `veiculos * health`; deficit = alvo - capacidade. Limites
    por dia por pool: fracao `kFleetBudgetShare` (0,10) do `spendable_cash()`
    do grupo e teto `kFleetAcquisitionMaxVehiclesPerDay` (4,0 veiculos/dia,
    default de jogo declarado; ponto de calibragem no gate 90 d). O pedido
    entra como desejo/efetivo no mercado da cidade-base (sinal para IA, como
    `fleet_buy_core`). Vendedores: cidades da nacao do pool com estoque real
    do bem (`truck`/`cargo_ship`/`cargo_plane`), ordenados por preco-ancora
    (`price * competitiveness`) e indice da cidade; **sem estoque nao ha
    compra**. Cada lote quantiza UMA vez (`port_to_money_bounded`), debita o
    grupo (`pay_cash_money`), credita o vendedor pelo MESMO `Money`
    (`firm_receive_money`), baixa `market.stock` e soma `market.demand`/
    `sold`/`revenue_by_product`; o veiculo entra no pool e no agregado
    nacional (`fleet.trucks/ships/planes`) e os contadores
    `groups[*].fleet_capex_total`/`fleets[*].capex_total` recebem o mesmo
    `Money`. O salto de aquisicao de veiculos pelo caminho legado
    (`fleet_buy_core` mensal com orcamento publico/private_pay) e' pulado
    quando a flag ON; combustivel e pecas seguem no caminho legado nesta
    sub-leva.
  - **Desgaste/baixa:** reusa o atrito/health mensal existente de
    `phase_fleet` (`kFleetAttritionMonth`, `kFleetHealthLossMonth`/
    `kFleetHealthRecoveryMonth`): o veiculo some/encolhe e a saude cai sem
    fluxo de dinheiro; `sync_fleet_entities` espelha o pool no mesmo
    agregado (pool dono assume o desgaste legado). Venda/sucata ativa por
    decisao fica para depois do gate; nesta sub-leva baixa = atrito/desgaste
    reusado (teste: veiculo some, dinheiro nao).
  - **Folhas nominais novas (ticks, role=stat):** `groups[*].fleet_capex_total`
    e `fleets[*].capex_total` em `money_paths.json` v2 + espelho compilado
    `money_io.cpp` (109->111 folhas ticks, 93 units/integer/bool inalteradas);
    save v53 grava/le os dois contadores SO com a flag ON (OFF sem chave
    nova). Nenhuma folha `cash` nova; `group.cash`, `city.firm_cash` e
    `cities[*].revenue_by_product[*]` ja existem.
  - **Testes:** `gdextension/tests/test_fleet_acquisition.cpp` + fixture
    `gdextension/tests/fixtures/blocks/fleet_acquisition.json` (7 casos / 77
    assercoes): OFF inerte sem folha nova; compra a vista soma-zero exata em
    ticks (grupo -> vendedor, estoque sai do vendedor e veiculo entra no
    pool/frota, contadores capex); teto diario por pool (4/dia); recusa sem
    caixa e sem estoque; desgaste/baixa conserva (veiculo some, dinheiro
    nao); determinismo entre execucoes independentes; save v53 round-trip
    bit-exato. `rework_defaults_test.gd` ganhou as provas de recusa/aceite da
    config (`fleet_acquisition` exige `fleet_entities`+`fleet_freight`).
    Suite `sim_unit_tests`: **785/785 casos e 52.991/52.991 assercoes, exit
    0** (eram 778/52.487; +7 casos e +504 assercoes, incluindo as varreduras
    do manifesto em `money_paths_complete`).
  - **Resultados do gate 90 d ON (16/12/2026; `G:/opengs_tmp/r8/r83_on90.json`,
    DLL release `34d2d941...`):** aceite (`gate_ok=true`, 90/90 d, 0 violacoes
    de invariante, 0 travados, 0 falencias; `money_start` 6.524.415.982,90 ->
    `money_end` 6.671.934.560,03; drift 0,022610; `trajectory_sha256
    029a2f4624a6db068285da001fbab354fb8880a09909cb5aac4e291041511427`).
    **10,9251 veiculos comprados** (`vehicles_bought_delta`; preco medio
    1.451,47; so' `truck`, `cargo_ship`/`cargo_plane` com estoque 0) em **31
    grupos** privados (`groups_capex_sum = fleets_capex_sum = 15.857,4073`;
    `fleets_capex_diff = 0`). Frota 178.305 -> 177.248,2037 (**10,9251
    comprados x 1.067,7214 baixados/atrito**, ~1,02% de reposicao);
    capacidade instalada `fleet.capacity_tons` 21.445.785 -> 21.317.639,85
    t/dia (**-0,60% em 90 d, ~-2,4%/ano**); `capacity_tons_day` do status
    cai -67,46% por artefato de `busy` no fecho (138.087 em transito x 0 no
    d0). Frete pago 360.711.881,43 com imposto na fonte de 10,014%
    (36.121.689,89) e dividendos de 323.152.657,69. O caminho OFF 10 d
    (`r83_off10`) segue identico aos pins da main; o OFF 90 d usado na
    comparacao (`r82_off90`) e' da base R8.2 (`1ee4e7a3`), nao deste HEAD.
    `tools/rework_defaults_test.gd` rodado headless com a DLL release no slot
    `template_debug` (backup/restore da debug; exit 0, `[rework_defaults] OK`,
    incluindo recusa/aceite de `fleet_acquisition`; log `G:/opengs_tmp/r8/r83_rework_defaults_test.log`).
  - **Nota 10.1-E (aquisicao, QA R8.3 bloqueio 1):** no gate 90 d ON as
    compras repuseram so' **~1,02% das baixas** (10,9251 comprados x
    1.067,7214 baixados/atrito) e o capex foi 15.857,4073 = **0,0044% do
    frete pago** (360.711.881,43), enquanto a capacidade instalada caiu
    -0,60% em 90 d (~-2,4%/ano). **Mecanismo (codigo, nao hipotese):**
    `sim_day.cpp` chama `phase_fleet()` no passo **2b** (inicio do dia, antes
    do comercio/frete do passo 6 e antes de `phase_fiscal()` no **9b**); em
    `fiscal.cpp` o dividendo diario paga `kGroupDividendShare` (0,80) de
    `distributable` limitado a `spendable_cash()`, drenando o caixa do grupo
    no fecho de cada dia (323.152.657,69 em 90 d, ~99,5% do liquido
    frete-imposto; os top 5 compradores fecham com caixa de 0,014 a 105,22).
    No dia seguinte, o teto de `kFleetBudgetShare` (0,10) sobre o residuo de
    `spendable_cash()` raramente cobre uma unidade (preco medio pago
    1.451,47; um caminhao exige ~14,5 mil de caixa disponivel no inicio do
    dia). **Classificacao honesta:** calibragem de ordem de fases (capex
    depois do dividendo), **nao bug de conservacao** (compra soma-zero exata
    em ticks, testes C++ 7/7; 0 violacoes de invariante em 90 d). **Item de
    observacao (secao 6, item 7), decisao de gate separada com o dono:**
    reordenar capex antes do dividendo ou criar reserva de capex no
    fechamento do grupo; **criterio de revisao: capacidade instalada estavel
    +-1%/ano no gate 365 d pos-fix do flour.** Esta sub-leva nao declara
    manutencao de capacidade (a secao 6 nao tinha alvo de frota/capacidade
    para a aquisicao; a nota registra o gap).
  - **Nota 10.1-E (comida, aquisicao R8.3 bloqueio 2):** no gate 90 d,
    `food_gate_v2` (limiar 0,975; 179 nacoes) deu ON **19/179** (media
    0,97235, mediana 1, pior SDN 0,3933) contra OFF **24/179** (`r82_off90`,
    base R8.2 `1ee4e7a3`; media 0,96205, mediana 1, pior TWN 0,2992);
    **ON\OFF `{GRD}`**, **OFF\ON `{ERI,FIN,LCA,SSD,UGA,VCT}`**. Contra o ON
    anterior sem aquisicao (`r82b_on90`, 21/179, media 0,96917), **saem
    `ERI,SSD,RUS` e entra `GRD`** (21 -> 19); ratios r82b -> r83: ERI
    0,88418 -> 0,99220, SSD 0,95223 -> 0,98860, RUS 0,95777 -> 0,99591, GRD
    1,0 -> 0,93333. **Mecanismo honesto por eliminacao (como nas levas
    anteriores):** nenhuma regra de comida, comercio ou fiscal foi alterada
    nesta leva; entre `r82b_on90` (base R8.2) e `r83_on90` a unica mudanca de
    nucleo e' a aquisicao ON (`fleet_acquisition_step`), que compra 10,93
    `truck` (capex 15.857,4073 = 0,0044% do frete) e pula a compra mensal
    legada de veiculos (a frota fecha **+10,90** no r83, 177.248,20 x
    177.237,31, com o mesmo desgaste, consistente com os 10,93 comprados e
    compra legada de volume desprezivel no r82b). O efeito direto de caixa
    do capex e' desprezivel (<0,01% dos dividendos de 323,15 M); o que muda
    no mundo e' a divergencia determinista de volume/produto: frete pago
    -0,43% (360,71 M x 362,27 M), imposto -0,32% (36,12 M x 36,24 M),
    dividendos -0,38% (323,15 M x 324,38 M), `money_end` -0,31% (6.671,93 M x
    6.692,53 M; contra o OFF 90 da base R8.2 fica -0,015%, 6.671,93 M x
    6.672,93 M). Hipoteses descartadas por eliminacao: nao ha regra nova de
    comida/fiscal (o diff so' tem aquisicao/harness/save), o capex de 15,9
    mil nao paga os 1,23 M de diferenca de dividendos, e o frete liquido cai
    apenas 0,43% (por direcao, nao por regra). A perturbacao pequena de
    capacidade/estoque/demanda local (10,9 caminhoes; sinal de demanda na
    cidade-base; estoque de `truck` 20,51 t no fecho) amplifica-se na
    simulacao determinista e cruza o limiar de comida em nacoes proximas
    (ERI/SSD/RUS sobem para >0,975; GRD, que estava em 1,0, cai para 0,933).
    **Limite epistemico:** e' um diagnostico de limiar sensivel a
    perturbacao; nao se afirma causalidade pais a pais nem mecanismo de
    comida novo; conservacao 0 violacoes/travados/falencias e o gate segue
    sem regressao (19 < 24, media 0,97235 > 0,96205, pior pais 0,3933 >
    0,2992). A comparacao contra o OFF usa `r82_off90` da base R8.2, nao do
    HEAD; a equivalencia do caminho OFF e' sustentada pelo OFF 10 d
    (`r83_off10`) identico aos pins da main.

### R8.4 reserva de capex da frota no grupo dono (decisao do dono 16/12/2026; iteracao 2 DIARIA)

- **Nota 10.1-E (iteracao 1 MENSAL, HEAD `68c0230b`, gate `r84_on90`):** a
  retencao no fechamento MENSAL (dia multiplo de 30) nao intercepta o dividendo
  diario. O dividendo paga todo dia 80% do distribucivel limitado ao caixa
  disponivel (`phase_fiscal`), drenando o caixa do grupo a cada fechamento; no
  fim do mes nao sobra lucro/caixa a reter. Resultado medido: so' 1 grupo
  (`G-RWA-transport-4070`) reteve 146,7104 em 90 d; comprados 0,2514 x baixados
  1.067,6924 (0,0235%, pior que os 1,02% da R8.3). Diagnostico: desenho
  (cadencia) errado, nao violacao de conservacao (0 violacoes, soma-zero).
  **Correcao da iteracao 2:** a retencao passa a ser DIARIA, no fiscal do grupo
  ANTES do dividendo do dia.
- **Ponto/cadencia (iteracao 2):** em `phase_fiscal`, todo dia, para cada grupo
  com `rework.fleet_acquisition` + `rework.fleet_entities` ON, ANTES do
  dividendo do dia: retem `min(falta_para_o_alvo, kFleetCapexReserveShareMax x
  lucro_do_dia)` e o dividendo do dia sai do que resta. Mesma flag
  `rework.fleet_acquisition` (default false, exige `fleet_entities` +
  `fleet_freight`); OFF bit a bit igual ao caminho anterior (sonda 10 d com
  trajectory/status/save identicos ao pin).
- **Alvo rolling da reserva:** `alvo[grupo] = soma(baixas_do_mes_anterior[modal]
  x preco_ancora[modal])` sobre os pools do grupo dono. `prev_month_baixas` e'
  rolado de `month_baixas` na virada do mes (dia > 1 e `dia % 30 == 1`, em
  `phase_fleet`) e o contador corrente zera; as baixas do mes sao o atrito
  mensal `kFleetAttritionMonth` registrado por pool em `phase_fleet` no dia
  multiplo de 30. No 1o mes (`dia <= 30`) o alvo usa as baixas do mes corrente
  ate aqui ou, antes do atrito mensal, a **estimativa pelo wear declarada**
  `max(0, pool.vehicles) * kFleetAttritionMonth`. `preco_ancora` = menor
  `market.price * competitiveness(nacao)` entre cidades vendedoras do bem do
  modal (mesma porta da compra R8.3: `truck`/`cargo_ship`/`cargo_plane`; sem
  vendedor = 0, I6).
- **Teto e dia:** `lucro_do_dia = max(0, profit_total - base_do_dia_anterior)`;
  a base e' atualizada todo dia para todos os grupos (a chave de save
  `groups[*].fleet_month_profit_base` do v54 e' mantida como base diaria).
  Teto `kFleetCapexReserveShareMax = 0.20` do lucro DO DIA; a retencao nao
  designa caixa que nao existe (limitada ao payout do dia e ao caixa livre).
- **Campos/contabilidade:** `Group::fleet_capex_reserve` (`Money`, ticks; folha
  nominal `groups[*].fleet_capex_reserve`, role=stat no manifesto
  `money_paths.json`+`money_io.cpp`) e `FleetEntity::month_baixas` /
  `prev_month_baixas` (unidades fisicas). Save **v54** aditivo so com ON
  (campos novos em `groups[*]` e `fleet_entities[*]`; OFF sem chaves novas).
  Reter so marca destinacao (soma-zero, nao cria caixa novo: dinheiro segue em
  `group.cash`); gastar usa a MESMA porta da compra (`pay_cash_money`). Status
  de grupo (`get_groups`/`get_group`) publica `fleet_capex_reserve` SO com ON
  (leitura).
- **Dividendo/compra:** o dividendo do dia e' reduzido EXATAMENTE pelo valor
  retido (o caixa reservado fica protegido dos dividendos seguintes):
  `group.distributable -= reserve_add` e `payout -= reserve_add`.
  `fleet_acquisition_step` gasta DA RESERVA primeiro e depois do caixa livre,
  mantidos os limites 10% (`kFleetBudgetShare`) e 4 veiculos/pool/dia. **Avaliacao
  do limite de 4 veiculos/pool/dia:** a frota de 178.305 veiculos em 537 pools
  sofre 0,2%/mes = ~357 baixas/mes = ~12 baixas/dia globais (media ~0,022
  baixas/pool/dia); nenhum pool individual precisa de mais de 4/dia (maior
  pool real no gate: `G-CHN-transport-1303` com 28.440,67 caminhoes ->
  1,896 baixas/dia < 4; navio CHN 0,095/dia e aviao CHN 0,010/dia), logo o
  teto de 4/pool/dia tem folga e nao e' o gargalo.
- **Destino na morte/estatizacao:** nao existe remocao de `Group` no nucleo
  (`ws.groups` so cresce/recarrega); reserva e' designacao dentro de
  `group.cash` e nao um caixa paralelo. Grupo nacionalizado (`state_owned`)
  mantem a reserva/caixa no proprio grupo, nao paga dividendo nem acumula
  reserva nova; pool orfao/sem grupo dono nao gasta reserva de ninguem (I6).
  No reset/load sem o grupo o campo desaparece com ele e `money_total` nao
  muda (nenhum credito de reserva a terceiro).

### R8.4 iteracao 2: build, sonda OFF, gate 90 d ON e resultado (16/12/2026)

- **Testes C++:** `test_fleet_acquisition.cpp` ajustado ao fluxo diario (+1
  caso): retencao diaria `min(falta_alvo, 20% do lucro do dia)`, dividendo do
  dia reduzido exatamente, base diaria avancando, alvo rolling rolando
  `month_baixas` para `prev_month_baixas` na virada (dia 31) e mantendo o alvo
  do mes anterior, OFF inerte (sem chave `prev_month_baixas`), save v54
  round-trip com `prev_month_baixas`. Suite completa `sim_unit_tests`
  **796/796 casos e 53.366/53.366 assercoes, exit 0** (filtro `*R8.4*`:
  6/6 casos, 103/103 assercoes).
- **Build RELEASE** (`gdextension/build-release -j 4`, exit 0): DLL
  `economy_gdextension.windows.template_release.x86_64.dll` 6.558.720 B,
  mtime `16/12/2026 16:28:43`, SHA-256
  `C7ADE8655237CCA6B089CCA8257534C03B98A496377CBCE160C76693B03D0A19`.
- **Sonda OFF 10 d** (`G:/opengs_tmp/r8/r84b_off10.json`, `OGS_THREADS=2`,
  `run_locked`, `.err` 0 B, pico 3,64 GB): `gate_ok=true`, 10/10 d, 0
  violacoes/travados/falencias; `trajectory_sha256
  5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52` e
  `status_sha256 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174`
  identicos ao pin novo pos-flour; `save_sha256
  faa48c7b8d8111b98b628be4275f499e7579bf6ae92fbf1f662d056c66971a80` (v54,
  identico ao save v54 provado no pin; OFF nao emite chave nova). Prova v54
  re-executada (`prove_v54b.js` sobre `r84b_off10_snapshot_canon.json`):
  `save.version=54`, sem `fleet_entities`/`fleet_freight`/`fleet`, sem
  `fleet_capex_reserve`/`fleet_month_profit_base`/`fleet_capex_total` em 5053
  grupos; trocando so `save.version` 54->53 reproduz `28dedb8e...` byte a byte.
- **Gate 90 d ON** (`G:/opengs_tmp/r8/r84b_on90.json` + `r84b_on90_check.json`,
  args canonicos com `--fleet-entities=1 --fleet-freight=1
  --fleet-acquisition=1`, `.err` 0 B, wall 672,37 s, pico 4,14 GB): **ACEITE
  OK** - `gate_ok=true`, 90/90 d, `invariant_violations=0`
  (`invariant_daily_delta_ticks_max_abs=0`), `stalled_days=0`,
  `bankruptcies=0` (servico 0), `bank_money_reconcile.ok=true` (residual
  8,94e-8, posttick_min 0), `balance.invariant.ok=true` (`cash_residual=0`,
  `financial_sum=4,715e-4`), `money_start 6.524.415.982,90 ->
  money_end 6.688.080.971,96`, `drift 0,025085`, `trajectory_sha256
  30b4a32cb5f9c6edc72bdef23cf11e2ecf788766d4507d21bb9696ed1e4c7a8b`.
- **Reserva diaria (trace read-only `groups[*].fleet_capex_reserve`):** total
  add **3.263,9756** = gasto **2.702,1833** + saldo **561,7923**
  (conservacao exata); 43 dias com add, 51 com gasto; pico de saldo 584,1099
  em 2 grupos; apenas **2 grupos** tiveram reserva (`G-RWA-transport-4070`,
  43 dias de add e 51 de gasto; `G-IRN-transport-2521`, 1 dia de add no mes
  3). Por mes: mes 1 (d1-30) add 0 / gasto 0 / saldo 0; mes 2 add **1.608,6712**
  / gasto **1.112,2069** / saldo 496,4643 (so' RWA, 17 dias de add e 21 de
  gasto); mes 3 add **1.655,3044** / gasto **1.589,9764** / saldo 561,7923
  (RWA + IRN, 26 dias de add e 30 de gasto). A resposta diaria funciona onde
  ha alvo: o RWA adiciona/gasta repetidamente dentro do mes (o mensal so'
  retinha no dia 60/90). A reducao do dividendo do dia e' feita em ticks
  (`payout -= reserve_add`, `distributable -= reserve_add`) e coberta pelo
  teste C++; no trace, todos os 44 grupo-dias com add foram limitados pelo
  caixa disponivel (residual vs 0,8 x distribucivel negativo, como no gate
  mensal), entao `pago + add = payout pre-reserva do dia`, sem violacao de
  conservacao.
- **Criterio de renovacao - NAO ATINGIDO:** comprados **1,6950** x baixados
  **1.067,6964** (**0,1588%**; r83 10,9251 = 1,02%; r84 mensal 0,2514 =
  0,0235%); capex **2.702,1833** em 1 grupo (r83 15.857,4073 em 31 grupos;
  r84 389,535 em 1 grupo); capacidade instalada 21.445.785 ->
  21.317.409,73 t/dia (**-0,5986% em 90 d**, ~-2,4%/ano; meta +-1%/ano nao
  atingida). **ONDE empacou (medido, sem re-iterar):** a **oferta de veiculos
  no mercado domestico** e a definicao do preco-ancora (exige cidade vendedora
  com `market.stock > 0`). No d90 o mercado global tinha estoque de `truck`
  0,0746 t, `cargo_ship` 1,1735 t e `cargo_plane` 0; vendas do dia `truck`
  0,0357 t (demanda igual), `cargo_ship`/`cargo_plane` 0, contra ~11,9
  baixas/dia necessarias (0,2%/mes de 178.305 veiculos /30). Sem vendedor com
  estoque, `preco_ancora = 0` -> `alvo = 0` para a maioria dos grupos/pools
  (so' RWA e IRN tiveram vendedor domestico com estoque em algum dia); e a
  compra nao pode ocorrer sem estoque real. O teto de 4 veiculos/pool/dia nao
  e' o gargalo (maior pool CHN: 1,896 baixas/dia; 537 pools, media 0,022/dia)
  nem a cadencia diaria (RWA adicionou/gastou em dezenas de dias). Proxima
  decisao e' do dono: oferta/producao de `truck`/`cargo_ship`/`cargo_plane`
  ou outra regra de preco/mercado de veiculos (ex.: permitir preco sem
  estoque ou compra externa) - fora desta correcao de desenho.
- **Nota 10.1-E (comida):** `food_gate_v2` ON **22/179** (media 0,96685, mediana
  1, pior TWN 0,30896) x OFF de referencia `r82_off90` 24/179 (media 0,96205,
  pior TWN 0,2992; ON\OFF `{SOM}`, OFF\ON `{LCA,UGA,VCT}`); contra `r84_on90`
  (23/179) ON\OFF `{SOM}`, OFF\ON `{PAN,UGA}`. Sem OFF 90 d do mesmo HEAD
  nesta rodada leve; equivalencia OFF pelo 10 d identico ao pin.

### R8.5 Sinal de demanda de reposicao da frota a industria (desenho; numeracao da instrucao)

> Numeracao: esta e' a "R8.5" da instrucao (sinal de demanda da frota a industria), distinta do "R8.5 Visual do comercio" e do "R8.4 Comboios por tipo de carga" da tabela original (secao 5). Tarefa exclusivamente documental: zero build/codigo.

- **O SINAL (item 1):** demanda de reposicao da frota = baixas recentes x necessidade, em t/dia (1 t = 1 veiculo; `goods.json` `truck`/`cargo_ship`/`cargo_plane`), por nacao x bem. Fonte: `ws.fleet_pools` (R8.1) e `FleetEntity::prev_month_baixas`/`month_baixas`
  (R8.4, save v54, `sim_types.h:1373-1378`). `baixas_recentes[pool] = prev_month_baixas` com `ws.day > 30`; no 1o mes (`dia <= 30`) usa a mesma estimativa declarada da reserva, `max(month_baixas, vehicles * kFleetAttritionMonth)` (`fleets.cpp:906-913`),
  somada por (nacao, modal) em ordem determinista de id do pool. Necessidade declarada = 1 veiculo por baixa (1 t); fluxo diario `S[nacao, bem] = sum(baixas_recentes) / 30` (mes de `kFleetAttritionMonth`/`dia % 30`), sem multiplicador inventado.
- **PUBLICACAO NO CANAL EXISTENTE (item 1):** SOMENTE como ancora exogena do MESMO `potential_demand` (`potential_demand.cpp::potential_demand_for_city`, `final_anchor` 74-131, antes de `out = final_anchor`/propagacao BOM 134-184),
  alocada na `FleetEntity::base_city` do pool (`ws.city_lookup`; base_city ausente/invalida = ausencia declarada, I6, sem realocar por palpite). Veiculos nao tem categoria de POP em `needs.json` (`institutional.vehicle_fleet`, 228-235, e' lista de consumo, nao ancora per-capita),
  logo o potencial de veiculos hoje e' 0; o sinal entra por essa porta, propaga aos insumos via `recipes.json` (1953-2140: truck/chassis/engine/tires/batteries, cargo_ship/naval_hull, cargo_plane/fuselage) com o desconto e o cap 1,0x ancora existentes (`AiBrainParams::potential_*`, `ai_brain.json:48`)
  e chega ao piso da IA (`ai_view.cpp::apply_potential_floor` 42-87, chamado em `snapshot_ai_view:172`; `row.desired += gap`, `row.shortage += gap`, 77-82). NUNCA canal paralelo: sem fila/sinal/B2B proprio (`b2b_posted_t`/`b2b_posted_window`, secao 17.15, seguem so cobertura);
  `PotentialDemandCache` (`potential_demand.h:62-76`, `ai_phase.h:297`) recebe a assinatura do sinal em `potential_demand_cache_stale` (217-244) para invalidar entre recalculos.

- **ONDE ENTRA / DECISAO DO INVESTIDOR (item 2):** ponto unico = a ancora em `potential_demand_for_city` acima, a mesma `cache.values[cidade][produto]` que `snapshot_ai_view`/`apply_potential_floor` injeta em `view.markets[]`.
  O cerebro industrial ja le o piso: grupo em `ai_group.cpp::GroupDay::append_candidate` (`ai_market(view,...,kAiShortage/kAiDesired)` 1080-1082; nota do piso 1093-1097; candidato 1246-1261; execucao `GroupApplier::recheck/execute` 1385-1583 -> `ai_emit_group_invest` 1570)
  e privado em `ai_private.cpp` (shortage da view 523-525; `try_template` 602+). Abertura de fabrica de veiculo: o candidato de grupo/privado enxerga `shortage/desired` do piso e abre obra pela via existente, com a receita `truck`/`cargo_ship`/`cargo_plane` de `recipes.json`.
  Barreira a tratar: o guarda `real_gap` de `ai_group.cpp:1098-1111` exige shortage/venda/desired reais ou cidade-semente sem capacidade; com a flag ON o sinal da frota conta como demanda real para os 3 bens de veiculo (mesma ancora, sem fonte paralela), senao o piso so atuaria na cidade-semente.
  Expansao de planta existente: `industry_investment.cpp::industry_investment_monthly` le hoje o mercado real (`industry_unmet_share` 430-432, `entry_gate` 1071-1077, `project_capacity(market.shortage,...)` 1085-1086) e o sinal C-REOPEN real (`refresh_reopen_downstream_signal` 148-225);
  com ON a MESMA ancora da frota entra nessa leitura para os 3 bens (fonte unica `PotentialDemandCache`, nao segundo sinal), e o pedido real segue postado por `fleet_acquisition_step` (`base_market.desired/effective`, `fleets.cpp:1085-1094`) e pelo legado `fleet_buy_core` (`fleets.cpp:685-690`).

- **FLAG (item 3):** nova `rework.fleet_replacement_signal` em `data/definitions/economy/rework.json`, default **false**, lida por `definitions_loader.cpp` no mesmo padrao de `fleet_acquisition` (1091-1146); exige `rework.fleet_acquisition` ON (que ja exige `fleet_entities` + `fleet_freight`);
  sem ela a config e' recusada com erro visivel (`fleet_replacement_signal_config_error`) e a flag fica desligada. OFF bit a bit: nao calcula ancora, cache/stale sem assinatura nova, status e save sem chave nova (sem bump; se a assinatura do cache for persistida aditivamente so com ON, bump declarado conforme I7).

- **DINHEIRO (item 4):** o sinal e' 100% leitura: nao move `Money`, nao cria caixa, folha nova ou destinatario. A producao resultante usa os fluxos existentes de fabrica/mercado; a compra resultante usa o fluxo da R8.3 (`fleet_acquisition_step`: `pay_cash_money` do grupo -> `firm_receive_money` do vendedor, soma-zero em ticks, `fleets.cpp:1141-1189`) com a reserva da R8.4 (`groups[*].fleet_capex_reserve`).
  Nenhuma folha nova em `money_paths.json`/`money_io.cpp` nesta leva; se alguma implementacao mover dinheiro novo, atualiza manifesto + espelho compilado no mesmo commit e roda `money_paths_complete`.

- **GATE / CRITERIOS (item 5):** OFF 10 d: `trajectory_sha256`/status/save identicos ao pai. ON 10 d: 0 violacoes de conservacao, 0 travados, 0 falencias novas, 1 vs 8 threads identicos.
  ON 90 d contra a base R8.4 do mesmo HEAD: producao+vendas de `truck`/`cargo_ship`/`cargo_plane` sobem e o estoque de mercado deixa de ser 0,0746/1,1735/0 t (R8.4 d90); renovacao = `veiculos comprados / baixas >= 80%` em 90 d (se nao atingir por rampa de obra/cadeia de insumo, declarar a decomposicao medida e mover o alvo para 365 d, explicitamente);
  capacidade instalada `fleet.capacity_tons` tendendo a +-1%/ano (criterio da secao 6 item 7; R8.4 fechou -0,60% em 90 d, ~-2,4%/ano); `food_gate_v2` sem regressao nao explicada (mesma nota 10.1-E: diferenca pequena explicada por realocacao, nunca sem mecanismo); `money_paths_complete` verde e zero folha nova.

- **RISCOS / PERGUNTAS ABERTAS (item 6):** (a) sobre-producao oscilante: a ancora e' fluxo mensal defasado (`prev_month_baixas`) e pode abrir fabricas alem das baixas; mitigacao: cap 1,0x ancora, cache mensal, guarda `real_gap` e medir producao/baixas e dias de estoque no gate 90/365 d; decidir se o sinal usa media movel ou so o mes anterior.
  (b) Quem compra primeiro: pools da frota (R8.3, com reserva R8.4) vs compra legada de veiculos (so roda com `fleet_acquisition` OFF; `arrival.cpp:182-218` pula o legado de veiculos com ON, combustivel/pecas seguem legados) e vs consumo institucional `vehicle_fleet` (`needs.json:228-235`); falta regra declarada de prioridade/racionamento se ambos demandarem.
  (c) Semente dia 0 de fabricas de veiculos precisa de ajuste? `bootstrap_industry.json` nao lista truck/cargo_ship/cargo_plane e `goods_production_2026.json` nao tem os 3 bens; decidir se o bootstrap ganha semente propria ou se o cerebro constroi a partir do dia 0 (a estimativa por wear ja da ancora > 0 no dia 1).
  (d) A ancora em `potential_demand_for_city` tambem alimenta `potential_demand_world` (`bootstrap.cpp:137-209`, semente fisica A): declarar se o sinal e' excluido do uso A (parametro) ou incluido. (e) Aviao sem perna (`air_legs_emitted == 0`, R8.0): decidir se a ancora de `cargo_plane` fica ativa ou e' suprimida ate a perna aerea voltar.
  (f) A cidade-base unica do pool concentra a ancora da nacao: confirmar no gate se a fabrica nasce na cidade certa ou se a ancora deve ir para a cidade do mercado comprador, sem inventar rateio.

#### R8.5 etapa 1 - implementacao (16/12/2026)

**Estado:** implementada atras de `rework.fleet_replacement_signal` (default **false** em `data/definitions/economy/rework.json` e `definitions_loader.cpp`), exige `rework.fleet_acquisition` ON (que ja exige `fleet_entities` + `fleet_freight`); sem ela a config e recusada com erro visivel (`fleet_replacement_signal_config_error`) e a flag fica desligada. Regra unica `fleet_replacement_signal_resolve` em `potential_demand.cpp` (loader e testes). `get_rework_params` publica o bloco so ON/erro. OFF bit a bit: sem ancora, sem assinatura nova no cache, sem chave nova de status e **sem bump de save** (sinal e derivado de `prev_month_baixas`/`month_baixas` que ja persistem; nenhuma folha nova em `money_paths.json`).

**Sinal:** `potential_demand.cpp::fleet_nation_signals` le `ws.fleet_pools` em ordem determinista de id do pool, soma baixas recentes por (nacao, modal) e divide por 30 dias (`t/dia`) em `truck`/`cargo_ship`/`cargo_plane` usando os indices `ws.fleet_product_*` (1 veiculo = 1 t). `ws.day > 30` usa `prev_month_baixas` como esta (media mensal natural declarada pelo orquestrador; sem segundo filtro). No 1o mes (`dia <= 30`) usa `max(month_baixas, veiculos * kFleetAttritionMonth)`, a estimativa declarada da reserva. Aviao sem perna fica fora do escopo desta leva, mas o sinal de `cargo_plane` existe (a demanda existe).

**Rateio (decisao do orquestrador):** a ancora da nacao e DISTRIBUIDA entre as cidades da nacao proporcional a `simulation_population` (peso positivo, ordem estavel do vetor de cidades), e nao concentrada na `base_city` do pool; nacao sem populacao positiva fica sem alocacao (ausencia declarada, I6). `fleet_replacement_signal_grid`/`fleet_replacement_city_anchor` sao a derivacao unica consumida por `potential_demand`, `ai_view` e `industry_investment`.

**Potential/IA:** a ancora entra no `final_anchor` de `potential_demand_for_city` antes de `out = final_anchor`/propagacao BOM (sujeita ao desconto e ao cap existentes). `potential_demand_world` (uso A, semente fisica dia 0) passa `include_fleet_signal = false`: a semente dia 0 fica INTOCADA (decisao do orquestrador; o gate mede a resposta endogena). `apply_potential_floor` aplica o piso como antes e, com ON, soma a MESMA ancora de cada cidade aos campos `real_shortage`/`real_desired` dos 3 bens de veiculo: o guarda `real_gap` de `ai_group.cpp` passa a contar o sinal como demanda real (sem fonte paralela); o privado ja le `shortage/desired` da view com o piso. `PotentialDemandCache` ganha `fleet_signal`/`fleet_signal_signature` (runtime, nao persistido; load com ON recalcula o cache sem bump) e `potential_demand_cache_stale` invalida por flag/assinatura + as regras existentes.

**industry_investment:** `industry_investment_monthly` le a mesma ancora por cidade (`fleet_replacement_city_anchor`) e, para os 3 bens de veiculo, usa `shortage + ancora`/`max(desired,demand) + ancora` em `industry_unmet_share`/`entry_gate`/`project_capacity` e no `downstream` (o anchor existe = ha demanda); `refresh_reopen_downstream_signal` marca o bem da nacao com ancora > 0 e o bloco de reabertura C-REOPEN soma a ancora de `demand`/`own_shortage`. OFF cai no caminho identico (`fleet_anchor_qty == 0`). Nenhum `Money` movido, nenhum caixa/folha/destinatario novo; a compra resultante segue a R8.3/R8.4 existentes. Prioridade frota-primeiro e a da R8.3 (decisao do orquestrador).

**Testes:** `gdextension/tests/test_fleet_replacement_signal.cpp` (5 casos / 86 assercoes no filtro `*R8.5*`: sinal = baixas/30 por nacao/modal + rateio por populacao; ancora no potential da cidade certa + propagacao BOM + `potential_demand_world` sem sinal; piso da IA/`real_gap` sobem com ON e cache invalida por flag/assinatura; OFF inerte com potential identico ao baseline; config recusada sem `fleet_acquisition` na regra unica e guarda no nucleo). `tools/rework_defaults_test.gd` ganhou as provas de recusa/aceite do loader.

#### R8.5 etapa 2 - build, sonda OFF, baseline OFF 90 d e gate 90 d ON (16/12/2026)

- **Harness:** `tools/c1_world_ai_365.gd` ganhou `--fleet-replacement-signal=0/1` / `OGS_C1_FLEET_REPLACEMENT_SIGNAL` (commit `d0cc3496`), mapeando para `rework_params["fleet_replacement_signal"]`. Ambiente: `-j 4`, `OGS_THREADS=2`, `run_locked`, limite 6 GB, nada em `C:`.
- **Build RELEASE** (`gdextension/build-release -j 4`, log `G:/opengs_tmp/r85_release_build.log`): exit 0; DLL `economy_gdextension.windows.template_release.x86_64.dll` 6.582.784 B, mtime `16/12/2026 21:00:43` (posterior ao commit `d0cc3496` de `20:58:12`), SHA-256 `5B39AEC6A2CAA58717C5615DBC7C6AD2615BD990E44D91840E966B8414699C10`.
- **Sonda OFF 10 d** (`G:/opengs_tmp/r8/r85_off10.json`, `.err` 0 B, pico 4,32 GB, wall harness 40,65 s / wrapper 161,2 s): `gate_ok=true`, 10/10 d, 0 violacoes/travados/falencias, `hash_gate_failed=false`; `trajectory_sha256 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52` e `status_sha256 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174` IDENTICOS ao pin novo pos-flour; `save_sha256 faa48c7b8d8111b98b628be4275f499e7579bf6ae92fbf1f662d056c66971a80` (v54). **Prova v54** (`prove_v54b.js` sobre `r85_off10_snapshot_canon.json`): `save.version=54`, sem `fleet_entities`/`fleet_freight`/`fleet`, sem `fleet_capex_reserve`/`fleet_month_profit_base`/`fleet_capex_total` em 5053 grupos; trocando so `save.version` 54->53 reproduz `28dedb8e347499edb97c11b5d521782775146e348dd7ff3c944f2bff20d6ccfe` byte a byte.
- **Baseline OFF 90 d no mesmo HEAD** (`G:/opengs_tmp/r8/r85_base_on90.json`, 3 flags de frota, sinal OFF, `--goods-diag=truck,cargo_ship,cargo_plane,fertilizer,phosphate,gas`, `.err` 0 B, pico 5,57 GB, wall harness 585,5 s / wrapper 686,5 s): `gate_ok=true`, 90/90 d, 0 violacoes/travados/falencias, `bank_money_reconcile.ok=true` (residual 8,94e-8); `trajectory_sha256 30b4a32cb5f9c6edc72bdef23cf11e2ecf788766d4507d21bb9696ed1e4c7a8b` **IDENTICO ao `r84b_on90`** (prova de que o sinal OFF segue inerte em 90 d com as 3 flags de frota ON; baseline para comparar producao/vendas/estoque de veiculos). `food_gate_v2` OFF 22/179 (media 0,96685, mediana 1, pior TWN 0,30896).
- **Gate 90 d ON** (`G:/opengs_tmp/r8/r85_on90.json` + `r85_on90_check.json`, 4 flags de frota `--fleet-entities=1 --fleet-freight=1 --fleet-acquisition=1 --fleet-replacement-signal=1`, `.err` 0 B, pico 4,30 GB, wall harness 622,0 s / wrapper 692,1 s): **ACEITE OK** - `gate_ok=true`, 90/90 d, `invariant_violations=0` (`invariant_daily_delta_ticks_max_abs=0`), `stalled_days=0`, `bankruptcies=0` (servico 0), `bank_money_reconcile.ok=true` (residual -2,98e-8, posttick_min 0), `balance.invariant.ok=true` (`cash_residual=0`, `financial_sum=4,828e-4`), `money_start 6.524.415.982,90 -> money_end 6.680.813.336,61`, `drift 0,023971`, `trajectory_sha256 01c4abc2ff05bd9a5ac24f524fa2aeb276b8f525ab3dd0efd635d12dbea38b9f`.
- **Industria (ON x baseline OFF do mesmo HEAD, `goods_diag` avg30 e dia 90; 1 veiculo = 1 t):**
  - `truck`: capacidade avg30 **14,8963 x 2,6724 t/dia (+457,4%)**; d90 19,4974 x 2,6706 (+630,1%); nacoes com capacidade 3 (MDG, RWA, KHM) x 1 (RWA); output avg30 **0,03734 x 0,03356 (+11,3%)**; oferta avg30 0,03735 x 0,03356 (+11,3%); vendas avg30 **0,03770 x 0,03359 (+12,2%)**; estoque d90 **0,07594 x 0,07456 t (+1,85%)**; 3 edificios privados em d90 x 1.
  - `cargo_ship`: capacidade avg30 **1,9896 x 6,3304 (-68,6%)**; d90 1,9867 x 6,2984; nacoes 1 (TLS) x 2 (IRN, PER); 1 edificio `foreign:G-USA-transport-4842@USA` x 2 nacionais (IRN, PER); output/oferta avg30 **0 x 0,03912 (-100%)** (baseline produziu 1,1735 em d84-85, sem venda); vendas 0/0; estoque d90 **0 x 1,1735 t**.
  - `cargo_plane`: capacidade avg30 **2,4106 x 0,8994 (+168,0%)**; d90 2,5922 x 0,9970; nacoes 3 (MEX, TLS, GUY) x 2 (CHE, GUY); 3 edificios em d90 x 2; output/oferta/vendas/estoque 0 nos dois (sem producao ainda).
  - **Total 3 bens:** capacidade avg30 **19,2965 x 9,9022 (+94,9%)**; capacidade d90 24,0763 x 9,9660 (+141,6%); edificios de veiculos 7 x 5 (truck 3x1, plane 3x2, ship 1x2); output avg30 **0,03734 x 0,07268 (-48,6%)**; vendas avg30 **0,03770 x 0,03359 (+12,2%)**; estoque d90 **0,07594 x 1,24805 t (-93,9%)**. Investimentos da IA 145 (privado 29 / grupo 116) x 140 (30/110); herd max 3 nos dois; bootstrap 288 plantas nos dois. **Leitura:** a industria abriu/expandiu plantas de veiculo (capacidade instalada +94,9% avg30 / +141,6% d90, sobretudo truck e cargo_plane), mas a producao/oferta/estoque NAO subiram no agregado dos 3 bens: `cargo_ship` perdeu as 2 plantas do baseline e parou de produzir, `cargo_plane` ainda nao produz e `truck` subiu (+11,3% output, +12,2% vendas, +1,85% estoque). A producao efetiva acompanha as compras da frota (2,3908 veiculos em 90 d): a capacidade de truck de 19,4974 t/dia opera a 0,18% (0,0357/19,4974) porque a demanda efetiva de compra ainda e pequena.
- **Renovacao da frota - NAO ATINGIDO:** ON comprados **2,3908** x baixados **1.067,6989** (**0,2239%**; baseline 1,6950 = 0,1588%; r83 10,9251 = 1,02%). Compras por mes (trace read-only de `get_fleet`): mes 1 (d1-30) 0; mes 2 1,2599; mes 3 1,1309 - **nao cresce mes a mes** (plateau de ~0,36-0,41/10 d); portanto nao se justifica por rampa de obra em horizonte maior: a aquisicao segue limitada a **2 grupos** com reserva/preco-ancora (RWA capex 2.736,5643; MDG 983,6024; total 3.720,1667 = `fleets_capex` diff 0, +37,7% vs 2.702,1833 do baseline) e a producao acompanha as compras efetivas. Capacidade da frota 21.445.785 -> 21.317.427,06 t/dia (**-0,5985% em 90 d**; baseline -0,5986%; ~-2,4%/ano; meta +-1%/ano nao atingida); veiculos 178.305 -> 177.239,6919; delta -1.065,3081.
- **Food gate (Nota 10.1-E):** `food_gate_v2` ON **24/179** (media 0,96891, mediana 1, pior SDN 0,36937) x baseline OFF mesmo HEAD **22/179** (media 0,96685, mediana 1, pior TWN 0,30896; ON\\OFF `{GRD,UGA}`, OFF\\ON vazio); baseline OFF igual ao `r84b_on90` (22/179) e `r82_off90` 24/179. Nenhuma regra de comida/comercio alterada; a diferenca de 2 nacoes no limiar vem com media e pior pais melhores e e atribuida a divergencia de trajetoria pela abertura/expansao de plantas de veiculo (sem causalidade pais a pais).
- **Conservacao/folha:** 0 violacoes, reconcile ok, balance ok; sem codigo C++ novo nesta etapa, sem folha nova em `money_paths.json` (coberto pela suite 801/801 da etapa 1). Sem UI/i18n/`decisions.json`/`project.godot`; `rework.json` `fleet_replacement_signal` segue false.

#### R8.5 iteracao 2 - sinal de reposicao chega ao planejamento de producao (16/12/2026)

**Diagnostico (G:/opengs_tmp/r8/r85_diagnosis.md):** `production_day.cpp` planejava os veiculos por `sold_prev` (com vendas historicas ~0, a planta produzia 0,18% da capacidade mesmo com a capacidade nova do investimento); `fleet_acquisition_step` comprava somente estoque domestico existente. A ancora R8.5 chegava apenas a `potential_demand`, `ai_view` e `industry_investment`.

**(a) Producao (implementado atras da MESMA flag `rework.fleet_replacement_signal`):** em `phase_production` (`gdextension/src/sim/blocks/production/production_day.cpp`), com a flag ON, para os 3 bens de veiculo (`ws_.fleet_product_truck`/`_ship`/`_plane`) o alvo de producao passa a considerar `max(sold_prev, ancora de reposicao da nacao rateada entre as plantas do bem)`. A ancora nacional e' a MESMA publicada pelo `potential_demand` (`potential_demand.cpp::fleet_replacement_nation_product`, t/dia); o rateio entre as plantas do bem na nacao e' proporcional a capacidade instalada, via mapa local `fleet_nation_capacity` (soma de `capacity_by_city_product` por nacao x bem de veiculo, sem DADO novo). O alvo resultante e' `target = max(target, anchor_city)` antes do clamp/capacidade (nao desconta estoque: a reposicao e' fluxo de demanda). **Vale SO para os 3 bens de veiculo com a flag ON; nenhum outro bem muda** (o bloco nao executa para outros produtos) e **OFF e' bit a bit identico** (o mapa e o bloco nem sao executados). Sem `Money` novo, sem folha nova e sem bump de save.

**(b) Compra da frota (avaliada, NAO mexida):** `fleet_acquisition_step` (`gdextension/src/sim/blocks/logistics/fleets.cpp`) ja itera TODAS as cidades da nacao do pool (`cities_by_nation`), le `market.stock`/`market.price` de cada mercado local (ordenado por preco e indice de cidade) e paga do caixa do grupo ao vendedor (soma-zero em `Money`; `market.stock` debita, `seller.revenue_by_product` credita). O estoque nacional flui naturalmente para esses mercados pelo comercio/mercado existente; NAO existe trava artificial domestica-local na compra (nao ha filtro por `base_city`). Portanto nao houve alteracao de codigo nesta frente. **Peca futura declarada:** compra por encomenda/contrato ou importacao internacional (hoje vendedores sao so da nacao do pool; 174+ nacoes sem planta domestica nao tem canal de compra) fica para leva propria, fora desta iteracao.

**(c) Testes:** `gdextension/tests/test_fleet_replacement_signal.cpp` ganhou 2 casos (`R8.5 iteracao 2: ...`): (1) com ancora > 0 e flag ON a producao dos 3 bens sobe exatamente para a ancora nacional rateada entre as plantas do bem (truck 1 t/dia na nacao com plantas 60/40 -> 0,6 + 0,4; ship 0,5; plane 0,1); outro bem (`spare_parts`) fica identico ON x OFF; (2) OFF e' inerte (pool com baixas vs zero baixas bit a bit) e flag ON com ancora zero nao muda nada. Filtro `*R8.5*`: 7 casos / 148 assercoes; suite completa `sim_unit_tests` **803/803 casos e 53.514/53.514 assercoes, exit 0**. Build unitario e Release `-j 4` exit 0; DLL release 6.583.296 B, SHA-256 `15C07B86B1638A3E54D3E81C799ADDE17DEACCBF820CBDC326DFA4B3AA050092`.

**Sondas (ambiente leve: `-j 4`, 1 build, `run_locked` 6 GB, `OGS_THREADS=2`, nada em C:):**
- **OFF 10 d** `G:/opengs_tmp/r8/r85b_off10.json` (`.err` 0 B, pico 3,54 GB, wall 113,1 s): `gate_ok=true`, 10/10 d, 0 violacoes/travados/falencias; `trajectory_sha256 5e1dde01465145c4345a84c3dcfc90a70f8017873ba4a728f6a33c9035f4ab52` e `status_sha256 8b74135ffcd2770bf16ac481247efac05873b19469674a5bf3d3b5ab423e2174` IDENTICOS ao pin; `save_sha256 faa48c7b8d8111b98b628be4275f499e7579bf6ae92fbf1f662d056c66971a80`.
- **Gate 90 d ON** `G:/opengs_tmp/r8/r85b_on90.json` + `r85b_on90_check.json` (4 flags de frota, `.err` 0 B, pico 4,10 GB, wall 642,1 s): `gate_ok=true`, 90/90 d, 0 violacoes (`invariant_daily_delta_ticks_max_abs=0`), 0 travados, 0 falencias, `bank_money_reconcile.ok=true` (residual -5,96e-8), `balance.invariant.ok=true` (`cash_residual=0`, `financial_sum=5,363e-4`), `money_start 6.524.415.982,90 -> money_end 6.672.830.739,85`, `drift 0,0227476`, `trajectory_sha256 6f07bd750d23e947383070c30de277554c47cb13e4a81c416e650cca71733867`.
- **Criterio de reposicao - AINDA NAO ATINGIDO (bloqueio medido, sem nova iteracao):** `truck` output avg30 **0,04257 t/dia** (mes 1 0; mes 2 0,05032; mes 3 0,04257 - cai), capacidade avg30 12,2920 t/dia (d90 14,2888), output/capacidade 0,35%, vs necessidade mundial de truck ~11,2 t/dia (3 bens ~11,9 t/dia) e vs pedido (~11,9 t/dia): **~0,36% do pedido**. Compras da frota por mes: **0 -> 1,4016 -> 1,3041** (caem no mes 3; total 2,7057), vendas do mercado de truck identicas as compras (sem outro comprador). Renovacao **2,7057 / 1.067,6997 = 0,2534%** (<<80%; baseline 0,1588%; iteracao 1 ON 0,2239%). Capacidade da frota (`fleet.capacity_tons`) **21.445.785 -> 21.317.434,91 t/dia (-0,5985%)**, igual ao baseline (-0,5986%), sem melhora. **Onde empacou (medido):** a ancora de producao e' POR NACAO (mesma do `potential_demand`); as unicas plantas de truck do gate estao em **MDG, RWA e KHM**, cujas frotas de truck somam ~790 veiculos (anchor ~0,053 t/dia no total), enquanto a frota mundial de truck e' ~167.744 veiculos (~11,2 t/dia de reposicao) em nacoes sem planta; a compra da frota so visita vendedores da propria nacao do pool (2 grupos compradores, RWA e MDG). Assim `max(sold_prev, anchor_nation)` fica limitado pelo `sold_prev` domestico ~0,043 t/dia, e a capacidade instalada (12,29 avg30) segue ociosa. Para fechar o circuito e' preciso decidir entre (i) permitir demanda/compra internacional dos produtores (peca futura declarada em (b)) ou (ii) alocar capacidade/investimento nos paises com frota grande (hoje a IA instala so em MDG/RWA/KHM). Nao se itera mais nesta rodada.
- **Food gate (Nota 10.1-E):** `food_gate_v2` ON **27/179** (media 0,95918, mediana 1, pior TTO 0,3000) x baseline OFF mesmo HEAD **22/179** (media 0,96685, mediana 1, pior TWN 0,30896); ON\OFF `{GRD,DMA,VCT,LCA,HTI,PAN}`, OFF\ON `{SOM}`. Nenhuma regra de comida alterada; a diferenca de trajetoria vem do planejamento de producao dos veiculos (alvo/`desired` de insumos de veiculo e consequentemente precos/investimento); com 0 violacoes e reconcile ok, o gate de comida e' diagnostico de limiar e piorou 5 nacoes nesta trajetoria (media -0,0077), registrado sem maquiar.

#### R8.5 iteracao 3 - compra internacional de veiculos pelos pools (canal B2B mundial) (17/12/2026)

**Estado:** implementada atras da MESMA flag `rework.fleet_replacement_signal` (exige `fleet_acquisition`/`fleet_entities`/`fleet_freight` ON e o canal B2B composto ON: `b2b_v1 + national_layer + world_trade`). Save **v55** (bump 54->55 por I7: campo aditivo `in_transit[*].fleet_pool_id` SO' quando nao-vazio; OFF/save comum nao emite a chave). OFF bit a bit inerte (pins 10 d).

**Compra (`fleets.cpp::fleet_acquisition_step`):** pool continua processado por id; vendedores domesticos primeiro (mesma regra R8.3) e SO' se sobrar pedido (`remaining_qty`/`remaining_budget`, os MESMOS limites 4 veiculos/pool/dia e 10% do `spendable_cash`) sobe para a camada MUNDIAL. Usa o MESMO canal B2B dos demais bens: `build_offer_ladder` (escopo `CrossNation`, preco de mercado, `apply_tariff=false`, `supplier_bonus=false`) com o `city_input_demand`/portos das camadas; ordem determinista por menor `preco+frete` (`delivered`) e desempate pelo id da cidade vendedora; `ShipmentParams` identicos a `b2b.cpp` (`FirmOnly`, `cap_by_payable=true`, `check_capacity=false`, `freight_from_unit=true`, `freight_channel=SettleFreight`, `order_freight_from_legs=true`, `respect_food_reserve=port_budget_on()`). Pagamento: o grupo debita pelo `pay_cash_money` (mesma porta R8.3, `Money` em ticks), adianta o CIF ao caixa de firmas da cidade-base do pool (`firm_receive_money`, MESMO `Money`) e `settle_shipment` (mesmo portao de pagamento do B2B) debita o pool, credita o vendedor (`firm_receive`) e o frete pelo `settle_freight` (ModeSpec; com `fleet_freight` ON vai ao grupo dono do pool da nacao vendedora via R8.2, com o MESMO `Money`/imposto na fonte). O adiantado nao consumido (cais/frota/arredondamento) volta ao grupo pelo mesmo caixa (`trade_firm_pay`, soma-zero em ticks). Contadores: `groups[*].fleet_capex_total`/`fleets[*].capex_total` recebem o CIF efetivo e a `fleet_capex_reserve` e' consumida primeiro (mesma regra R8.4). NENHUM sistema paralelo: zero porta/fila/folha nova; nenhuma folha nova em `money_paths.json`.

**Veiculo viaja no embarque legado:** `settle_shipment` cria o `Shipment` em `in_transit` (arrival_day = dia+1, `last_orders` com escopo International, BoP/R3/preco mundial como qualquer bem). O campo aditivo `fleet_pool_id` marca que a chegada entrega os veiculos ao pool dono (`phase_arrival`): soma ao `FleetEntity::vehicles`/agregado nacional (`fleet.trucks/ships/planes`) e incrementa `vehicles_bought_total` + diagnostico `vehicles_bought_abroad_total`; o mercado da cidade compradora NAO e' tocado (o pool ja' pagou o CIF). Pool ausente/save editado cai no destino legado (mercado da cidade) para nao perder massa. `get_fleet()` ganhou (SO' com a flag ON) `vehicles_bought_domestic_total`/`vehicles_bought_abroad_total` (runtime, nao persistidos/digest; OFF sem chave). `tools/c1_world_ai_365.gd` soma os dois no `fleet_acquisition_diag` (`vehicles_bought_domestic_delta`/`vehicles_bought_abroad_delta`).

**Ancora de reposicao na demanda mundial - DECLARACAO:** NAO foi alterado `potential_demand_world` (a semente fisica dia-0 continua com `include_fleet_signal=false`, decisao da etapa 1 preservada). Os produtores veem a demanda internacional pelo canal existente: cada venda internacional grava `sold`/`exported` no mercado/cidade vendedora e o alvo de producao da iteracao 2 (`max(sold_prev, ancora_nacao)`) reage no dia seguinte; `potential_demand`/`ai_view`/`industry_investment` seguem lendo a mesma ancora nacional. A semente dia-0 de produtores reais e' a proxima leva.

**Testes (`test_fleet_replacement_signal.cpp`, filtro `*R8.5*` 12 casos / 233 assercoes):** 5 casos novos - pool sem vendedor domestico compra do exterior com conservacao exata em ticks (grupo paga CIF = bens + frete; vendedor recebe bens; frete vai ao dono R8.2: grupo+imposto = frete; total de dinheiro intacto; caixa de firmas do comprador sem residuo), embarque marcado/serializado e chegada no pool (nao no mercado); domestico-primeiro (estoque domestico cobre tudo = zero embarque; residuo 1 = 1 domestico + 1 internacional); OFF inerte; teto diario 4 + desempate por id + determinismo (digest/save identicos); save v55 round-trip preserva `fleet_pool_id` e a chegada. Suite completa `sim_unit_tests` **808/808 casos e 53.599/53.599 assercoes, exit 0**; asserts de versao 54->55 atualizados em 9 pontos (7 arquivos de teste).

**Sondas (modo leve, -j 4, 1 build release, `run_locked` 6 GB, `OGS_THREADS=2`, nada em C:):** build unitario e Release exit 0; DLL release 6.600.704 B, mtime 17/12/2026 01:24:39, SHA-256 `3A6E264E6DC03241B00070588A435FD5827A7EA3FC35A5A77D09D55E4C8D37E6`. **OFF 10 d** (`G:/opengs_tmp/r8/r85c_off10.json`, `.err` 0 B, pico 3,75 GB, wall 44,4 s): `gate_ok=true`, 10/10 d, 0 violacoes/travados/falencias, `hash_gate_failed=false`; `trajectory_sha256 5e1dde01...` e `status_sha256 8b74135f...` IDENTICOS ao pin; `save_sha256 965c0798b1847b0cfc5849b39c629ec732f58d66d164b8b8fd4ac7ef49525c88` (v55; difere do v54 so' pelo bump + campo opcional ausente). **Gate 90 d ON** (`G:/opengs_tmp/r8/r85c_on90.json` + `r85c_on90_check.json`, 4 flags de frota, `.err` 0 B, pico 4,10 GB, wall 549,9 s): `gate_ok=true`, 90/90 d, `invariant_violations=0` (`invariant_daily_delta_ticks_max_abs=0`), 0 travados, 0 falencias, `bank_money_reconcile.ok=true` (residual -2,98e-8), `balance.invariant.ok=true` (`cash_residual=0`), `money_start 6.524.415.982,90 -> money_end 6.675.996.902,71`, `drift 0,0232329`, `trajectory_sha256 9d4cca25353061b52990f7b9d056882d1270247a28eb5d4b069fbf56fffb9a66`.

**Criterio de gate - PARCIAL / NAO ATINGIDO (sem nova iteracao, decisao da instrucao):**
- Compras domesticas x internacionais (trace 10 d `r85c_on90_trace.jsonl`): **total 4,4235** = **domesticas 0,0065 + internacionais 4,4170** (16 grupos com capex > 0; 14 nacoes importadoras; exportadores MDG 1,4826 e RWA 2,9886; KHM 0). Por mes: m1 (d1-30) 0; m2 (d31-60) 3,9538 (dom 0,0010 / intl 3,9528); m3 (d61-90) 0,4696 (dom 0,0055 / intl 0,4641) - **NAO cresce mes a mes** (cai no mes 3). O pico de compras coincide com o unico periodo de estoque: os pools compram TODO o estoque disponivel todo dia (estoque d90 = 0,05319 t = output/sold do dia).
- Renovacao: **4,4235 / 1.067,6989 = 0,4143%** (> iter2 0,2534%; baseline 0,1588%; << 80%) e sem tendencia mensal crescente.
- Capacidade da frota: `fleet.capacity_tons` 21.445.785 -> 21.317.477,64 t/dia = **-0,5983%** (levemente melhor que -0,6%; baseline OFF -0,5986%; melhora marginal). `capacity_tons_day` do status cai -68,95% por artefato de `busy` no fecho (mesmo efeito ja' documentado).
- Producao de veiculos: `truck` output avg30 0,01840 t/dia (iter2 0,04257) e d90 0,05319 (iter2 0,04147); pico diario **0,6165 t** (d40) no pulso inicial - a producao RESPONDEU as vendas (pulsos d36-d53, ~0,3-0,6 t/dia em dias alternados), mas **colapsou para 0,0063 t/dia em d55** e recuperou devagar ate 0,0532 em d90; capacidade avg30 11,8810 t/dia (d90 15,4577; KHM 2,03/MDG 4,68/RWA 5,17). **KHM continua com output 0 e nao exporta** (anomalia ja' registrada no diagnostico); **2 de 3 fabricas exportam** (MDG/RWA). `cargo_ship`/`cargo_plane` output 0 (sem mudanca).
- Causa medida do empacamento (sem iterar): (a) o estoque vendavel e' a producao do dia anterior e o alvo da iter2 e' `max(sold_prev, ancora_nacao)` com compras no passo 2b antes da producao do passo 4 -> oscilacao de 2 dias e produto do alvo por `labor`/insumo; (b) a oferta de insumo no B2B limita: `tires` postado 45,5 t/dia vs casado 1,69 t/dia (nacional+mundial) no d90, enquanto o pulso de truck pedia uma fracao relevante disso; (c) as plantas existentes estao so' em MDG/RWA/KHM, sem fabrica nas 174 nacoes com frota grande; a semente dia-0 de produtores reais e' a proxima leva declarada. A ancora em `potential_demand_world` NAO foi ligada (declarado acima).
- Food gate (nota 10.1-E): `food_gate_v2` ON **28/179** (media 0,95754, mediana 1, pior TWN 0,33331) x baseline OFF mesmo HEAD `r85_base_on90` **22/179** (media 0,96685, pior TWN 0,30896); ON\\OFF `{VCT,GRD,DMA,LCA,PAN,HTI}`, OFF\\ON vazio. Nenhuma regra de comida/comercio de comida alterada; a diferenca vem da trajetoria determinista (exportacoes/importacoes de veiculos, frete, caixa/poupanca/precos e investimento); com 0 violacoes e reconcile ok, registrado sem maquiar (piora 6 nacoes no limiar e media -0,0093).

### R8.3 Frete pago ao dono da frota

- **Escopo:** `settle_freight` com `rework.fleet_freight` ON credita
  `owner_group.cash` (`Money` quantizado UMA vez, o mesmo do debito),
  registra contadores `fleet_freight_*` e `fleet.freight_paid_total`, mantem
  `bop::note_ca` e `r3.note_freight_owner` com o dono real; a tarifa e a
  REGULADA do `ModeSpec` (`freight.cpp`/`freight_anchor.md`) - nenhuma
  margem/preco de mercado nesta leva (decisao de 15/12/2026), so muda quem
  recebe; `cities[*].freight_revenue` continua sendo leitura historica (so
  incrementa no caminho OFF; com ON o status le as chaves novas do dono);
  demurrage/`settle_transport_fee` inalterados nesta leva (secao 7);
  manifesto `money_paths.json` + espelho `money_io.cpp` com as folhas
  nominais da secao 3; `credit_fleet_*` segue no grupo. **Caminho fiscal
  (fecho QA, bloqueio 1):** a receita de frete do grupo segue a MESMA regra
  de `route_group_profit`, sem re-quantizar o `Money`: grupo privado separa
  o imposto corporativo de 10% (`kCorporateTaxRate * (1 - holiday)` do
  setor/anfitriao, por maior-resto em ticks) para
  `seller.government_budget` + `groups[*].taxes_total` +
  `group_flows[host].taxes`, e o liquido para `group.cash`/`distributable`/
  `profit_by_host`; grupo `state_owned` leva o valor cheio ao orcamento do
  anfitriao (`seller.government_budget`, como `route_group_profit`
  state_owned), sem caixa/dividendo no grupo. Soma-zero exata preservada
  (grupo + imposto = frete pago). Nenhuma folha nova no manifesto: reusa
  `cities[*].government_budget` (cash|limit/ticks), `groups[*].taxes_total`
  (stat/units) e `group_flows` (ja existentes do caminho de predios); o
  subsidio setorial segue a mesma condicional de `route_group_profit`
  (`!firms_own_cash`, 0 por padrao). **Desvio declarado do criterio de
  teste "dono que consta no `Shipment`":** nesta leva o `Shipment` ainda
  nao carrega `fleet_id`/dono escolhido (isso e' do R8.2 capacidade real);
  `settle_fleet_freight` atribui o frete ao pool `FleetEntity` da nacao
  VENDEDORA por modal da rota (tarifa regulada) e, dentro do modal, por
  pool com grupo dono (maior-resto por capacidade livre, ordem por id).
  O dinheiro e' conservado (soma-zero) e o dono creditado e' o grupo dono
  desse pool, nao o `Shipment`; trocar pelo dono real do lote fica para a
  leva que passe a gravar `fleet_id` no `Shipment` (sem mudar a regra
  fiscal acima).
- **Testes (C++ unitarios):** comprador paga X, dono recebe X menos o
  imposto de 10% (liquido+imposto = X, soma-zero em ticks) e grupo estatal
  roteia X ao orcamento do anfitriao; destino e o pool dono da nacao
  vendedora (desvio declarado do `Shipment`, acima), nao a origem; OFF =
  credito a origem (R3b) identico; BoP CA de servico preservado
  (cross-border exporta servico da nacao do dono); config recusada sem
  `fleet_entities` (`tools/rework_defaults_test.gd`); manifesto
  JSON == espelho compilado (`money_paths_complete`); save round-trip com
  campos `Money`; sem RNG; threads 1/8 iguais.
- **Gate:** 10 d OFF byte-igual ao pai; 10 d ON: 0 violacoes de conservacao,
  `fleet.freight_paid_total == soma(fleet_freight_total) == soma(creditos de
  frete)` no run; 0 falencias novas ligadas a frete; comida sem regressao;
  90 d ON registra a receita de frete por dono/frota e a relacao
  frete/custo do transporte (o dono dono de frota tem receita real, nao
  sumidouro); `money_paths_complete` verde.
- **Nota 10.1-E (comida, QA R8.2 bloqueio 2):** no gate 90 d do mesmo HEAD,
  `food_gate_v2` (limiar 0,975; 179 nacoes) deu ON **21/179** (media
  0,96917, mediana 1, pior SDN 0,3436) contra OFF **24/179** (media
  0,96205, mediana 1, pior TWN 0,2992). A primeira medicao (antes do fecho
  do bloqueio 1, frete entrando direto no caixa do grupo sem imposto) foi
  tambem 21/179 x 24/179, mas com outros conjuntos: ON\OFF `{GRD}` e
  OFF\ON `{UGA,VCT,LCA,SSD}`. **Re-medicao apos o fix fiscal** (imposto
  corporativo de 10% na fonte, ~36,24 M em 90 d; dividendos dos grupos com
  frete caem de 360,96 M para 324,38 M): ON **21/179** (media 0,96917,
  mediana 1, pior SDN 0,3436) x OFF **24/179** (media 0,96205, mediana 1,
  pior TWN 0,2992), agora com ON\OFF `{RUS}` e OFF\ON
  `{FIN,LCA,UGA,VCT}` (LCA/UGA/VCT saem nas duas medicoes; GRD saiu do
  conjunto ON\OFF e SSD deixou de sair depois do imposto). **Mecanismo
  honesto:** nenhuma regra de comida/comercio foi alterada nesta leva; a
  unica diferenca ON x OFF e' o destino do `Money` do frete - no OFF ele
  entra no pool de firmas da cidade de origem (R3b) e no ON vai ao grupo
  dono do pool de frota da nacao vendedora, seguindo o caminho fiscal
  normal do grupo: 10% de imposto corporativo na fonte para o orcamento da
  cidade anfitria (cidade vendedora), o liquido para caixa/distribuivel do
  grupo (dividendo de 80%/dia ao estrato dono, ~99,5% do liquido pago em
  90 d; o resto fica como capital do grupo). Isso muda liquidez das firmas
  de origem, renda das familias donas de grupos de transporte e orcamento
  municipal, e por essa via demanda e volume de comercio: o frete total
  caiu 2,00% (362,27 M ON x 369,67 M OFF), exportacao FOB de bens -1,93%
  e frete cross-border -2,33%, com conservacao exata (0 violacoes,
  reconcile ok). O gate de comida e' um diagnostico de limiar que responde
  a essa realocacao de renda/demanda; os conjuntos mudaram entre a
  primeira medicao e a pos-fix porque o imposto de ~36 M reduziu a renda
  distribuida pelos grupos e alterou o comercio. Nao se afirma relacao
  causal pais a pais alem dessa realocacao medida; a contagem ficou
  estavel (21 x 24) e o lado ON tem media melhor e pior pais menos
  extremo que o OFF.

### R8.4 Comboios por tipo de carga

- **Escopo:** `data/definitions/economy/cargo_class.json` (declarado, com
  fonte/nota) e leitura no loader; classe do produto por lote; capacidade e
  reserva por (modal, classe) com fator declarado; alocacao de veiculos por
  classe; status por classe (`fleet_by_class`, `lots_by_class`,
  `cargo_class_source`); classes sem veiculo configurado = `unsupported`
  declarado; `freight_anchor`/`ModeSpec` nao sao re-ancorados aqui (tarifa
  continua a de `freight.cpp`; fator de classe e ponto de calibragem
  separado).
- **Testes:** loader le `cargo_class.json` (produto ausente -> `container`
  declarado com `source = "declared_default"`; arquivo ausente -> ausencia
  declarada, sem fallback silencioso); lote de granel nao ocupa veiculo
  `liquid`; `unsupported` nao inventa capacidade; determinismo da alocacao
  por classe (ordem/id); save round-trip das capacidades/busy por classe;
  sem RNG; threads 1/8 iguais.
- **Gate:** 10 d OFF byte-igual; 10 d ON: conservacao 0, 0 travados, volume
  por classe publicado e somando o total transportado; nenhuma classe some
  do comercio sem motivo medido (status explica `unsupported`/classe
  declarada); 90 d ON: participacao por classe reportada e calibragem do
  fator; sem regressao de comida/falencias.

### R8.5 Visual do comercio (so leitura, MultiMesh)

- **Escopo:** status aditivo por rota/comboio (secao 4) SO com a flag
  `rework.fleet_visual` ON; zero estado persistido, zero escrita no nucleo
  (a flag e lida na publicacao/cliente); cliente Godot (fora de
  `core/economy` e de `ui/`; em `core/economy/trade_convoys.gd`/mapa, a
  definir no doc da leva) troca os nos por `MultiMeshInstance3D` por
  (classe x modal), com mesh por tipo de carga, interpolacao por dia via
  `depart_day`/`arrive_day`/`progress`/pontos das pernas; `MAX_CONVOYS`
  vira orcamento de instancias. Sem alterar cena/HUD/i18n/asset nesta
  tarefa.
- **Testes:** teste C++ de publicacao: ON expoe as chaves novas, OFF nao
  cria chave nenhuma; trajetoria/digest do mundo identicos com a flag ON e
  OFF (prova zero efeito); teste GDScript/headless do cliente consumindo o
  dicionario (sem Godot nesta tarefa; declarado no doc da leva) e captura
  visual (`ui_capture`/captura de mapa) no gate da leva de visual.
- **Gate:** OFF `trajectory_sha256` + save identicos ao pai; ON
  `trajectory_sha256` identico ao OFF (visual nao muda a economia); captura
  do mapa mostrando MultiMesh por classe nos modos existentes; orcamento de
  instancias respeitado.

---

## 6. Criterios de aceite mensuraveis por sub-leva + itens de observacao

| Criterio | Metrica | Alvo (declarado) | Onde mede |
| --- | --- | --- | --- |
| OFF = mundo atual | `trajectory_sha256` e status (sem chaves novas) | identico ao commit pai em cada leva; save identico no R8.0 e com diferenca declarada so no cabecalho de versao a partir do R8.1 | 10 d OFF de cada leva |
| Conservacao de dinheiro | `invariant_violations`, drift do harness | 0 violacoes; residuo dentro da tolerancia do harness (1e-3 / 1e-12) | 10/90 d ON |
| Determinismo | 1 thread vs 8 threads; repeticao de alocacao de frota | iguais byte a byte; sem RNG no diff do nucleo | unit + 10 d |
| Frota com dono | soma de veiculos das entidades == frota nacional migrada; dono valido | igual no d1; dono grupo existente/estatal declarado; 0 frota orfa | R8.1 unit + 10 d |
| Capacidade real | lotes por frota certa; fila/motivo por frota; `kTradeCapacityPerCapita` | 100% dos lotes atribuidos a uma frota real (ou fila explicada); inventario/custo do dono coincide | R8.2 unit + 10/90 d |
| Investimento/aquisicao | compra/baixa ate `spendable_cash`; earmark do dia; credito pelo modulo unico | caixa nao negativa; `sum fleet claims <= bank.loans`; servicing/calote identicos; M1 dentro do teto declarado | R8.2 unit + 10/90 d |
| Frete ao dono | `fleet.freight_paid_total == soma(dono)`; soma-zero | igual no run; 0 credito a sumidouro; BoP preservado; `money_paths_complete` verde | R8.3 unit + 10/90 d |
| Tipo de carga | `cargo_class.json` carregado; classe do lote; `unsupported` declarado | 100% dos produtos classificados (declarado) ou ausencia explicita; soma por classe == total transportado | R8.4 unit + 10/90 d |
| Visual so leitura | trajetoria ON visual == OFF; chaves ON/OFF | identico; OFF sem chave; Mesh/instancias por classe no mapa | R8.5 unit + captura |
| Sem regressao | comida, falencias, construcao, perf | comida na tolerancia do baseline; falencias <= baseline; sem estouro de perf (p95 do tick dentro do orcamento de release) | 90/365 d ON |
| Aereo | `air_legs_emitted` | **0 declarado** enquanto a perna aerea nao voltar; status explica `unsupported`; sem compra oculta de aviao/querosene sem uso se o dono decidir o corte | R8.0/status + 10 d |

**Itens de observacao (registrar, nao afirmar):**

1. `freight_anchor.md` secao 6: o aviao continua ModeSpec sem perna; nao se
   afirma participacao aerea nem economia aerea ate uma leva futura que
   reintroduza selecao por valor.
2. O teto legado `kTradeCapacityPerCapita` (0.001 t/hab/dia) pode continuar
   como gargalo depois do R8.2; o gate registra se `queue_today` por frota
   ou o teto legado limita - nao se remove por suposicao.
3. O `duplo bolso` do OFF (publico paga a frota, privado da origem recebe o
   frete) e o ponto exato que o R8.3 corrige: com ON o dono paga o custo e
   recebe o frete; medir o saldo do dono (receita x custo) no 90 d.
4. Grupos existentes sao por (nacao, setor) em blocos (`kGroupChunkAssets`);
   a frota pode nascer pulverizada em varios grupos do setor `transport`;
   reportar a distribuicao, sem consolidar grupos por conveniencia.
5. O cliente visual nao pode ser fonte de verdade de capacidade/comercio;
   `trade_orders` ganha campos so leitura e o MultiMesh e descartavel.
6. Custo de contexto: 6 flags novas; cada leva isolada com QA antes do flip
   e a proxima so comeca com a anterior aprovada (OFF byte-identico).
7. **Aquisicao com reposicao marginal (QA R8.3 bloqueio 1; Nota 10.1-E da
   secao R8.3 etapa 1):** no gate 90 d ON as compras repuseram ~1,02% das
   baixas (10,9251 x 1.067,7214), capex 0,0044% do frete pago, e a
   capacidade instalada encolhe -0,60% em 90 d (~-2,4%/ano) porque
   `phase_fleet` roda no passo 2b (antes do frete do passo 6 e de
   `phase_fiscal` no 9b), onde o dividendo diario drena o caixa do grupo.
   Classificacao: calibragem de ordem de fases, nao bug de conservacao (0
   violacoes, soma-zero). Decisao de gate separada com o dono: reordenar
   capex antes do dividendo ou reserva de capex no fechamento do grupo;
   **criterio de revisao: capacidade instalada estavel +-1%/ano no gate 365 d
   pos-fix do flour.** Ate la a sub-leva nao afirma manutencao de capacidade.

---

## 7. Perguntas do dono (decididas em 15/12/2026; demais abertas)

1. **Granularidade: navio individual ou pool por rota? — DECIDIDA
   (15/12/2026, decisao do dono): POOL por (dono, modal, classe de carga);
   hibrido visual.** Capacidade t/dia agregada no nucleo (mais simples,
   barato e deterministico); navios/caminhoes individuais existem SO como
   visual derivado no R8.5, nunca como ativo rastreavel por posicao na
   simulacao.
2. **Propriedade das frotas (estatal vs privada na partida; decisao 3 do
   dono) - DECIDIDA (15/12/2026) e RECONSIDERADA pelo dono (15/12/2026,
   ~10:30): MIX PRAGMATICO.**
   (a) A mecanica dono privado vs estatal existe desde a partida: privada
       financia via credito de grupo (perfil "frota", secao 2.3); estatal
       via Tesouro/orcamento publico - mesmo padrao das eletricas/extracao.
   (b) O dado NAO e pesquisado para os 179 paises: so ~15 paises onde
       transporte e identidade ganham ancora real CURADA (China estatal
       pesada/COSCO; Dinamarca, Franca, Japao e Taiwan privados; Russia e
       Golfo estatais; Coreia mista; Brasil privado com estatal em
       liquidos/Transpetro; etc.); TODO O RESTO cai em regra simples
       declarada: privado por padrao, com fracao estatal herdada da fracao
       estatal que o pais ja tem na extracao/energia (dado existente);
       ausencia declarada (I6) onde nao houver dado.
   (c) Sequenciamento barato: o R8.0/R8.1 pode nascer com tudo nos grupos
       comerciais existentes (privado) e o recorte estatal liga numa
       sub-leva seguinte - propriedade e um campo do pool, migracao sem
       retrabalho.
3. **Preco do frete — DECIDIDA (15/12/2026, decisao do dono): REGULADO agora
   pelo `ModeSpec` nas primeiras sub-levas.** A tarifa tabelada de
   `freight.cpp`/`freight_anchor.md` continua sem margem do dono; o R8.3 so
   muda QUEM recebe (o dono da frota). Preco de mercado (margem por
   rota/escassez) vira sub-leva propria futura, com gate proprio.
4. **Dono do freteiro — ABERTA:** frota da nacao VENDEDORA (default declarado
   deste documento), do comprador, ou transportadora terceira (terceiro
   arbitrado por preco/capacidade)? E possivel comprador contratar frota
   estrangeira?
5. **Demurrage e taxa de acesso — ABERTA:** com dono da frota,
   `settle_transport_fee` (taxa de acesso da regiao) e demurrage continuam no
   destino atual (origem/comprador/cais) ou passam ao dono do porto/frota?
   Nao mudar sem decisao (secao 2.4).
6. **Tipo de carga — ABERTA:** confirmar as 4 classes (granel/conteiner/
   liquido/refrigerado) e o fallback `container`; aceitar `cargo_class.json`
   declarado como default de jogo (o dado `goods.json` nao tem classe), ou
   o dono prefere encomendar dado/fonte (ex.: classe por produto em outra
   base)?
7. **Aereo — ABERTA:** (a) reintroduzir a perna aerea (selecao por valor,
   tarifa `kPlane` ja ancorada) em uma leva R8.x; ou (b) so parar de manter/
   compra avioes e querosene sem demanda ate a perna voltar; ou (c) manter
   como esta? Lembrar: hoje `air_legs_emitted == 0` e a compra mensal de
   `cargo_plane`/`jet_fuel` segue quando ha folga alimentar.
8. **Credito da frota — DECIDIDA (16/12/2026, decisao do orquestrador, R8.3
   etapa 1 da instrucao):** nesta sub-leva a aquisicao e' **A VISTA pelo
   caixa do grupo dono** (`groups[].cash` -> vendedor, soma-zero, mesmo
   padrao de pagamento dos grupos); **credito de frota fica para sub-leva
   propria futura** (perfil "frota" no modulo unico quando entrar); o
   **tomador estatal** (grupo `state_owned` ou orcamento) tambem fica para
   essa sub-leva futura. Nada de banco/claim/caixa paralelo nesta leva.
9. **Visual (R8.5) — ABERTA:** o MultiMesh substitui `trade_convoys.gd` por
   flag ou convive com o comboio atual? Onde desenhar (o mesmo mapa 3D do
   `map/`) e quem e dono da leva (world-3d/ui-ux) depois deste desenho?
10. **Escalas/hubs — ABERTA:** ficam para depois (rota direta porto->porto
    do B2), ou o dono quer escala intermediaria ja no R8.3? Este documento
    assume rota direta (portos e geometria atuais).

---

## 8. Riscos e mitigacoes

| Risco | Por que | Mitigacao no desenho |
| --- | --- | --- |
| Duplicar sistema de credito | tentacao de criar caixa/claim de frota | I4/I5: perfil no modulo unico (`bank::lend`/claims/servicing/calote), sem caixa paralelo; `money_paths_complete` no gate |
| Frota so no papel (sombra nunca sai) | R8.1 mantem capacidade agregada | gate R8.1 exige igualdade na migracao; R8.2 troca o sujeito e mede volume/atribuicao |
| Comercio encolhe por atribuicao errada | frota escolhida sem capacidade ou dono sem caixa | regra determinista por capacidade livre; fila explicada por motivo; 10/90 d ON compara volume |
| Teto legado mascara a frota | `kTradeCapacityPerCapita` ainda limita importacao | observacao 6.2; so tocar no R8.2 se o gate mostrar |
| Aereo fantasma | ModeSpec sem perna e compra ociosa | R8.0 mede `air_legs_emitted == 0`; pergunta aberta 7 |
| Dinheiro fora do manifesto | contadores novos de frete/credito | folhas nominais na secao 3; JSON + espelho compilado no mesmo commit; teste `money_paths_complete` |
| Save quebrado | entidades/contadores novos | I7: bloco aditivo, bump por leva que persiste, OFF nao serializa bloco; round-trip no gate |
| Visual vira fonte de verdade | cliente hoje le pedidos e roteia por A* | secao 4: status so leitura, zero escrita, trajetoria identica ON/OFF no gate |
| Classe de carga inventada | `goods.json` nao tem classe | `cargo_class.json` declarado com `source` e fallback explicito; ausencia declarada no status |
| Flags demais / custo de contexto | 6 flags novas | cada leva curta com flag propria, gate proprio, QA independente antes do flip |

---

## 9. O que NAO entra nesta leva (futuro declarado)

- **Sistema de credito paralelo, banco/claim/amortizador de frota.**
  Proibido pelo modulo unico (`seasonal_credit.md` secao 11.1).
- **Reintroducao da perna aerea** (selecao por valor / `air_route_allowed`).
  Fica para decisao do dono (secao 7) e, se aprovada, leva propria.
- **Escalas/hubs intermediarios, blocos/acordos de passagem, leilao de
  rotas, seguro maritimo, frete de terceiros com arbitragem.** Futuro.
- **Mercado de frete com formacao de preco propria** (preco por rota/
  escassez) - DECIDIDO 15/12/2026: fica para sub-leva propria futura, com
  flag e gate proprios; R8.1-R8.5 mantem o frete regulado pelo `ModeSpec`.
- **Veiculo individual rastreavel por posicao na simulacao** - DECIDIDO
  15/12/2026: fora do R8; a simulacao usa pool por (dono, modal, classe) e o
  veiculo individual fica so como visual derivado (MultiMesh, leitura).
- **UI/HUD/telas/i18n/`decisions.json`, assets visuais novos.** Fora do
  escopo deste documento; o R8.5 e so leitura no cliente e sera documentado
  na propria leva.

---

## 10. Registro de testes

Nenhum teste executado agora: tarefa exclusivamente documental (um arquivo
novo em `docs/economy/`). Os testes de cada leva estao listados na secao 5 e
devem ser rodados apenas no escopo da leva correspondente quando ela for
implementada (headless `economy_integration_test.gd`, `economy_ai_test.gd`,
`population_demo_test.gd`, `economy_long_run_test.gd` para as de longo prazo,
e o teste C++ `money_paths_complete` sempre que o manifesto mudar).
