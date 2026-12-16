/**
 * @file main.cpp
 * Pokretač testova. Bez argumenata pokreće sve testove; sa argumentom samo one čije ime
 * počinje tim prefiksom, npr. `Tests.exe Red_`. Izlazni kod je 0 ako su svi testovi prošli.
 * WinSock se pokreće jednom za ceo proces, pa mrežni testovi ne moraju da ga pokreću sami.
 */

#include "soketi.h"
#include "test_okvir.h"

#include <stdio.h>

int main(int argc, char** argv)
{
    const char* prefiks = argc > 1 ? argv[1] : nullptr;
    if (!Soket_Pokreni()) {
        fprintf(stderr, "WSAStartup nije uspeo\n");
        return 1;
    }
    const int palo = TestOkvir_PokreniSve(prefiks);
    Soket_Zavrsi();
    return palo == 0 ? 0 : 1;
}
