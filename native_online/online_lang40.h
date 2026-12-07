#ifndef AW_ONLINE_LANG40_H
#define AW_ONLINE_LANG40_H
#include <string.h>
#include <strings.h>
/* Supplemental online labels; custom language files keep precedence. */
static const char *const aw_l40_keys[18]={"Search","Popular","This season","Upcoming","Currently airing","Top rated","Latest episodes","Browse categories","View details","Select resolution","Subtitles","Track","Text size","Background","Position","Apply & close","Available","Unavailable"};
static const struct {const char *code;const char *values[18];} aw_l40_rows[]={
{"cs",{"Hledat","Oblíbené","Tato sezóna","Připravované","Právě vysílané","Nejlépe hodnocené","Nejnovější epizody","Procházet kategorie","Zobrazit podrobnosti","Vybrat rozlišení","Titulky","Stopa","Velikost textu","Pozadí","Poloha","Použít a zavřít","Dostupné","Nedostupné"}},
{"da",{"Søg","Populære","Denne sæson","Kommende","Sendes nu","Bedst bedømte","Nyeste afsnit","Gennemse kategorier","Vis detaljer","Vælg opløsning","Undertekster","Spor","Tekststørrelse","Baggrund","Placering","Anvend og luk","Tilgængelig","Ikke tilgængelig"}},
{"de",{"Suchen","Beliebt","Diese Saison","Demnächst","Läuft derzeit","Bestbewertet","Neueste Folgen","Kategorien durchsuchen","Details anzeigen","Auflösung wählen","Untertitel","Spur","Textgröße","Hintergrund","Position","Anwenden und schließen","Verfügbar","Nicht verfügbar"}},
{"el",{"Αναζήτηση","Δημοφιλή","Αυτή τη σεζόν","Προσεχώς","Προβάλλονται τώρα","Κορυφαίες αξιολογήσεις","Νεότερα επεισόδια","Κατηγορίες","Προβολή λεπτομερειών","Επιλογή ανάλυσης","Υπότιτλοι","Κομμάτι","Μέγεθος κειμένου","Φόντο","Θέση","Εφαρμογή και κλείσιμο","Διαθέσιμο","Μη διαθέσιμο"}},
{"es",{"Buscar","Populares","Esta temporada","Próximamente","En emisión","Mejor valorados","Últimos episodios","Ver categorías","Ver detalles","Elegir resolución","Subtítulos","Pista","Tamaño del texto","Fondo","Posición","Aplicar y cerrar","Disponible","No disponible"}},
{"fi",{"Hae","Suositut","Tämä kausi","Tulossa","Esitetään nyt","Parhaiten arvioidut","Uusimmat jaksot","Selaa kategorioita","Näytä tiedot","Valitse tarkkuus","Tekstitykset","Raita","Tekstin koko","Tausta","Sijainti","Käytä ja sulje","Saatavilla","Ei saatavilla"}},
{"fr",{"Rechercher","Populaires","Cette saison","À venir","En cours de diffusion","Les mieux notés","Derniers épisodes","Parcourir les catégories","Voir les détails","Choisir la résolution","Sous-titres","Piste","Taille du texte","Arrière-plan","Position","Appliquer et fermer","Disponible","Indisponible"}},
{"hu",{"Keresés","Népszerű","Ez az évad","Hamarosan","Jelenleg fut","Legjobbra értékelt","Legújabb epizódok","Kategóriák böngészése","Részletek","Felbontás kiválasztása","Feliratok","Sáv","Szövegméret","Háttér","Pozíció","Alkalmazás és bezárás","Elérhető","Nem elérhető"}},
{"id",{"Cari","Populer","Musim ini","Segera hadir","Sedang tayang","Peringkat tertinggi","Episode terbaru","Telusuri kategori","Lihat detail","Pilih resolusi","Subtitel","Trek","Ukuran teks","Latar belakang","Posisi","Terapkan dan tutup","Tersedia","Tidak tersedia"}},
{"it",{"Cerca","Popolari","Questa stagione","In arrivo","In onda","Più votati","Ultimi episodi","Sfoglia categorie","Mostra dettagli","Scegli risoluzione","Sottotitoli","Traccia","Dimensione testo","Sfondo","Posizione","Applica e chiudi","Disponibile","Non disponibile"}},
{"ja",{"検索","人気","今シーズン","配信予定","放送中","高評価","最新エピソード","カテゴリを見る","詳細を見る","解像度を選択","字幕","トラック","文字サイズ","背景","位置","適用して閉じる","利用可能","利用不可"}},
{"ko",{"검색","인기","이번 시즌","공개 예정","방영 중","높은 평점","최신 에피소드","카테고리 보기","상세 정보","해상도 선택","자막","트랙","글자 크기","배경","위치","적용 후 닫기","이용 가능","이용 불가"}},
{"ms",{"Cari","Popular","Musim ini","Akan datang","Sedang disiarkan","Penilaian tertinggi","Episod terkini","Layari kategori","Lihat butiran","Pilih resolusi","Sari kata","Trek","Saiz teks","Latar belakang","Kedudukan","Guna dan tutup","Tersedia","Tidak tersedia"}},
{"nl",{"Zoeken","Populair","Dit seizoen","Binnenkort","Nu uitgezonden","Best beoordeeld","Nieuwste afleveringen","Categorieën bekijken","Details bekijken","Resolutie kiezen","Ondertitels","Spoor","Tekstgrootte","Achtergrond","Positie","Toepassen en sluiten","Beschikbaar","Niet beschikbaar"}},
{"no",{"Søk","Populære","Denne sesongen","Kommende","Sendes nå","Best vurdert","Nyeste episoder","Bla i kategorier","Vis detaljer","Velg oppløsning","Undertekster","Spor","Tekststørrelse","Bakgrunn","Posisjon","Bruk og lukk","Tilgjengelig","Utilgjengelig"}},
{"pl",{"Szukaj","Popularne","Ten sezon","Nadchodzące","Obecnie emitowane","Najwyżej oceniane","Najnowsze odcinki","Przeglądaj kategorie","Pokaż szczegóły","Wybierz rozdzielczość","Napisy","Ścieżka","Rozmiar tekstu","Tło","Pozycja","Zastosuj i zamknij","Dostępne","Niedostępne"}},
{"pt-BR",{"Buscar","Populares","Nesta temporada","Em breve","Em exibição","Mais bem avaliados","Últimos episódios","Ver categorias","Ver detalhes","Escolher resolução","Legendas","Faixa","Tamanho do texto","Fundo","Posição","Aplicar e fechar","Disponível","Indisponível"}},
{"ro",{"Caută","Populare","Acest sezon","În curând","În difuzare","Cele mai apreciate","Ultimele episoade","Răsfoiește categoriile","Vezi detalii","Alege rezoluția","Subtitrări","Pistă","Dimensiune text","Fundal","Poziție","Aplică și închide","Disponibil","Indisponibil"}},
{"ru",{"Поиск","Популярное","Этот сезон","Скоро","Сейчас выходят","Лучшие по рейтингу","Новые серии","Категории","Подробнее","Выбрать разрешение","Субтитры","Дорожка","Размер текста","Фон","Положение","Применить и закрыть","Доступно","Недоступно"}},
{"sv",{"Sök","Populära","Denna säsong","Kommande","Sänds nu","Högst betyg","Senaste avsnitten","Bläddra i kategorier","Visa detaljer","Välj upplösning","Undertexter","Spår","Textstorlek","Bakgrund","Position","Verkställ och stäng","Tillgänglig","Inte tillgänglig"}},
{"tl",{"Maghanap","Sikat","Ngayong season","Paparating","Kasalukuyang ipinapalabas","Pinakamataas na rating","Pinakabagong episode","Mag-browse ng kategorya","Tingnan ang detalye","Piliin ang resolusyon","Mga subtitle","Track","Laki ng teksto","Background","Posisyon","Ilapat at isara","Available","Hindi available"}},
{"tr",{"Ara","Popüler","Bu sezon","Yakında","Yayında","En yüksek puanlı","Son bölümler","Kategorilere göz at","Ayrıntıları göster","Çözünürlük seç","Altyazılar","Parça","Metin boyutu","Arka plan","Konum","Uygula ve kapat","Mevcut","Mevcut değil"}},
{"uk",{"Пошук","Популярне","Цей сезон","Незабаром","Зараз виходять","Найвищі оцінки","Нові епізоди","Перегляд категорій","Докладніше","Вибрати роздільність","Субтитри","Доріжка","Розмір тексту","Тло","Положення","Застосувати й закрити","Доступно","Недоступно"}},
{"vi",{"Tìm kiếm","Phổ biến","Mùa này","Sắp ra mắt","Đang phát sóng","Đánh giá cao","Tập mới nhất","Duyệt danh mục","Xem chi tiết","Chọn độ phân giải","Phụ đề","Rãnh phụ đề","Cỡ chữ","Nền","Vị trí","Áp dụng và đóng","Có sẵn","Không có sẵn"}},
{"zh-Hans",{"搜索","热门","本季","即将推出","正在播出","评分最高","最新剧集","浏览分类","查看详情","选择分辨率","字幕","轨道","文字大小","背景","位置","应用并关闭","可用","不可用"}},
{"zh-Hant",{"搜尋","熱門","本季","即將推出","正在播出","評分最高","最新集數","瀏覽分類","查看詳情","選擇解析度","字幕","軌道","文字大小","背景","位置","套用並關閉","可用","不可用"}},
};
static const char *aw_online_lang40(const char *code,const char *s){
 if(!s)return s;
 for(unsigned i=0;i<sizeof aw_l40_rows/sizeof aw_l40_rows[0];i++)if(!strcasecmp(code,aw_l40_rows[i].code)){
  for(unsigned k=0;k<sizeof aw_l40_keys/sizeof aw_l40_keys[0];k++)if(!strcmp(s,aw_l40_keys[k]))return aw_l40_rows[i].values[k];break;
 }return s;
}
#endif
