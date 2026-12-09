# -*- coding: utf-8 -*-
"""Nomes de EMPRESAS DE ENERGIA por língua — extensão do setor `energy`.

Este arquivo é uma sobreposição (overlay) de `tools/business_names_data/*.py`:
o builder `tools/build_business_names.py` lê `ENERGY` e injeta
`sector_words["energy"]` e `types["energy"]` em cada língua antes de gerar
`data/definitions/culture/business_names/<code>.json`.

Contrato (igual aos 20 setores existentes):
  * 1 `sector_word` por língua;
  * exatamente 10 `types` por língua, sem repetição (case-insensitive);
  * escrita não latina no formato "Romanizado|Nativo" (igual aos módulos
    existentes); o gerador usa o romanizado e `generate_native()` usa o nativo.

Política de marcas (regra do dono): nomes GENÉRICOS/FICTÍCIOS, nunca marca real.
Os `types` são substantivos descritivos de categoria (ex.: "Companhia de
Energia", "Central Elétrica", "Energia Renovável"), combinados pelo
`BusinessNameGenerator` com qualificadores/sobrenomes/lugares que já existem.
Escolhas deliberadas para não formar marca real:
  * en: sem "Grid"/"Power Company" com "National" (evita "National Grid" e
    "National Power"); "National Electric Utility" é descritivo.
  * pt: sem "Eletro"/"Rede Elétrica" (evita Eletrobras/Redes Energéticas).
  * es: sem "Red Eléctrica" (TSO espanhola real).
  * it/de/fr/nl/sv/pl/ro: só categorias genéricas (Enel, EDF, E.ON, RWE,
    Iberdrola, Engie, Vattenfall, PGE/Tauron, Hidroelectrica não aparecem).
  * zh: sem "电网"/"电力" isolados e sem "能源集团" (evita 国家电网/国家能源集团);
    usa "电力网络" e "能源事业"; o qualificador `Guójiā` não forma a marca.
  * en/pt/es/fr/de/it/nl/sv/sw/ja/ko/ru/uk/ar/fa/ur: onde o qualificador é
    "Solar/Sol/Taiyō/Shamsi", o tipo vira "energia renovável" para não gerar
    "Solar Solar Energy" (ex.: "Energia Renovável", "Renewable Energy").
  * ja: sem "電力会社" (evita 東京電力/関西電力…); usa "電力事業/電力供給".
  * ko: sem "에너지 회사"/"전력 회사" (evita 한국전력/서울에너지공사);
    usa "에너지 사업/전력망".
  * ms: `sector_word` = "Elektrik" (evita "Nasional Tenaga" = Tenaga Nasional).
  * id: "Perusahaan Energi" (evita "Perusahaan Listrik Negara" = PLN).
  * tl: sem "Grid" (evita NGCP); usa "Network ng Kuryente".
  * hi/bn/ur: sem "Grid"/"Jal Vidyut"/"Taap Vidyut" com "Rashtriya"/"Jatiyo"
    (evita NTPC/NHPC/National Grid); usa "Prasar/Network/System" e "Urja".
  * ru: sem "Energosbyt" (evita Mosenergosbyt); usa "Energopostavka".
  * ar/fa/he/el: categorias genéricas, sem "National Grid" traduzido.

Onde aplicar: este arquivo vai para
`tools/business_names_data/_energy_sectors.py` (o prefixo `_` o mantém fora do
carregamento genérico de `LANGS`; o builder o lê explicitamente).
"""

