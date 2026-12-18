/**
 * @file cvor.cpp
 * Pokretanje i uredno gašenje Agregatora (K9). Opis koraka je u cvor.h.
 */

#include "cvor.h"

#include "konstante.h"
#include "soketi.h"

#include <process.h>
#include <stdio.h>
#include <string.h>

namespace {

/// Upisuje opis greške sa kodom poslednje WinSock ili Windows greške.
void Opisi(char* greska, size_t kap, const char* tekst, int kod)
{
    if (greska != nullptr && kap > 0) {
        snprintf(greska, kap, "%s (kod %d)", tekst, kod);
    }
}

}  // namespace

CvorPodesavanja Cvor_Podrazumevano()
{
    CvorPodesavanja pod;
    memset(&pod, 0, sizeof(pod));
    pod.tick_ms = Konst::TICK_MS;
    pod.pauza_ms = Konst::POVEZIVANJE_PAUZA_MS;
    pod.connect_ms = 1000;
    pod.gasenje_slanja_ms = Konst::GASENJE_SLANJE_MS;
    return pod;
}

bool Cvor_Pokreni(Cvor* c, const CvorPodesavanja* pod, char* greska, size_t kap_greske)
{
    memset(c, 0, sizeof(Cvor));
    if (pod == nullptr || pod->obrada == nullptr || pod->id == 0 || pod->budzet == 0 ||
        pod->tick_ms == 0 || pod->pauza_ms == 0 || pod->connect_ms == 0) {
        Opisi(greska, kap_greske, "neispravna podesavanja cvora", 0);
        return false;
    }
    c->pokrenut = true;

    c->ulaz_ok = Red_Inicijalizuj(&c->ulaz, Konst::RED_POCETNI, Konst::RED_MAX);
    c->izlaz_ok = c->ulaz_ok && Red_Inicijalizuj(&c->izlaz, Konst::RED_POCETNI, Konst::RED_MAX);
    if (!c->izlaz_ok) {
        Opisi(greska, kap_greske, "nema memorije za ulazni i izlazni red", 0);
        Cvor_Zaustavi(c);
        return false;
    }

    SOCKET slusa = Soket_Slusaj(pod->port, Konst::LISTEN_RED);
    if (slusa == INVALID_SOCKET) {
        Opisi(greska, kap_greske, "slusanje na portu nije uspelo (port je mozda zauzet)",
              WSAGetLastError());
        Cvor_Zaustavi(c);
        return false;
    }
    c->port = Soket_LokalniPort(slusa);
    if (!Mreza_Pokreni(&c->mreza, &c->ulaz, slusa)) {
        Opisi(greska, kap_greske, "pokretanje T_accept nije uspelo", WSAGetLastError());
        Soket_Zatvori(&slusa);
        Cvor_Zaustavi(c);
        return false;
    }

    SlanjePodesavanja sp = Slanje_Podrazumevano();
    sp.gasenje_ms = pod->gasenje_slanja_ms;
    sp.probudi = Mreza_ProbudiIoPovratno;  // T_io mora da vidi prekid koji izazove T_send (K8)
    sp.kontekst = &c->mreza;
    if (!Slanje_Pokreni(&c->slanje, &c->izlaz, &sp)) {
        Opisi(greska, kap_greske, "pokretanje T_send nije uspelo", static_cast<int>(GetLastError()));
        Cvor_Zaustavi(c);
        return false;
    }

    c->okruzenje.ulaz = &c->ulaz;
    c->okruzenje.izlaz = &c->izlaz;
    c->okruzenje.roditelj = &c->roditelj;
    c->okruzenje.id = pod->id;
    c->okruzenje.budzet = pod->budzet;
    c->okruzenje.stanje = pod->stanje_obrade;
    const uintptr_t h = _beginthreadex(nullptr, 0, pod->obrada, &c->okruzenje, 0, nullptr);
    if (h == 0) {
        Opisi(greska, kap_greske, "pokretanje T_obrada nije uspelo", static_cast<int>(GetLastError()));
        Cvor_Zaustavi(c);
        return false;
    }
    c->nit_obrade = reinterpret_cast<HANDLE>(h);

    if (!Tajmer_Pokreni(&c->tajmer, &c->ulaz, pod->tick_ms)) {
        Opisi(greska, kap_greske, "pokretanje T_tajmer nije uspelo", static_cast<int>(GetLastError()));
        Cvor_Zaustavi(c);
        return false;
    }

    // T_roditelj poslednja: PARENT_UP i odgovori roditelja tada već imaju ko da obradi.
    RoditeljPodesavanja rp = Roditelj_Podrazumevano();
    rp.adresa = pod->roditelj;
    rp.id = pod->id;
    rp.budzet = pod->budzet;
    rp.pauza_ms = pod->pauza_ms;
    rp.connect_ms = pod->connect_ms;
    if (!Roditelj_Pokreni(&c->roditelj, &c->mreza, &c->izlaz, &rp)) {
        Opisi(greska, kap_greske, "pokretanje T_roditelj nije uspelo", static_cast<int>(GetLastError()));
        Cvor_Zaustavi(c);
        return false;
    }
    return true;
}

