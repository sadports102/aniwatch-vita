#ifndef AW_LANG42B_H
#define AW_LANG42B_H
#include <string.h>
#include <strings.h>
static const char *const aw42b_keys[]={"Manual marks retained","AniSkip: No matching marks","Trying compatible resolution","MARK SAVED","MARK NOT SAVED"};
static const struct {const char *code;const char *v[5];} aw42b_langs[]={
{"cs",{"Ruční značky zachovány","AniSkip: žádné odpovídající značky","Zkouší se kompatibilní rozlišení","Značka uložena","Značka neuložena"}},
{"da",{"Manuelle markeringer bevaret","AniSkip: ingen matchende markeringer","Prøver kompatibel opløsning","Markering gemt","Markering ikke gemt"}},
{"de",{"Manuelle Marken beibehalten","AniSkip: keine passenden Marken","Kompatible Auflösung wird versucht","Marke gespeichert","Marke nicht gespeichert"}},
{"el",{"Οι χειροκίνητες σημάνσεις διατηρήθηκαν","AniSkip: δεν βρέθηκαν σημάνσεις","Δοκιμή συμβατής ανάλυσης","Η σήμανση αποθηκεύτηκε","Η σήμανση δεν αποθηκεύτηκε"}},
{"es",{"Marcas manuales conservadas","AniSkip: sin marcas coincidentes","Probando resolución compatible","Marca guardada","Marca no guardada"}},
{"fi",{"Manuaaliset merkinnät säilytetty","AniSkip: ei vastaavia merkintöjä","Kokeillaan yhteensopivaa tarkkuutta","Merkintä tallennettu","Merkintää ei tallennettu"}},
{"fr",{"Marques manuelles conservées","AniSkip : aucune marque correspondante","Essai d’une résolution compatible","Marque enregistrée","Marque non enregistrée"}},
{"hu",{"Kézi jelölések megőrizve","AniSkip: nincs megfelelő jelölés","Kompatibilis felbontás próbája","Jelölés mentve","Jelölés nincs mentve"}},
{"id",{"Penanda manual dipertahankan","AniSkip: tidak ada penanda yang cocok","Mencoba resolusi yang kompatibel","Penanda disimpan","Penanda tidak disimpan"}},
{"it",{"Marcatori manuali conservati","AniSkip: nessun marcatore corrispondente","Tentativo con risoluzione compatibile","Marcatore salvato","Marcatore non salvato"}},
{"ja",{"手動マークを保持しました","AniSkip: 一致するマークなし","対応する解像度を試しています","マークを保存しました","マークを保存できませんでした"}},
{"ko",{"수동 표시 유지","AniSkip: 일치하는 표시 없음","호환 해상도 시도 중","표시 저장됨","표시 저장 실패"}},
{"ms",{"Penanda manual dikekalkan","AniSkip: tiada penanda sepadan","Mencuba resolusi serasi","Penanda disimpan","Penanda tidak disimpan"}},
{"nl",{"Handmatige markeringen behouden","AniSkip: geen passende markeringen","Compatibele resolutie proberen","Markering opgeslagen","Markering niet opgeslagen"}},
{"no",{"Manuelle merker beholdt","AniSkip: ingen samsvarende merker","Prøver kompatibel oppløsning","Merke lagret","Merke ikke lagret"}},
{"pl",{"Zachowano ręczne znaczniki","AniSkip: brak pasujących znaczników","Próba zgodnej rozdzielczości","Zapisano znacznik","Nie zapisano znacznika"}},
{"pt-BR",{"Marcas manuais preservadas","AniSkip: sem marcas correspondentes","Tentando resolução compatível","Marca salva","Marca não salva"}},
{"ro",{"Marcajele manuale păstrate","AniSkip: fără marcaje potrivite","Se încearcă o rezoluție compatibilă","Marcaj salvat","Marcaj nesalvat"}},
{"ru",{"Ручные метки сохранены","AniSkip: нет подходящих меток","Проверка совместимого разрешения","Метка сохранена","Метка не сохранена"}},
{"sv",{"Manuella markeringar bevarade","AniSkip: inga matchande markeringar","Provar kompatibel upplösning","Markering sparad","Markering inte sparad"}},
{"tl",{"Pinanatili ang mga manual na marka","AniSkip: walang tugmang marka","Sinusubukan ang katugmang resolusyon","Nai-save ang marka","Hindi nai-save ang marka"}},
{"tr",{"Elle eklenen işaretler korundu","AniSkip: eşleşen işaret yok","Uyumlu çözünürlük deneniyor","İşaret kaydedildi","İşaret kaydedilmedi"}},
{"uk",{"Ручні позначки збережено","AniSkip: немає відповідних позначок","Перевірка сумісної роздільності","Позначку збережено","Позначку не збережено"}},
{"vi",{"Đã giữ dấu mốc thủ công","AniSkip: không có dấu mốc phù hợp","Đang thử độ phân giải tương thích","Đã lưu dấu mốc","Chưa lưu dấu mốc"}},
{"zh-Hans",{"已保留手动标记","AniSkip：没有匹配的标记","正在尝试兼容分辨率","标记已保存","标记未保存"}},
{"zh-Hant",{"已保留手動標記","AniSkip：沒有相符的標記","正在嘗試相容解析度","標記已儲存","標記未儲存"}}
};
static const char *aw_lang42b(const char *code,const char *s){
 if(!code||!s)return s;for(unsigned i=0;i<sizeof aw42b_langs/sizeof *aw42b_langs;i++)if(!strcasecmp(code,aw42b_langs[i].code))for(unsigned k=0;k<sizeof aw42b_keys/sizeof *aw42b_keys;k++)if(!strcmp(s,aw42b_keys[k]))return aw42b_langs[i].v[k];return s;
}
#endif
