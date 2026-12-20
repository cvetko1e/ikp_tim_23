/**
 * @file roditelj.cpp
 * T_roditelj (K9) povezuje čvor sa roditeljem i obnavlja vezu posle PARENT_DOWN.
 */

#include "platforma.h"
#include "roditelj.h"

#include <process.h>
#include <stdio.h>
#include <string.h>

namespace {

/// Postavlja trenutnu vezu pod zaključavanjem. Između provere u Roditelj_PonovoPovezi i SetEvent
/// ne sme da se desi ResetEvent za sledeću vezu niti CloseHandle pri gašenju. Zaključavanje se
/// ne drži tokom čekanja ili rada sa mrežom.
void PostaviTrenutnu(Roditelj* r, const IdVeze& id, bool resetuj)
{
    AcquireSRWLockExclusive(&r->zakljucavanje);
    r->trenutna = id;
    if (resetuj) {
        ResetEvent(r->ponovo);
    }
    ReleaseSRWLockExclusive(&r->zakljucavanje);
}

/// Stavlja poruku u izlazni red i ponavlja upis dok red nema memorije. Vraća false samo kada
/// je red zatvoren.
bool StaviUporno(Red* izlaz, const Poruka* p)
{
    while (!Red_Stavi(izlaz, p)) {
        if (Red_JeZatvoren(izlaz)) {
            return false;
        }
        Sleep(10);
    }
    return true;
}

/// Pravi prvu poruku koju T_send šalje roditelju.
Poruka Registracija(const RoditeljPodesavanja& pod, const IdVeze& id)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.veza = id;
    p.telo.reg.tip_klijenta = Uloga::AGREGATOR;
    p.telo.reg.id = pod.id;
    p.telo.reg.budzet = pod.budzet;
    return p;
}

/// PODELA 5.1: ako roditelj odmah odbije dete, do novog pokušaja čeka se samo ostatak
/// razmaka od početka prethodnog pokušaja. Gašenje prekida čekanje.
bool SacekajRazmak(const Roditelj* r, uint64_t prethodni_pocetak)
{
    for (;;) {
        const uint64_t proslo = GetTickCount64() - prethodni_pocetak;
        if (proslo >= r->pod.pauza_ms) {
            // stop je mogao da stigne baš kada je čekanje isteklo
            return WaitForSingleObject(r->stop, 0) == WAIT_TIMEOUT;
        }
        DWORD ostatak = static_cast<DWORD>(r->pod.pauza_ms - proslo);
        if (ostatak == INFINITE) {
            --ostatak;  // I za UINT32_MAX čekanje mora biti konačno.
        }
        if (WaitForSingleObject(r->stop, ostatak) != WAIT_TIMEOUT) {
            return false;
        }
    }
}

