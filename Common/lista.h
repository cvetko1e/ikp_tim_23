#pragma once
/**
 * @file lista.h
 * Generička dvostruko spregnuta lista (A2). T_obrada je koristi kao FIFO listu čekanja
 * (DIZAJN.md: Obrada zahteva, Strukture podataka), a na njoj je napravljen i red karantina
 * (karantin.h).
 *
 * Element se dodaje na kraj, a uklanja sa početka, sa kraja ili iz sredine preko svog čvora.
 * Sve te operacije su O(1).
 *
 * Vrednost je bilo koja struktura čija je veličina zadata pri inicijalizaciji. Lista čuva njenu
 * kopiju, pa pozivalac ne alocira i ne oslobađa čvorove. Ako vrednost sadrži pokazivač, lista ne
 * oslobađa ono na šta on pokazuje.
 *
 * Pokazivač na čvor i na njegovu vrednost važi dok se taj čvor ne ukloni; dodavanje i uklanjanje
 * drugih čvorova ga ne menja. Pri obilasku sa uklanjanjem sledeći čvor se uzima pre uklanjanja:
 *
 *     ListaCvor* cvor = Lista_Prvi(&lista);
 *     while (cvor != nullptr) {
 *         ListaCvor* sledeci = Lista_Sledeci(cvor);
 *         if (...) {
 *             Lista_Ukloni(&lista, cvor, nullptr);
 *         }
 *         cvor = sledeci;
 *     }
 *
 * Nije bezbedna za istovremeni pristup iz više niti: zaključava pozivalac, ako je potrebno.
 */

#include <stdint.h>

/// Čvor liste. Vrednost je u istom bloku memorije, odmah iza čvora (Lista_Vrednost).
struct ListaCvor {
    ListaCvor* prethodni;  ///< nullptr za prvi čvor
    ListaCvor* sledeci;    ///< nullptr za poslednji čvor
};

struct Lista {
    ListaCvor* prvi;
    ListaCvor* poslednji;
    uint32_t   broj;                ///< broj elemenata
    uint32_t   velicina_vrednosti;  ///< u bajtovima
};

/// Priprema praznu listu za vrednosti od `velicina_vrednosti` bajtova. Vraća false ako je
/// veličina 0; tada je struktura u praznom stanju i dodavanje ne uspeva.
bool Lista_Inicijalizuj(Lista* l, uint32_t velicina_vrednosti);

/// Oslobađa sve čvorove i vraća strukturu u prazno stanje (sva polja 0). Sme se pozvati više
/// puta. Pre ponovne upotrebe listu treba inicijalizovati.
void Lista_Oslobodi(Lista* l);

/// Uklanja sve elemente. Lista je posle toga spremna za dalju upotrebu.
void Lista_Isprazni(Lista* l);

/// Broj elemenata.
uint32_t Lista_Broj(const Lista* l);

/// Dodaje kopiju vrednosti na kraj. Vraća njen čvor, ili nullptr ako je `vrednost` nullptr, ako
/// lista nije inicijalizovana ili nema memorije; tada se lista ne menja. Za razliku od
/// HashMap_Dodaj, nullptr ovde ne znači vrednost popunjenu nulama.
ListaCvor* Lista_DodajNaKraj(Lista* l, const void* vrednost);

/// Prvi (najstariji) čvor, ili nullptr ako je lista prazna.
ListaCvor* Lista_Prvi(const Lista* l);

/// Poslednji (najnoviji) čvor, ili nullptr ako je lista prazna.
ListaCvor* Lista_Poslednji(const Lista* l);

/// Sledeći čvor, ili nullptr posle poslednjeg.
ListaCvor* Lista_Sledeci(const ListaCvor* cvor);

/// Prethodni čvor, ili nullptr pre prvog.
ListaCvor* Lista_Prethodni(const ListaCvor* cvor);

/// Pokazivač na vrednost čvora. Vrednost sme da se menja.
void* Lista_Vrednost(ListaCvor* cvor);

/// Uklanja čvor iz liste i oslobađa ga. Ako `uklonjena` nije nullptr, prvo u nju kopira vrednost.
/// Čvor mora da pripada ovoj listi i posle poziva više ne važi.
void Lista_Ukloni(Lista* l, ListaCvor* cvor, void* uklonjena);