void Cvor_Zaustavi(Cvor* c)
{
    if (!c->pokrenut) {
        return;
    }

    // Korak 1: niko više ne proizvodi nove događaje, osim T_io (prijem već otvorenih veza).
    Mreza_ZaustaviPrijem(&c->mreza);
    Roditelj_Zaustavi(&c->roditelj);
    Tajmer_Zaustavi(&c->tajmer);

    // Korak 2: SHUTDOWN je poslednji događaj; T_io posle toga zadržava svoje sokete.
    if (c->ulaz_ok) {
        Red_ZavrsiUlaz(&c->ulaz);
    }

    // Korak 3: T_obrada obradi ostatak, zatvori izlazni red i izađe.
    if (c->nit_obrade != nullptr) {
        WaitForSingleObject(c->nit_obrade, INFINITE);
        CloseHandle(c->nit_obrade);
        c->nit_obrade = nullptr;
    }

    // Korak 4: T_send prazni red i bafere najviše gasenje_ms (i zatvara red ako ga T_obrada nije
    // zatvorila), pa tek onda T_io zatvara sokete koje još drži. Posle Slanje_Zaustavi niko ne
    // poziva Mreza_ProbudiIo, pa se mreža sme osloboditi.
    Slanje_Zaustavi(&c->slanje);
    Mreza_ZaustaviIo(&c->mreza);

    // Korak 5: soketi iz redova novih veza, bafer i zapisi T_send-a, redovi.
    Mreza_Oslobodi(&c->mreza);
    Slanje_Oslobodi(&c->slanje);
    if (c->ulaz_ok) {
        // Ako T_obrada nije ni pokrenuta (neuspeo Cvor_Pokreni), DISCONNECT i PARENT_DOWN su
        // ostali u redu, a T_io je te sokete već prepustila: niko ih nije predao T_send-u. Kada je
        // T_obrada radila, red je prazan, jer je SHUTDOWN bio poslednji.
        Red_Zatvori(&c->ulaz);
        Poruka p;
        while (Red_Uzmi(&c->ulaz, &p, 0) == IshodReda::Preuzeto) {
            if (p.tip == TipPoruke::DISCONNECT || p.tip == TipPoruke::PARENT_DOWN) {
                Soket_Zatvori(&p.veza.soket);
            }
        }
    }
    if (c->izlaz_ok) {
        Red_Oslobodi(&c->izlaz);
        c->izlaz_ok = false;
    }
    if (c->ulaz_ok) {
        Red_Oslobodi(&c->ulaz);
        c->ulaz_ok = false;
    }
    c->pokrenut = false;
}