/// Pokušava povezivanje do gašenja. Posle uspeha čeka zahtev T_obrada, a posle greške punu pauzu.
unsigned __stdcall Roditelj_Petlja(void* arg)
{
    Roditelj* r = static_cast<Roditelj*>(arg);
    const RoditeljPodesavanja& pod = r->pod;
    const HANDLE dogadjaji[] = {r->stop, r->ponovo};
    bool prvi = true;
    uint64_t prethodni_pocetak = 0;
    while (WaitForSingleObject(r->stop, 0) == WAIT_TIMEOUT) {
        const IdVeze nema = {INVALID_SOCKET, 0};
        PostaviTrenutnu(r, nema, true);

        if (!prvi && !SacekajRazmak(r, prethodni_pocetak)) {
            break;
        }
        prvi = false;
        prethodni_pocetak = GetTickCount64();
        InterlockedIncrement64(&r->pokusaja);
        SOCKET s = Soket_Povezi(&pod.adresa, pod.connect_ms);
        if (s != INVALID_SOCKET) {
            const IdVeze id = Mreza_NoviId(r->mreza, s);
            // T_io može da prijavi prekid i pre povratka iz Mreza_PredajVezu.
            PostaviTrenutnu(r, id, false);
            const Poruka reg = Registracija(pod, id);
            if (!Red_Stavi(r->izlaz, &reg)) {
                PostaviTrenutnu(r, nema, false);
                Soket_Zatvori(&s);
                if (Red_JeZatvoren(r->izlaz)) {
                    break;
                }
            } else if (Mreza_PredajVezu(r->mreza, &id, true)) {
                InterlockedIncrement64(&r->povezivanja);
                printf("[roditelj] povezan sa %s:%u, veza %u\n", pod.adresa.ip,
                       static_cast<unsigned>(pod.adresa.port), static_cast<unsigned>(id.broj));
                if (WaitForMultipleObjects(2, dogadjaji, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) {
                    break;
                }
                continue;
            } else {
                PostaviTrenutnu(r, nema, false);
                InterlockedIncrement64(&r->neuspelih_predaja);
                printf("[roditelj] neuspela predaja veze %u za %s:%u\n",
                       static_cast<unsigned>(id.broj), pod.adresa.ip,
                       static_cast<unsigned>(pod.adresa.port));
                // REGISTER je već objavljen, pa soket zatvara T_send tek posle njega.
                Poruka zatvori = Poruka_Napravi(TipPoruke::ZATVORI);
                zatvori.veza = id;
                if (!StaviUporno(r->izlaz, &zatvori)) {
                    Soket_Zatvori(&s);  // T_obrada ne radi; vidi roditelj.h
                    break;
                }
            }
        }
        if (WaitForSingleObject(r->stop, pod.pauza_ms) != WAIT_TIMEOUT) {
            break;
        }
    }
    const IdVeze nema = {INVALID_SOCKET, 0};
    PostaviTrenutnu(r, nema, false);
    return 0;
}

}  // namespace

RoditeljPodesavanja Roditelj_Podrazumevano()
{
    RoditeljPodesavanja pod = {};
    pod.pauza_ms = Konst::POVEZIVANJE_PAUZA_MS;
    pod.connect_ms = 1000;
    return pod;
}

bool Roditelj_Pokreni(Roditelj* r, Mreza* mreza, Red* izlaz, const RoditeljPodesavanja* pod)
{
    if (r == nullptr) {
        return false;
    }
    memset(r, 0, sizeof(Roditelj));
    if (mreza == nullptr || izlaz == nullptr || pod == nullptr || pod->pauza_ms == 0 ||
        pod->connect_ms == 0 || pod->id == 0 || pod->budzet == 0) {
        return false;
    }
    InitializeSRWLock(&r->zakljucavanje);
    r->trenutna = {INVALID_SOCKET, 0};
    r->pod = *pod;
    r->mreza = mreza;
    r->izlaz = izlaz;
    r->stop = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    if (r->stop == nullptr) {
        return false;
    }
    r->ponovo = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    if (r->ponovo == nullptr) {
        CloseHandle(r->stop);
        r->stop = nullptr;
        return false;
    }
    const uintptr_t h = _beginthreadex(nullptr, 0, Roditelj_Petlja, r, 0, nullptr);
    if (h == 0) {
        CloseHandle(r->ponovo);
        CloseHandle(r->stop);
        r->ponovo = nullptr;
        r->stop = nullptr;
        return false;
    }
    r->nit = reinterpret_cast<HANDLE>(h);
    r->pokrenut = true;
    return true;
}

void Roditelj_PonovoPovezi(Roditelj* r, const IdVeze* stara)
{
    if (r == nullptr || stara == nullptr || stara->broj == 0) {
        return;
    }
    AcquireSRWLockExclusive(&r->zakljucavanje);
    if (r->ponovo != nullptr && r->trenutna.broj == stara->broj &&
        r->trenutna.soket == stara->soket) {
        SetEvent(r->ponovo);
    }
    ReleaseSRWLockExclusive(&r->zakljucavanje);
}

void Roditelj_Zaustavi(Roditelj* r)
{
    if (r == nullptr || !r->pokrenut) {
        return;
    }
    SetEvent(r->stop);
    WaitForSingleObject(r->nit, INFINITE);
    CloseHandle(r->nit);
    CloseHandle(r->stop);
    r->nit = nullptr;
    r->stop = nullptr;
    AcquireSRWLockExclusive(&r->zakljucavanje);
    CloseHandle(r->ponovo);
    r->ponovo = nullptr;
    ReleaseSRWLockExclusive(&r->zakljucavanje);
    r->pokrenut = false;
}