ENERGY = {
    "am": {
        "sector_word": "Hayl|ኃይል",
        "types": [
            "Energy Company|የኢነርጂ ኩባንያ",
            "Electric Station|የኤሌክትሪክ ጣቢያ",
            "Electric Network|የኤሌክትሪክ መረብ",
            "Energy Distribution|የኢነርጂ ስርጭት",
            "Energy Production|የኢነርጂ ምርት",
            "Water Power|የውሃ ኃይል",
            "Solar Power|የፀሐይ ኃይል",
            "Wind Power|የንፋስ ኃይል",
            "Thermal Station|የሙቀት ጣቢያ",
            "Energy Services|የኢነርጂ አገልግሎቶች",
        ],
    },
    "ar": {
        "sector_word": "Taqa|طاقة",
        "types": [
            "Sharikat taqa|شركة طاقة",
            "Mahattat kahraba|محطة كهرباء",
            "Naql kahraba|نقل كهرباء",
            "Tawzi al-taqa|توزيع الطاقة",
            "Intaj al-taqa|إنتاج الطاقة",
            "Taqa maiyya|طاقة مائية",
            "Taqa mutajaddida|طاقة متجددة",
            "Taqa riyah|طاقة رياح",
            "Mahatta harariyya|محطة حرارية",
            "Khadamat al-taqa|خدمات الطاقة",
        ],
    },
    "bn": {
        "sector_word": "Shokti|শক্তি",
        "types": [
            "Energy Company|শক্তি কোম্পানি",
            "Bidyut Kendra|বিদ্যুৎ কেন্দ্র",
            "Bidyut Network|বিদ্যুৎ নেটওয়ার্ক",
            "Shokti Bitoron|শক্তি বিতরণ",
            "Shokti Utpadon|শক্তি উৎপাদন",
            "Jolbidyut|জলবিদ্যুৎ",
            "Souro Shokti|সৌর শক্তি",
            "Bayu Shokti|বায়ু শক্তি",
            "Tap Bidyut|তাপ বিদ্যুৎ",
            "Shokti Sheba|শক্তি সেবা",
        ],
    },
    "de": {
        "sector_word": "Energie",
        "types": [
            "Energiebetrieb",
            "Elektrizitätswerk",
            "Stromnetz",
            "Energieversorgung",
            "Kraftwerk",
            "Wasserkraft",
            "Erneuerbare Energie",
            "Windenergie",
            "Wärmekraft",
            "Energiedienstleistungen",
        ],
    },
    "el": {
        "sector_word": "Energeia|Ενέργεια",
        "types": [
            "Etaireia Energeias|Εταιρεία Ενέργειας",
            "Ilektroparagogi|Ηλεκτροπαραγωγή",
            "Diktyo Ilektrismou|Δίκτυο Ηλεκτρισμού",
            "Dianomi Energeias|Διανομή Ενέργειας",
            "Paragogi Energeias|Παραγωγή Ενέργειας",
            "Ydroilektriki|Υδροηλεκτρική",
            "Iliaki Energeia|Ηλιακή Ενέργεια",
            "Aioliki Energeia|Αιολική Ενέργεια",
            "Thermikos Stathmos|Θερμικός Σταθμός",
            "Energeiakes Ypiresies|Ενεργειακές Υπηρεσίες",
        ],
    },
    "en": {
        "sector_word": "Energy",
        "types": [
            "Electric Utility",
            "Power Utility",
            "Energy Utility",
            "Power Network",
            "Generation Company",
            "Distribution Company",
            "Hydro Energy",
            "Renewable Energy",
            "Wind Energy",
            "Energy Services",
        ],
    },
    "es": {
        "sector_word": "Energía",
        "types": [
            "Compañía de Energía",
            "Central Eléctrica",
            "Sistema Eléctrico",
            "Distribuidora de Energía",
            "Generadora",
            "Hidroeléctrica",
            "Termoeléctrica",
            "Energía Renovable",
            "Energía Eólica",
            "Servicios Energéticos",
        ],
    },
    "fa": {
        "sector_word": "Energy|انرژی",
        "types": [
            "Sherkat energy|شرکت انرژی",
            "Nirugah|نیروگاه",
            "Enteghal barq|انتقال برق",
            "Tawzi energy|توزیع انرژی",
            "Tolid energy|تولید انرژی",
            "Barq abi|برق آبی",
            "Energy tajdidpazir|انرژی تجدیدپذیر",
            "Energy badi|انرژی بادی",
            "Nirugah hararati|نیروگاه حرارتی",
            "Khadamat energy|خدمات انرژی",
        ],
    },
    "fr": {
        "sector_word": "Énergie",
        "types": [
            "Compagnie d'Électricité",
            "Centrale Électrique",
            "Réseau de Distribution",
            "Producteur d'Énergie",
            "Fournisseur d'Électricité",
            "Hydroélectricité",
            "Énergie Renouvelable",
            "Énergie Éolienne",
            "Thermique",
            "Services Énergétiques",
        ],
    },
    "ha": {
        "sector_word": "Wuta",
        "types": [
            "Kamfanin Wutar Lantarki",
            "Tashar Wuta",
            "Sadarwar Wuta",
            "Rarraba Wuta",
            "Samar da Wuta",
            "Wutar Ruwa",
            "Wutar Rana",
            "Wutar Iska",
            "Tashar Zafi",
            "Ayyukan Makamashi",
        ],
    },
    "he": {
        "sector_word": "Energia|אנרגיה",
        "types": [
            "Hevrat energia|חברת אנרגיה",
            "Tachanat koach|תחנת כוח",
            "Reshet hachashmal|רשת החשמל",
            "Chalukat energia|חלוקת אנרגיה",
            "Yitzur energia|ייצור אנרגיה",
            "Hidroelektri|הידרואלקטרי",
            "Energia solarit|אנרגיה סולארית",
            "Energiyat ruach|אנרגיית רוח",
            "Tachanat koach termit|תחנת כוח תרמית",
            "Sherutei energia|שירותי אנרגיה",
        ],
    },
    "hi": {
        "sector_word": "Urja|ऊर्जा",
        "types": [
            "Urja Company|ऊर्जा कंपनी",
            "Vidyut Sanyantra|विद्युत संयंत्र",
            "Vidyut Prasar|विद्युत प्रसार",
            "Urja Vitaran|ऊर्जा वितरण",
            "Urja Utpadan|ऊर्जा उत्पादन",
            "Jal Urja|जल ऊर्जा",
            "Saur Urja|सौर ऊर्जा",
            "Pawan Urja|पवन ऊर्जा",
            "Taap Urja|ताप ऊर्जा",
            "Urja Sevayen|ऊर्जा सेवाएँ",
        ],
    },
    "id": {
        "sector_word": "Energi",
        "types": [
            "Perusahaan Energi",
            "Pembangkit Listrik",
            "Jaringan Listrik",
            "Distribusi Energi",
            "Produksi Energi",
            "Pembangkit Air",
            "Energi Surya",
            "Energi Angin",
            "Pembangkit Termal",
            "Layanan Energi",
        ],
    },
    "it": {
        "sector_word": "Energia",
        "types": [
            "Compagnia Elettrica",
            "Centrale Elettrica",
            "Rete di Distribuzione",
            "Produttore di Energia",
            "Fornitore di Energia",
            "Idroelettrica",
            "Energia Rinnovabile",
            "Energia Eolica",
            "Termoelettrica",
            "Servizi Energetici",
        ],
    },
    "ja": {
        "sector_word": "Enerugī|エネルギー",
        "types": [
            "Enerugī Kaisha|エネルギー会社",
            "Hatsudensho|発電所",
            "Sōdenmō|送電網",
            "Haiden Jigyō|配電事業",
            "Hatsuden Jigyō|発電事業",
            "Suiryoku Hatsuden|水力発電",
            "Saisei Kanō Enerugī|再生可能エネルギー",
            "Fūryoku Hatsuden|風力発電",
            "Karyoku Hatsuden|火力発電",
            "Enerugī Sābisu|エネルギーサービス",
        ],
    },
    "ko": {
        "sector_word": "Eneoji|에너지",
        "types": [
            "Eneoji Saeop|에너지 사업",
            "Baljeonso|발전소",
            "Jeollyeongmang|전력망",
            "Songbaejeon|송배전",
            "Baljeon Saeop|발전 사업",
            "Suryeok Baljeon|수력 발전",
            "Jaesaeng Eneoji|재생 에너지",
            "Pungnyeok Baljeon|풍력 발전",
            "Hwaryeok Baljeon|화력 발전",
            "Eneoji Seobiseu|에너지 서비스",
        ],
    },
    "ms": {
        "sector_word": "Elektrik",
        "types": [
            "Syarikat Tenaga",
            "Loji Kuasa",
            "Rangkaian Elektrik",
            "Pengagihan Tenaga",
            "Penjana Tenaga",
            "Hidroelektrik",
            "Tenaga Suria",
            "Tenaga Angin",
            "Loji Terma",
            "Perkhidmatan Tenaga",
        ],
    },
    "nl": {
        "sector_word": "Energie",
        "types": [
            "Energiebedrijf",
            "Elektriciteitscentrale",
            "Stroomnet",
            "Energievoorziening",
            "Producent",
            "Waterkracht",
            "Hernieuwbare Energie",
            "Windenergie",
            "Warmtekracht",
            "Energiediensten",
        ],
    },
    "pl": {
        "sector_word": "Energia",
        "types": [
            "Spółka Energetyczna",
            "Elektrownia",
            "Sieć Energetyczna",
            "Dostawca Energii",
            "Wytwórca Energii",
            "Elektrownia Wodna",
            "Energia Słoneczna",
            "Energia Wiatrowa",
            "Ciepłownia",
            "Usługi Energetyczne",
        ],
    },
    "pt": {
        "sector_word": "Energia",
        "types": [
            "Companhia de Energia",
            "Central Elétrica",
            "Sistema Elétrico",
            "Distribuidora de Energia",
            "Geradora",
            "Hidrelétrica",
            "Termoelétrica",
            "Energia Renovável",
            "Energia Eólica",
            "Serviços Energéticos",
        ],
    },
    "ro": {
        "sector_word": "Energie",
        "types": [
            "Companie de Energie",
            "Centrală Electrică",
            "Rețea Electrică",
            "Furnizor de Energie",
            "Producător de Energie",
            "Hidrocentrală",
            "Energie Solară",
            "Energie Eoliană",
            "Termocentrală",
            "Servicii Energetice",
        ],
    },
    "ru": {
        "sector_word": "Energetika|Энергетика",
        "types": [
            "Energokompaniya|Энергокомпания",
            "Elektrostantsiya|Электростанция",
            "Elektroset|Электросеть",
            "Energopostavka|Энергопоставка",
            "Generatsiya|Генерация",
            "Gidroenergetika|Гидроэнергетика",
            "Vozobnovlyaemaya energiya|Возобновляемая энергия",
            "Vetroenergetika|Ветроэнергетика",
            "Teplovaya stantsiya|Тепловая станция",
            "Energoservis|Энергосервис",
        ],
    },
    "sv": {
        "sector_word": "Energi",
        "types": [
            "Energibolag",
            "Kraftverk",
            "Elnät",
            "Energiförsörjning",
            "Producent",
            "Vattenkraft",
            "Förnybar Energi",
            "Vindkraft",
            "Värmekraft",
            "Energitjänster",
        ],
    },
    "sw": {
        "sector_word": "Nishati",
        "types": [
            "Kampuni ya Nishati",
            "Kituo cha Umeme",
            "Mtandao wa Umeme",
            "Usambazaji wa Nishati",
            "Uzalishaji wa Nishati",
            "Umeme wa Maji",
            "Nishati Endelevu",
            "Nishati ya Upepo",
            "Kituo cha Joto",
            "Huduma za Nishati",
        ],
    },
    "th": {
        "sector_word": "Phalang-ngan|พลังงาน",
        "types": [
            "Borisat Phalang-ngan|บริษัทพลังงาน",
            "Rong Fai Fa|โรงไฟฟ้า",
            "Khruakhai Fai Fa|โครงข่ายไฟฟ้า",
            "Jamnai Fai Fa|จำหน่ายไฟฟ้า",
            "Phalit Fai Fa|ผลิตไฟฟ้า",
            "Fai Fa Phalang Nam|ไฟฟ้าพลังน้ำ",
            "Phalang-ngan Saeng Athit|พลังงานแสงอาทิตย์",
            "Phalang-ngan Lom|พลังงานลม",
            "Fai Fa Phalang Khwam Ron|ไฟฟ้าพลังความร้อน",
            "Borikan Phalang-ngan|บริการพลังงาน",
        ],
    },
    "tl": {
        "sector_word": "Enerhiya",
        "types": [
            "Kompanya ng Enerhiya",
            "Plantang Elektrik",
            "Network ng Kuryente",
            "Distribusyon ng Enerhiya",
            "Produksyon ng Enerhiya",
            "Hydroelectric",
            "Solar na Enerhiya",
            "Enerhiyang Hangin",
            "Thermal Plant",
            "Serbisyong Enerhiya",
        ],
    },
    "tr": {
        "sector_word": "Enerji",
        "types": [
            "Enerji Şirketi",
            "Elektrik Santrali",
            "Elektrik Şebekesi",
            "Dağıtım Şirketi",
            "Enerji Üretim",
            "Hidroelektrik",
            "Güneş Enerjisi",
            "Rüzgar Enerjisi",
            "Termik Santral",
            "Enerji Hizmetleri",
        ],
    },
    "uk": {
        "sector_word": "Enerhetyka|Енергетика",
        "types": [
            "Enerhokompaniia|Енергокомпанія",
            "Elektrostantsiia|Електростанція",
            "Elektromerezha|Електромережа",
            "Enerhopostachannia|Енергопостачання",
            "Heneratsiia|Генерація",
            "Hidroenerhetyka|Гідроенергетика",
            "Vidnovlyuvana enerhiia|Відновлювана енергія",
            "Vitroenerhetyka|Вітроенергетика",
            "Teplova stantsiia|Теплова станція",
            "Enerhoservis|Енергосервіс",
        ],
    },
    "ur": {
        "sector_word": "Tawanai|توانائی",
        "types": [
            "Energy Company|توانائی کمپنی",
            "Bijli Ghar|بجلی گھر",
            "Bijli System|بجلی نظام",
            "Tawanai Taqseem|توانائی تقسیم",
            "Tawanai Paidawar|توانائی پیداوار",
            "Aabi Bijli|آبی بجلی",
            "Tawanai Tajdeed|توانائی تجدید",
            "Hawai Tawanai|ہوائی توانائی",
            "Hararati Bijli Ghar|حرارتی بجلی گھر",
            "Tawanai Khidmat|توانائی خدمات",
        ],
    },
    "vi": {
        "sector_word": "Năng lượng",
        "types": [
            "Công ty Điện lực",
            "Nhà máy Điện",
            "Lưới Điện",
            "Phân phối Điện",
            "Sản xuất Điện",
            "Thủy điện",
            "Điện Mặt trời",
            "Điện Gió",
            "Nhiệt điện",
            "Dịch vụ Năng lượng",
        ],
    },
    "yo": {
        "sector_word": "Ìná",
        "types": [
            "Ilé-iṣẹ́ Ìná",
            "Ibùdó Ìná",
            "Nẹ́tíwọ́kì Ìná",
            "Pínpín Ìná",
            "Ìmújáde Ìná",
            "Ìná Omi",
            "Ìná Oòrùn",
            "Ìná Atẹ́gùn",
            "Ibùdó Ooru",
            "Iṣẹ́ Ìná",
        ],
    },
    "zh": {
        "sector_word": "Néngyuán|能源",
        "types": [
            "Néngyuán Shìyè|能源事业",
            "Fādiànchǎng|发电厂",
            "Diànlì Wǎngluò|电力网络",
            "Néngyuán Pèisòng|能源配送",
            "Néngyuán Shēngchǎn|能源生产",
            "Shuǐlì Fādiàn|水力发电",
            "Tàiyángnéng|太阳能",
            "Fēngnéng|风能",
            "Huǒlì Fādiàn|火力发电",
            "Néngyuán Fúwù|能源服务",
        ],
    },
}
