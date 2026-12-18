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

// Između provere broja i SetEvent ne sme da se desi ResetEvent za sledeću vezu
// niti CloseHandle pri gašenju. Zaključavanje se ne drži tokom čekanja ili rada sa mrežom.
SRWLOCK cs_ponovo = SRWLOCK_INIT;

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

/// Pokušava povezivanje do gašenja. Posle uspeha čeka zahtev T_obrada, a posle greške pauzu.
unsigned __stdcall Roditelj_Petlja(void* arg)
{
    Roditelj* r = static_cast<Roditelj*>(arg);
    const RoditeljPodesavanja& pod = r->pod;
    const HANDLE dogadjaji[] = {r->stop, r->ponovo};
    while (WaitForSingleObject(r->stop, 0) == WAIT_TIMEOUT) {
        AcquireSRWLockExclusive(&cs_ponovo);
        InterlockedExchange(&r->trenutna, 0);
        ResetEvent(r->ponovo);
        ReleaseSRWLockExclusive(&cs_ponovo);

        InterlockedIncrement64(&r->pokusaja);
        SOCKET s = Soket_Povezi(&pod.adresa, pod.connect_ms);
        if (s != INVALID_SOCKET) {
            const IdVeze id = Mreza_NoviId(r->mreza, s);
            // T_io može da prijavi prekid i pre povratka iz Mreza_PredajVezu.
            InterlockedExchange(&r->trenutna, static_cast<LONG>(id.broj));
            const Poruka reg = Registracija(pod, id);
            if (!Red_Stavi(r->izlaz, &reg)) {
                InterlockedExchange(&r->trenutna, 0);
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
                InterlockedExchange(&r->trenutna, 0);
                InterlockedIncrement64(&r->neuspelih_predaja);
                printf("[roditelj] neuspela predaja veze %u za %s:%u\n",
                       static_cast<unsigned>(id.broj), pod.adresa.ip,
                       static_cast<unsigned>(pod.adresa.port));
                // REGISTER je već objavljen, pa soket zatvara T_send tek posle njega.
                Poruka zatvori = Poruka_Napravi(TipPoruke::ZATVORI);
                zatvori.veza = id;
                if (!Red_Stavi(r->izlaz, &zatvori)) {
                    Soket_Zatvori(&s);
                    break;
                }
            }
        }
        if (WaitForSingleObject(r->stop, pod.pauza_ms) != WAIT_TIMEOUT) {
            break;
        }
    }
    InterlockedExchange(&r->trenutna, 0);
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
    AcquireSRWLockExclusive(&cs_ponovo);
    if (r->ponovo != nullptr &&
        InterlockedCompareExchange(&r->trenutna, 0, 0) == static_cast<LONG>(stara->broj)) {
        SetEvent(r->ponovo);
    }
    ReleaseSRWLockExclusive(&cs_ponovo);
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
    AcquireSRWLockExclusive(&cs_ponovo);
    CloseHandle(r->ponovo);
    r->ponovo = nullptr;
    ReleaseSRWLockExclusive(&cs_ponovo);
    r->pokrenut = false;
}
